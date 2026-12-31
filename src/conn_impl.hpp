#pragma once

#include "conn.hpp"
#include "h1.hpp"
#include "h2.hpp"
#include "lab.hpp"
#include "project.hpp"
#include "parser.hpp"
#include "router.hpp"

#include <boost/asio/as_tuple.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <boost/asio/write.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <memory>
#include <tuple>
#if defined(VASH_PROGRESS_TRIAL) && defined(__linux__)
#include <netinet/tcp.h>
#include <sys/socket.h>
#endif
#ifdef VASH_GATEWAY
#include "gateway.hpp"
#endif

namespace vash {
namespace beast = boost::beast;
namespace ws = beast::websocket;
inline constexpr auto as_result = net::as_tuple(net::use_awaitable);

inline MetricsAccess metrics_access(tcp::socket& socket) {
    // Trust only the transport peer, never HTTP forwarding headers.
    const auto* setting = std::getenv("VASH_PUBLIC_METRICS");
    if (setting && std::string_view(setting) == "1") {
        return MetricsAccess::allow;
    }
    beast::error_code ec;
    const auto peer = socket.remote_endpoint(ec);
    return !ec && peer.address().is_loopback() ? MetricsAccess::allow : MetricsAccess::deny;
}

inline bool failed(beast::error_code ec, Metrics& metrics) {
    if (ec == beast::error::timeout || ec == net::error::timed_out) {
        ++metrics.deadlines;
    }
    return static_cast<bool>(ec);
}

enum class LabMode { echo, pulse, arena };

template <class Stream>
net::awaitable<void> send_h1(Stream&, Reply, bool, bool, Metrics&);

// Sequential read -> reply loop for the binary labs. Any violation ends only
// this connection; the lease frees the arena slot on every exit path.
template <class Socket, class Arm>
net::awaitable<void> lab_loop(Socket& socket, LabMode mode, std::optional<lab::Arena::Lease> lease,
                              Metrics& metrics, Arm arm) {
    beast::flat_static_buffer<lab::pulse_max> payload;
    std::array<std::uint8_t, lab::snapshot_max> reply;
    lab::RateLimit limit;
    socket.binary(true);
    for (;;) {
        arm(request_deadline);
        auto [read_error, size] = co_await socket.async_read(payload, as_result);
        if (failed(read_error, metrics)) {
            co_return;
        }
        const auto* bytes = static_cast<const std::uint8_t*>(payload.data().data());
        const std::span<const std::uint8_t> input(bytes, size);
        std::size_t out = 0;
        const bool ok = !socket.got_text() && limit.allow(lab::Clock::now());
        if (ok && mode == LabMode::pulse && lab::pulse_valid(size)) {
            out = size;
        } else if (ok && mode == LabMode::arena) {
            out = lab::shared_arena().command(lease->slot(), input, lab::Clock::now(), reply);
        }
        if (out == 0) {
            ++metrics.rejected;
            co_return;
        }
        arm(write_deadline);
        const net::const_buffer view(mode == LabMode::pulse ? static_cast<const void*>(bytes)
                                                            : static_cast<const void*>(reply.data()),
                                     out);
        auto [write_error, written] = co_await socket.async_write(view, as_result);
        if (failed(write_error, metrics) || written != out) {
            co_return;
        }
        payload.consume(size);
    }
}

template <class Stream>
net::awaitable<void> websocket(Stream& stream, const RequestParser& parser, Metrics& metrics,
                               LabMode mode = LabMode::echo) {
    auto& transport = beast::get_lowest_layer(stream);
    auto lease = mode == LabMode::arena ? lab::shared_arena().join(lab::Clock::now()) : std::nullopt;
    if (mode == LabMode::arena && !lease) {
        ++metrics.rejected;
        co_await send_h1(stream, {503, "text/plain", "room full\n"}, false, false, metrics);
        co_return;
    }
    transport.expires_never();
    ws::stream<Stream&, false> socket(stream);
    socket.read_message_max(mode == LabMode::echo    ? body_limit
                            : mode == LabMode::pulse ? lab::pulse_max
                                                     : lab::input_size);
    socket.set_option(ws::stream_base::timeout{request_deadline, request_deadline, false});
    auto [accept_error] = co_await socket.async_accept(parser.get(), as_result);
    if (failed(accept_error, metrics)) {
        co_return;
    }
    ++metrics.upgrades;

    // The timer owns its state until the cancellation handler is delivered.
    struct Watchdog {
        net::steady_timer timer;
        tcp::socket* socket;
        Metrics* metrics;
        std::size_t generation = 0;
    };
    auto watchdog = std::make_shared<Watchdog>(
        Watchdog{net::steady_timer(stream.get_executor()), &transport.socket(), &metrics});
    struct ClearSocket {
        Watchdog& watchdog;
        ~ClearSocket() {
            watchdog.socket = nullptr;
            watchdog.timer.cancel();
        }
    } clear{*watchdog};
    const auto arm = [&](auto delay) {
        const auto generation = ++watchdog->generation;
        watchdog->timer.expires_after(delay);
        watchdog->timer.async_wait([watchdog, generation](beast::error_code ec) {
            if (!ec && watchdog->socket && generation == watchdog->generation) {
                ++watchdog->metrics->deadlines;
                beast::error_code ignored;
                watchdog->socket->close(ignored);
            }
        });
    };

    if (mode != LabMode::echo) {
        co_await lab_loop(socket, mode, std::move(lease), metrics, arm);
        co_return;
    }

    beast::flat_buffer payload(body_limit);
    for (;;) {
        arm(request_deadline);
        auto [read_error, size] = co_await socket.async_read(payload, as_result);
        if (failed(read_error, metrics)) {
            co_return;
        }
        socket.text(socket.got_text());
        arm(write_deadline);
        auto [write_error, written] = co_await socket.async_write(payload.data(), as_result);
        if (failed(write_error, metrics) || written != size) {
            co_return;
        }
        payload.consume(size);
    }
}

#if defined(VASH_PROGRESS_TRIAL) && defined(TCP_NOTSENT_LOWAT)
// Keep unsent TCP data small enough for writable notifications to reflect
// a slow reader's progress. Restore the socket policy before keep-alive.
class ScopedUnsentLimit {
public:
    explicit ScopedUnsentLimit(tcp::socket& socket) : socket_(socket) {
        socklen_t size = sizeof(previous_);
        const unsigned limit = 32768;
        changed_ = ::getsockopt(socket.native_handle(), IPPROTO_TCP, TCP_NOTSENT_LOWAT,
                                &previous_, &size) == 0 &&
                   (previous_ == 0 || previous_ > limit) &&
                   ::setsockopt(socket.native_handle(), IPPROTO_TCP, TCP_NOTSENT_LOWAT,
                                &limit, sizeof(limit)) == 0;
    }
    ~ScopedUnsentLimit() {
        if (changed_ && socket_.is_open()) {
            ::setsockopt(socket_.native_handle(), IPPROTO_TCP, TCP_NOTSENT_LOWAT,
                         &previous_, sizeof(previous_));
        }
    }
    ScopedUnsentLimit(const ScopedUnsentLimit&) = delete;
    ScopedUnsentLimit& operator=(const ScopedUnsentLimit&) = delete;

private:
    tcp::socket& socket_;
    unsigned previous_ = 0;
    bool changed_ = false;
};
#endif

template <class Stream>
net::awaitable<void> send_h1(Stream& stream, Reply reply, bool keep_alive, bool head, Metrics& metrics) {
    beast::get_lowest_layer(stream).expires_after(write_deadline);
    std::optional<H1Message> local;
    const auto* response = keep_alive && !head ? cached_h1(reply) : nullptr;
    if (!response) {
        response = &local.emplace(make_h1(reply, keep_alive, head));
    }
    const auto started = WriteStats::Clock::now();
#ifdef VASH_PROGRESS_TRIAL
    if (response->body().size() >= 32 * 1024) {
#ifdef TCP_NOTSENT_LOWAT
        ScopedUnsentLimit limit(beast::get_lowest_layer(stream).socket());
#endif
        http::response_serializer<http::span_body<const char>> serializer(*response);
        std::size_t total = 0;
        while (!serializer.is_done()) {
            auto [error, count] = co_await http::async_write_some(stream, serializer, as_result);
            if (error) {
                failed(error, metrics);
                throw beast::system_error(error);
            }
            total += count;
            if (total / 32768 != (total - count) / 32768 && !serializer.is_done()) {
                beast::get_lowest_layer(stream).expires_after(write_deadline);
            }
        }
        if (!reply.snapshot) {
            metrics.h1_writes.record(WriteStats::Clock::now() - started, total);
        }
        co_return;
    }
#endif
    auto [ec, size] = co_await http::async_write(stream, *response, as_result);
    if (!ec && !reply.snapshot) {
        // The dynamic /metrics response must not displace application samples.
        metrics.h1_writes.record(WriteStats::Clock::now() - started, size);
    }
    failed(ec, metrics);
    if (ec) {
        throw beast::system_error(ec);
    }
}

template <class Stream>
net::awaitable<void> http1(Stream& stream, beast::flat_buffer& input, Metrics& metrics,
                          H2::Clock::time_point until = H2::Clock::now() + request_deadline) {
    auto& transport = beast::get_lowest_layer(stream);
    const auto access = metrics_access(transport.socket());
    for (;;) {
        transport.expires_at(until);
        // Reserve part of the body scratch space for common header fields.
        // Larger requests still use Beast's normal header and field limits.
        constexpr std::size_t inline_bytes = 512;
        alignas(std::max_align_t) std::array<char, 4096> scratch;
        std::pmr::monotonic_buffer_resource arena(scratch.data(), inline_bytes);
        RequestParser parser(std::piecewise_construct, std::tuple<>{}, std::make_tuple(&arena));
        unsigned status = 0;
        std::size_t scan = 0;
        for (;;) {
            const auto bytes = input.data();
            const std::string_view raw(bytes.size() ? static_cast<const char*>(bytes.data()) : "",
                                       bytes.size());
            const auto end = raw.find("\r\n\r\n", scan);
            if (end != std::string_view::npos) {
                status = parse_header(raw.substr(0, end + 4), parser);
                input.consume(end + 4);
                break;
            }
            if (input.size() >= header_limit) {
                status = 431;
                break;
            }
            scan = raw.size() > 3 ? raw.size() - 3 : 0;
            auto [ec, count] = co_await stream.async_read_some(
                input.prepare(std::min<std::size_t>(4096, header_limit - input.size())), as_result);
            if (failed(ec, metrics)) {
                co_return;
            }
            input.commit(count);
        }
        if (status) {
            ++metrics.rejected;
            co_await send_h1(stream, {static_cast<int>(status), "text/plain", "invalid request\n"},
                             false, false, metrics);
            co_return;
        }

        const auto& req = parser.get();
        const auto target = *request_path(req.method_string(), req.target());
        const auto header_count = parser.is_done() ? 0 : std::distance(req.begin(), req.end());
        if (ws::is_upgrade(req)) {
            const bool is_lab = target == "/ws/pulse" || target == "/ws/arena";
            if (!project() && (target == "/ws" || is_lab) && parser.is_done() && input.size() == 0) {
                if (is_lab) {
                    const auto origin = req.find(http::field::origin);
                    const std::optional<std::string_view> value =
                        origin == req.end() ? std::nullopt
                                            : std::optional<std::string_view>(origin->value());
                    if (req.count(http::field::origin) > 1 ||
                        !lab::origin_allowed(req[http::field::host], value)) {
                        ++metrics.rejected;
                        co_await send_h1(stream, {403, "text/plain", "forbidden origin\n"}, false, false,
                                         metrics);
                        co_return;
                    }
                }
                co_await websocket(stream, parser, metrics,
                                   !is_lab ? LabMode::echo
                                   : target == "/ws/pulse" ? LabMode::pulse : LabMode::arena);
                co_return;
            }
            ++metrics.rejected;
            co_await send_h1(stream, {400, "text/plain", "invalid upgrade\n"}, false, false, metrics);
            co_return;
        }
        if (!parser.is_done()) {
            transport.expires_after(request_deadline);
        }
        while (!parser.is_done()) {
            auto& body = parser.get().body();
            body.data = scratch.data() + inline_bytes;
            body.size = scratch.size() - inline_bytes;
            auto [ec, count] = co_await http::async_read_some(stream, input, parser, as_result);
            static_cast<void>(count);
            if (ec && ec != http::error::need_buffer) {
                if (ec.category() == make_error_code(http::error::bad_chunk).category() &&
                    ec != http::error::partial_message) {
                    ++metrics.rejected;
                    const int code = ec == http::error::body_limit ? 413 : 400;
                    co_await send_h1(stream, {code, "text/plain", "invalid body\n"}, false, false, metrics);
                } else {
                    failed(ec, metrics);
                }
                co_return;
            }
        }
        if (header_count && header_count != std::distance(req.begin(), req.end())) {
            ++metrics.rejected;
            co_await send_h1(stream, {400, "text/plain", "unexpected trailer\n"}, false, false, metrics);
            co_return;
        }
        ++metrics.h1_requests;
        const bool keep_alive = req.keep_alive();
#ifdef VASH_GATEWAY
        if constexpr (std::is_same_v<Stream, beast::tcp_stream>) {
            if (project() && (target == "/api/sample" || target == "/api/stream")) {
                if (req.method() != http::verb::get) {
                    co_await send_h1(stream, {405, "text/plain", "GET only\n"}, false,
                                     req.method() == http::verb::head, metrics);
                    co_return;
                }
                if (!(co_await proxy_go(stream, target == "/api/stream", keep_alive))) {
                    co_return;
                }
                until = H2::Clock::now() + request_deadline;
                continue;
            }
        }
#endif
        co_await send_h1(stream, route(req.method_string(), target, metrics, access), keep_alive,
                         req.method() == http::verb::head, metrics);
        if (!keep_alive) {
            co_return;
        }
        until = H2::Clock::now() + request_deadline;
    }
}

template <class Stream>
net::awaitable<void> http2(Stream& stream, beast::flat_buffer& initial, Metrics& metrics) {
    auto& transport = beast::get_lowest_layer(stream);
    H2 session(metrics, metrics_access(transport.socket()));
    // TLS batches fill one maximum-size record. Reads and h2c stay at 8 KiB.
    constexpr std::size_t read_bytes = 8192;
    constexpr std::size_t batch_bytes = std::is_same_v<Stream, beast::tcp_stream> ? read_bytes : 16384;
    std::array<unsigned char, batch_bytes> buffer;
    bool accepted = true;
    for (;;) {
        // Flush promptly so the peer receives SETTINGS and flow-control updates.
        transport.expires_at(std::min(H2::Clock::now() + write_deadline, session.deadline()));
        auto bytes = session.next_output();
        while (!bytes.empty()) {
            // receive() has consumed the input. Reuse its storage before nghttp2
            // invalidates each frame on the next call to next_output().
            std::size_t used = 0;
            while (!bytes.empty() && bytes.size() <= buffer.size() - used) {
                std::copy(bytes.begin(), bytes.end(), buffer.begin() + used);
                used += bytes.size();
                bytes = session.next_output();
            }
            const net::const_buffer batch{used ? buffer.data() : bytes.data(), used ? used : bytes.size()};
            const auto started = WriteStats::Clock::now();
            auto [ec, written] = co_await net::async_write(stream, batch, as_result);
            if (failed(ec, metrics) || written != batch.size()) {
                co_return;
            }
            metrics.h2_writes.record(WriteStats::Clock::now() - started, written);
            if (!used) {
                bytes = session.next_output();
            }
        }
        if (!accepted || !session.wants_input()) {
            co_return;
        }
        if (session.deadline() <= H2::Clock::now()) {
            ++metrics.deadlines;
            co_return;
        }
        if (initial.size() != 0) {
            const auto bytes = initial.data();
            accepted = session.receive({static_cast<const unsigned char*>(bytes.data()), bytes.size()});
            initial.consume(bytes.size());
        } else {
            transport.expires_at(session.deadline());
            auto [ec, count] = co_await stream.async_read_some(net::buffer(buffer, read_bytes), as_result);
            if (failed(ec, metrics)) {
                co_return;
            }
            accepted = session.receive({buffer.data(), count});
        }
    }
}
}

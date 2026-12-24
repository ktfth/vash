#pragma once

#include "conn.hpp"
#include "h2.hpp"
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
#include <memory>

namespace vash {
namespace beast = boost::beast;
namespace ws = beast::websocket;
inline constexpr auto as_result = net::as_tuple(net::use_awaitable);

inline bool failed(beast::error_code ec, Metrics& metrics) {
    if (ec == beast::error::timeout || ec == net::error::timed_out) {
        ++metrics.deadlines;
    }
    return static_cast<bool>(ec);
}

template <class Stream>
net::awaitable<void> websocket(Stream& stream, const RequestParser& parser, Metrics& metrics) {
    auto& transport = beast::get_lowest_layer(stream);
    transport.expires_never();
    ws::stream<Stream&, false> socket(stream);
    socket.read_message_max(body_limit);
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

template <class Stream>
net::awaitable<void> send_h1(Stream& stream, Reply reply, bool keep_alive, bool head, Metrics& metrics) {
    http::response<http::string_body> response{static_cast<http::status>(reply.status), 11};
    response.set(http::field::content_type, reply.type);
    response.keep_alive(keep_alive);
    response.content_length(reply.body.size());
    if (!head) {
        response.body() = std::move(reply.body);
    }
    beast::get_lowest_layer(stream).expires_after(write_deadline);
    auto [ec, size] = co_await http::async_write(stream, response, as_result);
    static_cast<void>(size);
    failed(ec, metrics);
    if (ec) {
        throw beast::system_error(ec);
    }
}

template <class Stream>
net::awaitable<void> http1(Stream& stream, beast::flat_buffer& input, Metrics& metrics,
                          H2::Clock::time_point until = H2::Clock::now() + request_deadline) {
    auto& transport = beast::get_lowest_layer(stream);
    for (;;) {
        transport.expires_at(until);
        RequestParser parser;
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
        const auto header_count = std::distance(req.begin(), req.end());
        if (ws::is_upgrade(req)) {
            if (target == "/ws" && parser.is_done() && input.size() == 0) {
                co_await websocket(stream, parser, metrics);
                co_return;
            }
            ++metrics.rejected;
            co_await send_h1(stream, {400, "text/plain", "invalid upgrade\n"}, false, false, metrics);
            co_return;
        }
        transport.expires_after(request_deadline);
        std::array<char, 4096> discard;
        while (!parser.is_done()) {
            auto& body = parser.get().body();
            body.data = discard.data();
            body.size = discard.size();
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
        if (header_count != std::distance(req.begin(), req.end())) {
            ++metrics.rejected;
            co_await send_h1(stream, {400, "text/plain", "unexpected trailer\n"}, false, false, metrics);
            co_return;
        }
        ++metrics.h1_requests;
        const bool keep_alive = req.keep_alive();
        co_await send_h1(stream, route(req.method_string(), target, metrics), keep_alive,
                         req.method() == http::verb::head, metrics);
        if (!keep_alive) {
            co_return;
        }
        until = H2::Clock::now() + request_deadline;
    }
}

template <class Stream>
net::awaitable<void> http2(Stream& stream, beast::flat_buffer& initial, Metrics& metrics) {
    H2 session(metrics);
    auto& transport = beast::get_lowest_layer(stream);
    std::array<unsigned char, 8192> input;
    bool accepted = true;
    for (;;) {
        // Flush promptly so the peer receives SETTINGS and flow-control updates.
        transport.expires_at(std::min(H2::Clock::now() + write_deadline, session.deadline()));
        for (auto bytes = session.next_output(); !bytes.empty(); bytes = session.next_output()) {
            auto [ec, written] = co_await net::async_write(stream, net::buffer(bytes.data(), bytes.size()),
                                                           as_result);
            if (failed(ec, metrics) || written != bytes.size()) {
                co_return;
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
            auto [ec, count] = co_await stream.async_read_some(net::buffer(input), as_result);
            if (failed(ec, metrics)) {
                co_return;
            }
            accepted = session.receive({input.data(), count});
        }
    }
}
}

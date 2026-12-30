#include "gateway.hpp"
#include "parser.hpp"
#include <boost/asio/as_tuple.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <boost/asio/write.hpp>
#include <boost/beast/core.hpp>
#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <limits>
#include <memory>
#include <memory_resource>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace vash {
namespace {
namespace beast = boost::beast;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using Stream = beast::tcp_stream;
constexpr auto result = net::as_tuple(net::use_awaitable);
using Buffer = beast::flat_static_buffer<8192>;
using Parser = http::response_parser<http::buffer_body, std::pmr::polymorphic_allocator<char>>;

constexpr std::string_view sample_request =
    "GET /api/sample HTTP/1.1\r\nHost: 127.0.0.1:9091\r\n\r\n";
constexpr std::string_view stream_request =
    "GET /api/stream HTTP/1.1\r\nHost: 127.0.0.1:9091\r\nConnection: close\r\n\r\n";

constexpr std::string_view head_start =
    "HTTP/1.1 200 OK\r\n"
    "Content-Type: application/json\r\n"
    "Cache-Control: no-store, no-transform\r\n"
    "X-Content-Type-Options: nosniff\r\n"
    "Server-Timing: upstream;dur=";
constexpr std::string_view head_upstream = "\r\nX-Vash-Upstream: go\r\n";
constexpr std::string_view head_close = "Connection: close\r\n";
constexpr std::string_view head_length = "Content-Length: ";
constexpr std::string_view head_end = "\r\n\r\n";
constexpr std::size_t max_digits = std::numeric_limits<std::uint64_t>::digits10 + 1;
constexpr std::size_t max_ms = max_digits + 7;
constexpr std::size_t max_head = 320;
constexpr std::size_t max_body = 4096;
static_assert(head_start.size() + max_ms + head_upstream.size() + head_close.size() +
                  head_length.size() + max_digits + head_end.size() <= max_head);

// Buffers live with the connection, so a pooled request does not allocate them again.
struct Upstream {
    explicit Upstream(const Stream::executor_type& executor) : socket(executor) {}
    Stream socket;
    Buffer buffer;
    // The body is parsed after max_head bytes, leaving room to put the head right before it.
    std::array<char, max_head + max_body> reply;
    // Kept out of the coroutine frame so Asio can recycle it. Response fields use scratch
    // first; header_limit bounds any overflow to the heap. The parser must die before the arena.
    alignas(std::max_align_t) std::array<char, 1024> scratch;
    std::optional<std::pmr::monotonic_buffer_resource> arena;
    std::optional<Parser> parser;

    void clear() {
        parser.reset();
        arena.reset();
    }
    // Each response gets a new arena over the same scratch, so nothing accumulates.
    Parser* restart() {
        clear();
        arena.emplace(scratch.data(), scratch.size());
        return &parser.emplace(std::piecewise_construct, std::tuple<>{}, std::make_tuple(&*arena));
    }
};

// One pool per io_context. Vash runs this context on one thread.
struct Pool : net::execution_context::service {
    inline static net::execution_context::id id;
    explicit Pool(net::execution_context& ctx) : service(ctx) {}
    struct Idle {
        std::unique_ptr<Upstream> connection;
        Clock::time_point since;
    };
    std::vector<Idle> idle;
    unsigned active = 0;
    unsigned streams = 0;
    void shutdown() override { idle.clear(); }
    std::unique_ptr<Upstream> take() {
        while (!idle.empty()) {
            auto slot = std::move(idle.back());
            idle.pop_back();
            if (Clock::now() - slot.since < 5s) {
                return std::move(slot.connection);
            }
        }
        return {};
    }
};

struct Lease {
    Pool& pool;
    bool events;
    ~Lease() {
        --pool.active;
        pool.streams -= events;
    }
};

net::awaitable<bool> failure(Stream& client, unsigned code) {
    http::response<http::string_body> reply{static_cast<http::status>(code), 11};
    reply.set(http::field::content_type, "application/json");
    reply.set(http::field::cache_control, "no-store");
    reply.keep_alive(false);
    reply.body() = "{\"error\":\"upstream unavailable\"}\n";
    reply.prepare_payload();
    client.expires_after(2s);
    co_await http::async_write(client, reply, result);
    co_return false;
}

unsigned status(beast::error_code ec) {
    return ec == beast::error::timeout ? 504 : 502;
}

// Small writes normally fit in the socket buffer. Send without suspending and let
// the caller await only the remainder, under the stream's usual deadline.
std::size_t send_now(Stream& stream, net::const_buffer bytes, beast::error_code& ec) {
    auto& socket = stream.socket();
    if (!socket.non_blocking()) {
        socket.non_blocking(true, ec);
        if (ec) {
            ec = {};
            return 0;
        }
    }
    const std::size_t sent = socket.write_some(bytes, ec);
    if (ec == net::error::would_block || ec == net::error::try_again ||
        ec == net::error::interrupted) {
        ec = {};
        return 0;
    }
    return sent;
}

// parse() and receive() mirror the outcomes of http::async_read without its
// scheduler round trip when the bytes are already buffered.
beast::error_code parse(Buffer& buffer, Parser& parser) {
    beast::error_code ec;
    const std::size_t used = parser.put(buffer.cdata(), ec);
    buffer.consume(used);
    if (ec == http::error::need_more) {
        ec = {};
        if (buffer.size() == buffer.max_size()) {
            ec = http::error::buffer_overflow;
        }
    }
    return ec;
}

beast::error_code receive(Buffer& buffer, Parser& parser, beast::error_code ec, std::size_t size) {
    buffer.commit(size);
    if (ec == net::error::eof) {
        if (!parser.got_some()) {
            return http::error::end_of_stream;
        }
        ec = {};
        parser.put_eof(ec);
        return ec;
    }
    return ec ? ec : parse(buffer, parser);
}

// Microseconds as milliseconds with six decimals, like "%f" but without floating point.
// Needs max_ms bytes.
char* write_ms(char* out, std::uint64_t us) {
    out = std::to_chars(out, out + max_digits, us / 1000).ptr;
    const auto rest = static_cast<unsigned>(us % 1000);
    *out++ = '.';
    *out++ = static_cast<char>('0' + rest / 100);
    *out++ = static_cast<char>('0' + rest / 10 % 10);
    *out++ = static_cast<char>('0' + rest % 10);
    return std::fill_n(out, 3, '0');
}

// Puts the head directly before the parsed body and returns both as one buffer.
net::const_buffer finish_reply(Upstream& upstream, std::size_t length, std::uint64_t us,
                               bool keep_alive) {
    std::array<char, max_head> head;
    char* out = head.data();
    const auto text = [&out](std::string_view part) {
        out = std::copy(part.begin(), part.end(), out);
    };
    text(head_start);
    out = write_ms(out, us);
    text(head_upstream);
    if (!keep_alive) {
        text(head_close);
    }
    text(head_length);
    out = std::to_chars(out, out + max_digits, static_cast<std::uint64_t>(length)).ptr;
    text(head_end);
    const auto size = static_cast<std::size_t>(out - head.data());
    char* begin = upstream.reply.data() + (max_head - size);
    std::copy(head.data(), out, begin);
    return {begin, size + length};
}

// Separate from proxy_go so the SSE serializer and chunks do not enlarge the JSON frame.
// The caller owns upstream and keeps it alive until this finishes.
net::awaitable<bool> relay_events(Stream& client, Upstream& upstream, Clock::time_point deadline,
                                  std::uint64_t us, bool keep_alive) {
    http::response<http::empty_body> out{http::status::ok, 11};
    std::array<char, max_ms> elapsed;
    out.set(http::field::content_type, "text/event-stream");
    out.set(http::field::cache_control, "no-store, no-transform");
    out.set("X-Content-Type-Options", "nosniff");
    out.set("Server-Timing", "upstream;dur=" + std::string(elapsed.data(), write_ms(elapsed.data(), us)));
    out.set("X-Vash-Upstream", "go");
    out.keep_alive(keep_alive);
    out.chunked(true);
    http::response_serializer<http::empty_body> serializer{out};
    client.expires_at(deadline);
    upstream.socket.expires_at(deadline);
    auto [error, written] = co_await http::async_write_header(client, serializer, result);
    if (error) {
        co_return false;
    }
    Parser& parser = *upstream.parser;
    auto& body = parser.get().body();
    char* const data = upstream.reply.data() + max_head;
    while (!parser.is_done()) {
        body.data = data;
        body.size = max_body;
        auto [ec, n] = co_await http::async_read_some(upstream.socket, upstream.buffer, parser, result);
        if (ec && ec != http::error::need_buffer) {
            co_return false;
        }
        const auto used = max_body - body.size;
        if (used) {
            // Await the downstream write before reading the next piece.
            auto chunk = http::make_chunk(net::buffer(data, used));
            auto [write_ec, size] = co_await net::async_write(client, chunk, result);
            if (write_ec) {
                co_return false;
            }
        }
    }
    auto end = http::make_chunk_last();
    auto [ec, n] = co_await net::async_write(client, end, result);
    co_return !ec && keep_alive;
}
}

// Asio only recycles small frames (about 1 KB). Keep large objects in Upstream or relay_events.

net::awaitable<bool> proxy_go(Stream& client, bool events, bool keep_alive) {
    auto& pool = net::use_service<Pool>(client.get_executor().context());
    if (pool.active >= 32 || (events && pool.streams >= 8)) {
        co_return co_await failure(client, 503);
    }
    ++pool.active;
    pool.streams += events;
    Lease lease{pool, events};
    const auto start = Clock::now();
    // No client-provided address, URL, headers, credentials or body cross this boundary.
    const tcp::endpoint backend{net::ip::address_v4::loopback(), 9091};
    const std::string_view request_text = events ? stream_request : sample_request;
    const net::const_buffer request(request_text.data(), request_text.size());
    auto upstream = events ? nullptr : pool.take();
    const bool cached = static_cast<bool>(upstream);
    for (int attempt = 0; ; ++attempt) {
        if (!upstream) {
            upstream = std::make_unique<Upstream>(client.get_executor());
            upstream->socket.expires_at(start + 1s);
            auto [connect_ec] = co_await upstream->socket.async_connect(backend, result);
            if (connect_ec) {
                co_return co_await failure(client, status(connect_ec));
            }
        }
        upstream->socket.expires_at(start + 2s);
        beast::error_code ec;
        const std::size_t sent = send_now(upstream->socket, request, ec);
        if (!ec && sent < request.size()) {
            auto [write_ec, rest] = co_await net::async_write(upstream->socket, request + sent, result);
            ec = write_ec;
        }
        Parser* const parser = upstream->restart();
        parser->header_limit(4096);
        parser->body_limit(events ? 16384 : max_body);
        while (!ec && !parser->is_header_done()) {
            auto& buffer = upstream->buffer;
            auto [read_ec, n] = co_await upstream->socket.async_read_some(
                buffer.prepare(buffer.max_size() - buffer.size()), result);
            ec = receive(buffer, *parser, read_ec, n);
        }
        if (!ec) {
            break;
        }
        // Only replay the idempotent GET on a stale pooled connection before a response.
        if (!cached || attempt != 0 || parser->got_some() || Clock::now() >= start + 1s) {
            co_return co_await failure(client, status(ec));
        }
        upstream.reset();
    }
    Parser* const parser = &*upstream->parser;
    const auto& response = parser->get();
    const char* type = events ? "text/event-stream" : "application/json";
    if (response.result_int() != 200 || response[http::field::content_type] != type) {
        co_return co_await failure(client, 502);
    }
    const auto us = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count());
    if (events) {
        co_return co_await relay_events(client, *upstream, start + 8s, us, keep_alive);
    }
    auto& buffer = upstream->buffer;
    auto& body = parser->get().body();
    body.data = upstream->reply.data() + max_head;
    body.size = max_body;
    parser->eager(true);
    beast::error_code ec;
    // The body usually arrived with the header, so this normally finishes without a read.
    if (!parser->is_done() && buffer.size() != 0) {
        ec = parse(buffer, *parser);
    }
    while (!ec && !parser->is_done()) {
        auto [read_ec, n] = co_await upstream->socket.async_read_some(
            buffer.prepare(buffer.max_size() - buffer.size()), result);
        ec = receive(buffer, *parser, read_ec, n);
    }
    if (ec || body.size == max_body) {
        co_return co_await failure(client, status(ec));
    }
    const auto idle_since = Clock::now();
    const auto reply = finish_reply(*upstream, max_body - body.size, us, keep_alive);
    const std::size_t sent = send_now(client, reply, ec);
    if (!ec && sent < reply.size()) {
        client.expires_after(2s);
        auto [write_ec, rest] = co_await net::async_write(client, reply + sent, result);
        ec = write_ec;
    }
    // Pool only after the write: the reply bytes belong to this connection.
    if (parser->keep_alive() && buffer.size() == 0 && pool.idle.size() < 8) {
        upstream->socket.expires_never();
        // Ends the parser's lifetime; parser, response and body are not used after this.
        upstream->clear();
        pool.idle.push_back({std::move(upstream), idle_since});
    }
    co_return !ec && keep_alive;
}
}

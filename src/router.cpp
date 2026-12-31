#include "h1.hpp"
#include "app.hpp"
#include "project.hpp"

#include <algorithm>
#include <sstream>

namespace vash {
namespace {
constexpr char health[] = "{\"status\":\"ok\"}\n";
}

H1Message make_h1(const Reply& reply, bool keep_alive, bool head) {
    namespace http = boost::beast::http;
    H1Message message{static_cast<http::status>(reply.status), 11};
    message.set(http::field::content_type, reply.type);
    message.set("X-Content-Type-Options", "nosniff");
    message.set("Content-Security-Policy", browser_policy);
    message.keep_alive(keep_alive);
    if (!head) {
        message.body() = {reply.body.data(), reply.body.size()};
    }
    message.content_length(reply.body.size());
    return message;
}

const H1Message* cached_h1(const Reply& reply) {
    // Beast creates an independent serializer for each concurrent write.
    if (reply.body.data() == home_page) {
        static const auto page = make_h1(reply, true, false);
        return &page;
    }
    if (reply.body.data() == studio) {
        static const auto app = make_h1(reply, true, false);
        return &app;
    }
    if (reply.body.data() == health) {
        static const auto probe = make_h1(reply, true, false);
        return &probe;
    }
    if (reply.body.data() == pulse_page) {
        static const auto pulse = make_h1(reply, true, false);
        return &pulse;
    }
    if (reply.body.data() == arena_page) {
        static const auto arena = make_h1(reply, true, false);
        return &arena;
    }
    if (reply.body.data() == fluxo_page) {
        static const auto fluxo = make_h1(reply, true, false);
        return &fluxo;
    }
    return nullptr;
}

std::array<std::uint32_t, 3> WriteStats::percentiles() const {
    if (count == 0) {
        return {};
    }
    auto ordered = recent;
    const auto n = std::min<std::uint64_t>(count, ordered.size());
    std::sort(ordered.begin(), ordered.begin() + n);
    const auto rank = [&](unsigned p) { return ordered[(n * p - 1) / 100]; };
    return {rank(50), rank(95), rank(99)};
}

std::string Metrics::render() const {
    std::ostringstream out;
    out << "# TYPE vash_connections gauge\n"
        << "vash_connections " << connections << '\n'
        << "# TYPE vash_connections_accepted_total counter\n"
        << "vash_connections_accepted_total " << accepted << '\n'
        << "# TYPE vash_connections_refused_total counter\n"
        << "vash_connections_refused_total " << refused << '\n'
        << "# TYPE vash_requests_total counter\n"
        << "vash_requests_total{protocol=\"h1\"} " << h1_requests << '\n'
        << "vash_requests_total{protocol=\"h2\"} " << h2_requests << '\n'
        << "# TYPE vash_requests_rejected_total counter\n"
        << "vash_requests_rejected_total " << rejected << '\n'
        << "# TYPE vash_deadlines_total counter\n"
        << "vash_deadlines_total " << deadlines << '\n'
        << "# TYPE vash_websocket_upgrades_total counter\n"
        << "vash_websocket_upgrades_total " << upgrades << '\n';
    const auto series = [&](const char* name, const char* kind, auto h1, auto h2) {
        out << "# TYPE " << name << ' ' << kind << '\n'
            << name << "{protocol=\"h1\"} " << h1 << '\n'
            << name << "{protocol=\"h2\"} " << h2 << '\n';
    };
    series("vash_writes_total", "counter", h1_writes.count, h2_writes.count);
    series("vash_write_bytes_total", "counter", h1_writes.bytes, h2_writes.bytes);
    series("vash_writes_ge_1ms_total", "counter", h1_writes.slow, h2_writes.slow);
    const auto h1 = h1_writes.percentiles();
    const auto h2 = h2_writes.percentiles();
    series("vash_write_p50_microseconds", "gauge", h1[0], h2[0]);
    series("vash_write_p95_microseconds", "gauge", h1[1], h2[1]);
    series("vash_write_p99_microseconds", "gauge", h1[2], h2[2]);
    return out.str();
}

Reply route(std::string_view method, std::string_view target, const Metrics& metrics, MetricsAccess access) {
#ifdef VASH_INTERFERENCE
    if (method == "GET" && target == "/small") {
        static const std::string small(1024, 's');
        return {200, "application/octet-stream", small};
    }
    if (method == "GET" && target == "/large") {
        static const std::string large(8 * 1024 * 1024, 'L');
        return {200, "application/octet-stream", large};
    }
#endif
    const auto* cfg = project();
    if (!cfg && target == "/" && method == "GET") {
        return {200, "text/html; charset=utf-8", home_page};
    }
    const auto path = target.substr(0, target.find('?'));
    if (!cfg && method == "POST" && path == "/") {
        return {200, "text/plain", "vash\n"};
    }
    if (method != "GET" && method != "HEAD") {
        return {405, "text/plain", "method not allowed\n"};
    }
    if (!cfg && (path == "/" || path == "/inicio" || path == "/inicio/")) {
        return {200, "text/html; charset=utf-8", home_page};
    }
    if (path == "/healthz") {
        return {200, "application/json", health};
    }
    if (path == "/metrics" && access == MetricsAccess::allow && (!cfg || cfg->metrics)) {
        auto snapshot = std::make_unique<const std::string>(metrics.render());
        return {200, "text/plain; version=0.0.4", *snapshot, std::move(snapshot)};
    }
    if (cfg) {
        return asset(path);
    }
    if (path == "/app" || path == "/app/") {
        return {200, "text/html; charset=utf-8", studio};
    }
    if (path == "/pulse" || path == "/pulse/") {
        return {200, "text/html; charset=utf-8", pulse_page};
    }
    if (path == "/fluxo" || path == "/fluxo/") {
        return {200, "text/html; charset=utf-8", fluxo_page};
    }
    if (path == "/arena" || path == "/arena/") {
        return {200, "text/html; charset=utf-8", arena_page};
    }
    return {404, "text/plain", "not found\n"};
}
}

#include "h1.hpp"
#include "app.hpp"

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
    return nullptr;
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
    return out.str();
}

Reply route(std::string_view method, std::string_view target, const Metrics& metrics, MetricsAccess access) {
    const auto path = target.substr(0, target.find('?'));
    if (method != "GET" && method != "HEAD" && !(method == "POST" && path == "/")) {
        return {405, "text/plain", "method not allowed\n"};
    }
    if (path == "/healthz") {
        return {200, "application/json", health};
    }
    if (path == "/metrics" && access == MetricsAccess::allow) {
        auto snapshot = std::make_unique<const std::string>(metrics.render());
        return {200, "text/plain; version=0.0.4", *snapshot, std::move(snapshot)};
    }
    if (path == "/app" || path == "/app/") {
        return {200, "text/html; charset=utf-8", studio};
    }
    if (method == "POST") {
        return {200, "text/plain", "vash\n"};
    }
    if (path == "/" || path == "/inicio" || path == "/inicio/") {
        return {200, "text/html; charset=utf-8", home_page};
    }
    return {404, "text/plain", "not found\n"};
}
}

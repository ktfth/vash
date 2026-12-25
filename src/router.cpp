#include "router.hpp"
#include "app.hpp"

#include <sstream>

namespace vash {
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

Reply route(std::string_view method, std::string_view target, const Metrics& metrics) {
    const auto path = target.substr(0, target.find('?'));
    if (method != "GET" && method != "HEAD" && !(method == "POST" && path == "/")) {
        return {405, "text/plain", "method not allowed\n"};
    }
    if (path == "/healthz") {
        return {200, "application/json", "{\"status\":\"ok\"}\n"};
    }
    if (path == "/metrics") {
        return {200, "text/plain; version=0.0.4", metrics.render()};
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

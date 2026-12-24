#include "conn_impl.hpp"

namespace vash {
net::awaitable<void> plain_connection(tcp::socket socket, Metrics& metrics) {
    beast::tcp_stream stream(std::move(socket));
    beast::flat_buffer initial(header_limit);
    const auto until = H2::Clock::now() + request_deadline;
    stream.expires_at(until);
    while (initial.size() < 4) {
        auto [ec, count] = co_await stream.async_read_some(initial.prepare(4096), as_result);
        if (failed(ec, metrics)) {
            co_return;
        }
        initial.commit(count);
    }
    if (std::string_view(static_cast<const char*>(initial.data().data()), 4) == "PRI ") {
        co_await http2(stream, initial, metrics);
    } else {
        co_await http1(stream, initial, metrics, until);
    }
}
}

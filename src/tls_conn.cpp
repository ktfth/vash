#include "conn_impl.hpp"

#include <boost/asio/ssl/stream.hpp>

namespace vash {
net::awaitable<void> tls_connection(tcp::socket socket, Metrics& metrics, ssl::context& context) {
    ssl::stream<beast::tcp_stream> stream(std::move(socket), context);
    auto& transport = beast::get_lowest_layer(stream);
    transport.expires_after(request_deadline);
    auto [ec] = co_await stream.async_handshake(ssl::stream_base::server, as_result);
    if (failed(ec, metrics)) {
        co_return;
    }
    const unsigned char* negotiated = nullptr;
    unsigned length = 0;
    SSL_get0_alpn_selected(stream.native_handle(), &negotiated, &length);
    beast::flat_buffer initial(header_limit);
    if (length == 2 && negotiated[0] == 'h' && negotiated[1] == '2') {
        co_await http2(stream, initial, metrics);
    } else {
        co_await http1(stream, initial, metrics);
    }
    if (transport.socket().is_open()) {
        transport.expires_after(write_deadline);
        auto [shutdown_error] = co_await stream.async_shutdown(as_result);
        failed(shutdown_error, metrics);
    }
}
}

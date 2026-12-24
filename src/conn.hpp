#pragma once

#include "metrics.hpp"

#include <boost/asio/awaitable.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ssl/context.hpp>

#include <string>

namespace vash {
namespace net = boost::asio;
namespace ssl = net::ssl;
using net::ip::tcp;

void configure_tls(ssl::context& context, const std::string& cert, const std::string& key);
net::awaitable<void> plain_connection(tcp::socket socket, Metrics& metrics);
net::awaitable<void> tls_connection(tcp::socket socket, Metrics& metrics, ssl::context& context);
}

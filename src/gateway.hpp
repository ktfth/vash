#pragma once
#include "conn.hpp"
#include <boost/beast/core/tcp_stream.hpp>

namespace vash {
net::awaitable<bool> proxy_go(boost::beast::tcp_stream& client, bool events, bool keep_alive);
}

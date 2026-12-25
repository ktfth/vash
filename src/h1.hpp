#pragma once

#include "router.hpp"

#include <boost/beast/http.hpp>

namespace vash {
using H1Message = boost::beast::http::response<boost::beast::http::span_body<const char>>;

H1Message make_h1(const Reply& reply, bool keep_alive, bool head);
const H1Message* cached_h1(const Reply& reply);
}

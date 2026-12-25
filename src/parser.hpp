#pragma once

#include <boost/beast/http.hpp>

#include <chrono>
#include <cstddef>
#include <memory_resource>
#include <optional>
#include <string_view>

namespace vash {
inline constexpr std::size_t header_limit = 16 * 1024;
inline constexpr std::size_t target_limit = 2048;
inline constexpr std::size_t body_limit = 64 * 1024;
inline constexpr std::size_t field_limit = 64;
inline constexpr std::size_t connection_limit = 128;
inline constexpr std::size_t stream_limit = 32;
inline constexpr auto request_deadline = std::chrono::seconds(3);
inline constexpr auto write_deadline = std::chrono::seconds(3);

namespace http = boost::beast::http;
using RequestParser = http::request_parser<http::buffer_body, std::pmr::polymorphic_allocator<char>>;

// Returns an HTTP status for a rejected header or zero when accepted.
unsigned parse_header(std::string_view raw, RequestParser& parser);
bool origin_target(std::string_view target);
std::optional<std::string_view> request_path(std::string_view method, std::string_view target);
}

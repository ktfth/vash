#include "parser.hpp"

#include <boost/beast/core/string.hpp>
#include <boost/asio/ip/address_v6.hpp>

#include <algorithm>

namespace vash {
namespace {
bool ascii_alnum(unsigned char ch) {
    return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
}

bool hex_digit(unsigned char ch) {
    return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
}

bool uri_component(std::string_view value, std::string_view extra) {
    constexpr std::string_view common = "-._~!$&'()*+;=";
    for (std::size_t index = 0; index < value.size(); ++index) {
        const auto ch = value[index];
        if (ch == '%') {
            if (index + 2 >= value.size() || !hex_digit(value[index + 1]) || !hex_digit(value[index + 2])) {
                return false;
            }
            index += 2;
        } else if (!ascii_alnum(ch) && common.find(ch) == std::string_view::npos &&
                   extra.find(ch) == std::string_view::npos) {
            return false;
        }
    }
    return true;
}

bool valid_host(std::string_view authority) {
    if (authority.empty()) {
        return false;
    }
    std::string_view suffix;
    if (authority.front() == '[') {
        const auto close = authority.find(']');
        if (close == std::string_view::npos || authority.substr(1, close - 1).find('%') != std::string_view::npos) {
            return false;
        }
        boost::system::error_code ec;
        boost::asio::ip::make_address_v6(authority.substr(1, close - 1), ec);
        if (ec) {
            return false;
        }
        suffix = authority.substr(close + 1);
    } else {
        const auto host = authority.substr(0, authority.find(':'));
        if (host.empty() || !uri_component(host, "")) {
            return false;
        }
        suffix = authority.substr(host.size());
    }
    return suffix.empty() || (suffix.front() == ':' && std::all_of(
        suffix.begin() + 1, suffix.end(), [](unsigned char ch) { return ch >= '0' && ch <= '9'; }));
}

bool valid_wire_lines(std::string_view raw) {
    auto rest = raw.substr(raw.find("\r\n") + 2);
    for (std::size_t count = 0; rest != "\r\n"; ++count) {
        const auto end = rest.find("\r\n");
        if (end == std::string_view::npos || end == 0 || count == field_limit ||
            rest.front() == ' ' || rest.front() == '\t') {
            return false;
        }
        const auto line = rest.substr(0, end);
        if (line.find_first_of("\r\n") != std::string_view::npos) {
            return false;
        }
        rest.remove_prefix(end + 2);
    }
    return true;
}
}

bool origin_target(std::string_view target) {
    return target.starts_with('/') && uri_component(target, "/?:@,");
}

std::optional<std::string_view> request_path(std::string_view method, std::string_view target) {
    if (origin_target(target)) {
        return target;
    }
    if (method == "OPTIONS" && target == "*") {
        return target;
    }
    const auto scheme_end = target.find("://");
    if (scheme_end == std::string_view::npos ||
        !(boost::beast::iequals(target.substr(0, scheme_end), "http") ||
          boost::beast::iequals(target.substr(0, scheme_end), "https"))) {
        return std::nullopt;
    }
    target.remove_prefix(scheme_end + 3);
    const auto authority = target.substr(0, target.find_first_of("/?"));
    if (!valid_host(authority)) {
        return std::nullopt;
    }
    target.remove_prefix(authority.size());
    if (target.empty() || (target.starts_with('?') && uri_component(target, "/?:@,"))) {
        return "/";
    }
    return origin_target(target) ? std::optional(target) : std::nullopt;
}

unsigned parse_header(std::string_view raw, RequestParser& parser) {
    if (raw.size() > header_limit) {
        return 431;
    }
    const auto line_end = raw.find("\r\n");
    if (line_end == std::string_view::npos || !raw.ends_with("\r\n\r\n") ||
        !valid_wire_lines(raw)) {
        return 400;
    }
    const auto line = raw.substr(0, line_end);
    const auto first = line.find(' ');
    const auto last = line.rfind(' ');
    if (first == std::string_view::npos || first == last ||
        line.find(' ', first + 1) != last) {
        return 400;
    }
    if (line.substr(last + 1) != "HTTP/1.1") {
        return 505;
    }
    const auto target = line.substr(first + 1, last - first - 1);
    if (target.size() > target_limit) {
        return 414;
    }
    parser.header_limit(header_limit);
    parser.body_limit(body_limit);
    boost::system::error_code ec;
    const auto consumed = parser.put(boost::asio::buffer(raw.data(), raw.size()), ec);
    if (ec == http::error::body_limit) {
        return 413;
    }
    if (ec || !parser.is_header_done() || consumed != raw.size()) {
        return 400;
    }
    const auto& request = parser.get();
    if (!request_path(line.substr(0, first), target) || request.count(http::field::host) != 1 ||
        !valid_host(request[http::field::host]) ||
        request.count(http::field::content_length) > 1 ||
        request.count(http::field::transfer_encoding) > 1 ||
        request[http::field::content_length].find(',') != std::string_view::npos) {
        return 400;
    }
    if (request.count(http::field::transfer_encoding) != 0 &&
        (request.count(http::field::content_length) != 0 ||
         !boost::beast::iequals(request[http::field::transfer_encoding], "chunked"))) {
        return 400;
    }
    if (request.count(http::field::expect) != 0) {
        return 417;
    }
    return 0;
}
}

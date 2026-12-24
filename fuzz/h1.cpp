#include "parser.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, std::size_t size) {
    const std::string_view input(reinterpret_cast<const char*>(data), size);
    const auto end = input.find("\r\n\r\n");
    if (end == std::string_view::npos) {
        return 0;
    }
    vash::RequestParser parser;
    if (vash::parse_header(input.substr(0, end + 4), parser) != 0) {
        return 0;
    }
    std::array<char, 4096> body;
    auto remaining = input.substr(end + 4);
    while (!remaining.empty() && !parser.is_done()) {
        boost::system::error_code error;
        parser.get().body() = {body.data(), body.size(), false};
        const auto consumed = parser.put(boost::asio::buffer(remaining.data(), remaining.size()), error);
        if ((error && error != vash::http::error::need_buffer) || consumed == 0) {
            break;
        }
        remaining.remove_prefix(consumed);
    }
    return 0;
}

#include "h2.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, std::size_t size) {
    vash::Metrics metrics;
    vash::H2 session(metrics);
    constexpr std::string_view preface = "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n";
    const std::array<unsigned char, 9> settings{0, 0, 0, NGHTTP2_SETTINGS, 0, 0, 0, 0, 0};
    if (!session.receive({reinterpret_cast<const unsigned char*>(preface.data()), preface.size()}) ||
        !session.receive(settings)) {
        return 0;
    }
    while (!session.next_output().empty()) {}
    while (size != 0 && session.wants_input()) {
        const auto chunk = std::min<std::size_t>(size, 4096);
        if (!session.receive({data, chunk})) {
            break;
        }
        data += chunk;
        size -= chunk;
        while (!session.next_output().empty()) {}
    }
    return 0;
}

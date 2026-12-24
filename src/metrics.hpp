#pragma once

#include <cstdint>
#include <string>

namespace vash {
struct Metrics {
    std::uint64_t connections = 0;
    std::uint64_t accepted = 0;
    std::uint64_t refused = 0;
    std::uint64_t h1_requests = 0;
    std::uint64_t h2_requests = 0;
    std::uint64_t rejected = 0;
    std::uint64_t deadlines = 0;
    std::uint64_t upgrades = 0;

    std::string render() const;
};
}

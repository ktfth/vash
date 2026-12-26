#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <string>

namespace vash {
// Owned by the single I/O thread. Only a scrape sorts a copy of the window.
struct WriteStats {
    using Clock = std::chrono::steady_clock;
    std::uint64_t count = 0;
    std::uint64_t bytes = 0;
    std::uint64_t slow = 0;
    std::array<std::uint32_t, 256> recent{};

    void record(Clock::duration elapsed, std::size_t size) noexcept {
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count();
        recent[count % recent.size()] = static_cast<std::uint32_t>(us);
        ++count;
        bytes += size;
        slow += us >= 1000;
    }

    std::array<std::uint32_t, 3> percentiles() const;
};

struct Metrics {
    std::uint64_t connections = 0;
    std::uint64_t accepted = 0;
    std::uint64_t refused = 0;
    std::uint64_t h1_requests = 0;
    std::uint64_t h2_requests = 0;
    std::uint64_t rejected = 0;
    std::uint64_t deadlines = 0;
    std::uint64_t upgrades = 0;
    WriteStats h1_writes;
    WriteStats h2_writes;

    std::string render() const;
};
}

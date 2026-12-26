#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

// Binary-only WebSocket labs (/ws/pulse, /ws/arena). All logic here is pure or
// takes an injected steady_clock time point; nothing is persisted. The room is
// meant for a single io_context thread and is not synchronized.
namespace vash::lab {
using Clock = std::chrono::steady_clock;

inline constexpr std::size_t pulse_min = 8;
inline constexpr std::size_t pulse_max = 4096;
inline constexpr std::size_t input_size = 6;
inline constexpr std::size_t max_players = 100;
inline constexpr std::size_t snapshot_max = 8 + 6 * max_players + 4;
inline constexpr int world_w = 1000;
inline constexpr int world_h = 600;
inline constexpr double max_speed = 300.0;  // units per second
inline constexpr double max_step = 0.1;     // seconds of movement credited per command
inline constexpr int orb_radius = 26;
inline constexpr double rate_per_second = 60.0;
inline constexpr double rate_burst = 12.0;

// Empty Origin (no header) is accepted; otherwise it must be http(s)://<Host>
// or the public site origin when served from the Fly host.
bool origin_allowed(std::string_view host, std::optional<std::string_view> origin);

// Pulse accepts binary frames of pulse_min..pulse_max bytes.
constexpr bool pulse_valid(std::size_t size) { return size >= pulse_min && size <= pulse_max; }

// Token bucket per connection: 60/s, burst 12.
class RateLimit {
public:
    bool allow(Clock::time_point now);

private:
    double tokens_ = rate_burst;
    Clock::time_point last_{};
    bool started_ = false;
};

struct Command {
    std::uint32_t seq;
    int dx;
    int dy;
};
// Exactly 6 bytes: seq u32BE, dx i8, dy i8, each in {-1,0,1}.
std::optional<Command> parse_command(std::span<const std::uint8_t> input);

class Arena {
public:
    // Holds a slot; releases it on destruction (also on errors).
    class Lease {
    public:
        Lease(Lease&& other) noexcept : room_(other.room_), slot_(other.slot_) { other.room_ = nullptr; }
        Lease& operator=(Lease&&) = delete;
        Lease(const Lease&) = delete;
        Lease& operator=(const Lease&) = delete;
        ~Lease() {
            if (room_) {
                room_->leave(slot_);
            }
        }
        std::uint8_t slot() const { return slot_; }

    private:
        friend class Arena;
        Lease(Arena& room, std::uint8_t slot) : room_(&room), slot_(slot) {}
        Arena* room_;
        std::uint8_t slot_;
    };

    explicit Arena(std::uint32_t seed = 0x9e3779b9u) : seed_(seed ? seed : 1u) { reset(); }

    // nullopt when the room already holds max_players connections.
    std::optional<Lease> join(Clock::time_point now);

    // Validates and applies one command, then writes the shared snapshot of all
    // ships to out. Returns bytes written, or 0 when the command is invalid
    // (bad size/values, seq repeated or going backwards) or out is too small.
    std::size_t command(std::uint8_t slot, std::span<const std::uint8_t> input, Clock::time_point now,
                        std::span<std::uint8_t> out);

    std::size_t players() const { return count_; }

private:
    struct Ship {
        bool active = false;
        bool has_seq = false;
        std::uint32_t seq = 0;
        double x = 0;
        double y = 0;
        std::uint16_t score = 0;
        Clock::time_point last{};
    };
    void leave(std::uint8_t slot);
    void reset();
    std::uint32_t next();
    void place_orb();

    std::array<Ship, max_players> ships_{};
    std::size_t count_ = 0;
    std::uint32_t seed_;
    std::uint32_t rng_ = 1;
    int orb_x_ = 0;
    int orb_y_ = 0;
};

// The single room shared by TLS and plain listeners.
Arena& shared_arena();
}

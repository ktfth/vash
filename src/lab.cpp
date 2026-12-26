#include "lab.hpp"

#include <algorithm>
#include <cmath>

namespace vash::lab {
namespace {
constexpr std::string_view public_origin = "https://vash-for-real.aldeia-viva.com.br";
constexpr std::string_view fly_host = "vash-ktfth.fly.dev";

void put16(std::uint8_t* p, unsigned v) {
    p[0] = static_cast<std::uint8_t>(v >> 8);
    p[1] = static_cast<std::uint8_t>(v);
}
}

bool origin_allowed(std::string_view host, std::optional<std::string_view> origin) {
    if (!origin) {
        return true;
    }
    if (origin->empty() || host.empty()) {
        return false;
    }
    if (host == fly_host && *origin == public_origin) {
        return true;
    }
    for (const std::string_view scheme : {std::string_view("http://"), std::string_view("https://")}) {
        if (origin->starts_with(scheme)) {
            return origin->substr(scheme.size()) == host;
        }
    }
    return false;
}

bool RateLimit::allow(Clock::time_point now) {
    if (!started_) {
        started_ = true;
    } else if (now > last_) {
        tokens_ = std::min(rate_burst, tokens_ + std::chrono::duration<double>(now - last_).count() * rate_per_second);
    }
    last_ = std::max(last_, now);
    if (tokens_ < 1.0) {
        return false;
    }
    tokens_ -= 1.0;
    return true;
}

std::optional<Command> parse_command(std::span<const std::uint8_t> in) {
    if (in.size() != input_size) {
        return std::nullopt;
    }
    const auto axis = [](std::uint8_t v) -> std::optional<int> {
        if (v == 0 || v == 1) {
            return v;
        }
        if (v == 0xFF) {
            return -1;
        }
        return std::nullopt;
    };
    const auto dx = axis(in[4]);
    const auto dy = axis(in[5]);
    if (!dx || !dy) {
        return std::nullopt;
    }
    const std::uint32_t seq = (std::uint32_t{in[0]} << 24) | (std::uint32_t{in[1]} << 16) |
                              (std::uint32_t{in[2]} << 8) | in[3];
    return Command{seq, *dx, *dy};
}

std::uint32_t Arena::next() {
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return rng_;
}

void Arena::place_orb() {
    orb_x_ = static_cast<int>(next() % world_w);
    orb_y_ = static_cast<int>(next() % world_h);
}

void Arena::reset() {
    ships_ = {};
    count_ = 0;
    rng_ = seed_;
    place_orb();
}

std::optional<Arena::Lease> Arena::join(Clock::time_point now) {
    if (count_ >= max_players) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < ships_.size(); ++i) {
        if (!ships_[i].active) {
            ships_[i] = Ship{};
            ships_[i].active = true;
            ships_[i].x = next() % world_w;
            ships_[i].y = next() % world_h;
            ships_[i].last = now;
            ++count_;
            return Lease(*this, static_cast<std::uint8_t>(i));
        }
    }
    return std::nullopt;
}

void Arena::leave(std::uint8_t slot) {
    if (slot < ships_.size() && ships_[slot].active) {
        ships_[slot].active = false;
        if (--count_ == 0) {
            reset();
        }
    }
}

std::size_t Arena::command(std::uint8_t slot, std::span<const std::uint8_t> input, Clock::time_point now,
                           std::span<std::uint8_t> out) {
    const auto cmd = parse_command(input);
    if (!cmd || slot >= ships_.size() || !ships_[slot].active || out.size() < snapshot_max) {
        return 0;
    }
    auto& me = ships_[slot];
    if (me.has_seq && cmd->seq <= me.seq) {
        return 0;
    }
    me.has_seq = true;
    me.seq = cmd->seq;

    const double dt = std::clamp(std::chrono::duration<double>(now - me.last).count(), 0.0, max_step);
    me.last = std::max(me.last, now);
    const double reach = max_speed * dt * (cmd->dx && cmd->dy ? 0.7071067811865476 : 1.0);
    me.x = std::clamp(me.x + cmd->dx * reach, 0.0, world_w - 1.0);
    me.y = std::clamp(me.y + cmd->dy * reach, 0.0, world_h - 1.0);

    const int px = static_cast<int>(me.x);
    const int py = static_cast<int>(me.y);
    const int ox = px - orb_x_;
    const int oy = py - orb_y_;
    if (ox * ox + oy * oy <= orb_radius * orb_radius) {
        if (me.score < UINT16_MAX) {
            ++me.score;
        }
        place_orb();
    }

    auto* p = out.data();
    p[0] = static_cast<std::uint8_t>(cmd->seq >> 24);
    p[1] = static_cast<std::uint8_t>(cmd->seq >> 16);
    p[2] = static_cast<std::uint8_t>(cmd->seq >> 8);
    p[3] = static_cast<std::uint8_t>(cmd->seq);
    p[4] = slot;
    p[5] = static_cast<std::uint8_t>(count_);
    put16(p + 6, me.score);
    std::size_t at = 8;
    for (std::size_t i = 0; i < ships_.size(); ++i) {
        const auto& ship = ships_[i];
        if (!ship.active) {
            continue;
        }
        p[at] = static_cast<std::uint8_t>(i);
        // 6 bytes per ship, network order: slot8 | x12 | y12 | score16.
        static_assert(world_w <= 4096 && world_h <= 4096);
        const auto xy = (static_cast<unsigned>(ship.x) << 12) | static_cast<unsigned>(ship.y);
        p[at + 1] = static_cast<std::uint8_t>(xy >> 16);
        put16(p + at + 2, xy);
        put16(p + at + 4, ship.score);
        at += 6;
    }
    put16(p + at, static_cast<unsigned>(orb_x_));
    put16(p + at + 2, static_cast<unsigned>(orb_y_));
    return at + 4;
}

Arena& shared_arena() {
    static Arena arena(static_cast<std::uint32_t>(Clock::now().time_since_epoch().count()));
    return arena;
}
}

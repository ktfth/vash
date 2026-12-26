#include "lab.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <string>
#include <vector>

namespace {
using namespace vash::lab;
using namespace std::chrono_literals;
constexpr Clock::time_point start{};
using Packet = std::array<std::uint8_t, 6>;
using Snapshot = std::array<std::uint8_t, snapshot_max>;

int x(const Snapshot& s) { return (s[9] << 4) | (s[10] >> 4); }
int y(const Snapshot& s) { return ((s[10] & 15) << 8) | s[11]; }

class PulseCases : public testing::TestWithParam<int> {};
class ArenaCases : public testing::TestWithParam<int> {};

TEST_P(PulseCases, RejectAndRecover) {
    const int i = GetParam();
    if (i < 500) {
        // Both sides of the length contract, including the empty message.
        const auto size = i < 8 ? i : 4097 + i - 8;
        EXPECT_FALSE(pulse_valid(size));
        EXPECT_TRUE(pulse_valid(4096 - i));
    } else if (i < 750) {
        RateLimit limit;
        for (int j = 0; j < 12; ++j) {
            ASSERT_TRUE(limit.allow(start));
        }
        const auto elapsed = std::chrono::microseconds((i - 500) * 66);
        EXPECT_FALSE(limit.allow(start + elapsed));
        EXPECT_TRUE(limit.allow(start + 17ms));
        EXPECT_FALSE(limit.allow(start + 17ms));
    } else {
        const auto host = "pulse" + std::to_string(i) + ".example";
        const auto origin = "https://" + host;
        EXPECT_FALSE(origin_allowed(host, origin + ".invalid"));
        EXPECT_TRUE(origin_allowed(host, origin));
    }
}

TEST_P(ArenaCases, RejectWithoutStateChange) {
    const int i = GetParam();
    Arena room(1 + i);
    auto player = room.join(start);
    ASSERT_TRUE(player);
    Snapshot result{};
    Packet cmd{0, 0, 1, 0, 0, 0};
    const auto slot = player->slot();
    ASSERT_EQ(room.command(slot, cmd, start, result), 18U);
    const auto before = result;
    cmd[3] = 1;
    if (i < 500) {
        cmd[i < 250 ? 4 : 5] = static_cast<std::uint8_t>(2 + i % 250);
        EXPECT_EQ(room.command(slot, cmd, start + 10ms, result), 0U);
    } else if (i < 750) {
        cmd = {0, 0, 0, static_cast<std::uint8_t>(i - 500), 1, 0};
        EXPECT_EQ(room.command(slot, cmd, start + 10ms, result), 0U);
    } else {
        cmd[4] = 1;
        auto short_output = std::span(result).first((i - 750) * 2);
        EXPECT_EQ(room.command(slot, cmd, start + 10ms, short_output), 0U);
    }
    EXPECT_EQ(before, result);
    cmd = {0, 0, 1, 1, 0, 0};
    ASSERT_EQ(room.command(slot, cmd, start + 20ms, result), 18U);
    EXPECT_TRUE(std::equal(before.begin() + 8, before.begin() + 13, result.begin() + 8));
}

INSTANTIATE_TEST_SUITE_P(Lab, PulseCases, testing::Range(0, 1000));
INSTANTIATE_TEST_SUITE_P(Lab, ArenaCases, testing::Range(0, 1000));

TEST(Labs, SharedScoreMatchesPersonalScoreBeyond255) {
    Arena room(42);
    auto pilot = room.join(start);
    auto observer = room.join(start);
    ASSERT_TRUE(pilot && observer);
    Snapshot state{};
    auto word = [&](int i) { return 256 * state[i] + state[i+1]; };
    auto axis = [](int distance) -> std::uint8_t {
        return std::abs(distance) < 15 ? 0 : (distance > 0 ? 1 : 255);
    };
    Packet cmd{};
    for (int i = 1; i <= 20000; ++i) {
        cmd[2] = i >> 8;
        cmd[3] = i & 255;
        auto now = start + 100ms * i;
        ASSERT_EQ(room.command(pilot->slot(), cmd, now, state), 24U);
        if (word(6) == 256) {
            ASSERT_EQ(room.command(observer->slot(), cmd, now, state), 24U);
            EXPECT_EQ(word(12), 256);
            return;
        }
        cmd[4] = axis(word(20) - x(state));
        cmd[5] = axis(word(22) - y(state));
    }
    FAIL() << "pilot never reached 256 points";
}

TEST(Labs, RoomCapacityAndLeaseCleanup) {
    Arena room;
    std::vector<Arena::Lease> players;
    for (unsigned i = 0; i < 100; ++i) {
        auto player = room.join(start);
        ASSERT_TRUE(player);
        EXPECT_EQ(player->slot(), i);
        players.push_back(std::move(*player));
    }
    EXPECT_FALSE(room.join(start));
    players.clear();
    EXPECT_EQ(room.players(), 0U);
    auto player = room.join(start);
    ASSERT_TRUE(player);
    EXPECT_EQ(player->slot(), 0);
}

TEST(Labs, OriginAndBoundaries) {
    EXPECT_TRUE(origin_allowed("vash-ktfth.fly.dev", "https://vash-for-real.aldeia-viva.com.br"));
    EXPECT_FALSE(origin_allowed("vash-ktfth.fly.dev", "null"));
    EXPECT_FALSE(origin_allowed("example", ""));
    EXPECT_TRUE(pulse_valid(8));
    EXPECT_TRUE(pulse_valid(4096));
    EXPECT_FALSE(parse_command({}));
    Arena room;
    auto player = room.join(start);
    ASSERT_TRUE(player);
    Snapshot first{}, second{};
    Packet cmd{0, 0, 0, 17, 1, 1};
    ASSERT_EQ(room.command(player->slot(), cmd, start, first), 18U);
    EXPECT_EQ(room.command(player->slot(), cmd, start + 1s, second), 0U);
    ++cmd[3];
    ASSERT_EQ(room.command(player->slot(), cmd, start + 1s, second), 18U);
    for (auto pos : {x, y}) {
        EXPECT_LE(pos(second) - pos(first), 22);
    }
}
}

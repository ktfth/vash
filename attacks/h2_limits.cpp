#include "h2.hpp"

#include <gtest/gtest.h>
#include <sys/resource.h>

#include <array>
#include <string_view>

namespace {
// Fixed in-process fixtures. Only the server's memory parser is exercised.
class H2Limits : public testing::Test {
protected:
    vash::Metrics metrics;
    vash::H2 session{metrics};

    void SetUp() override {
        constexpr std::string_view preface = NGHTTP2_CLIENT_MAGIC;
        ASSERT_TRUE(session.receive({reinterpret_cast<const uint8_t*>(preface.data()), preface.size()}));
        constexpr std::array<uint8_t, 9> settings{0, 0, 0, NGHTTP2_SETTINGS};
        ASSERT_TRUE(session.receive(settings));
        ASSERT_FALSE(goaway());
    }

    bool goaway() {
        for (auto frame = session.next_output(); !frame.empty(); frame = session.next_output()) {
            if (frame.size() >= 17 && frame[3] == NGHTTP2_GOAWAY) {
                return true;
            }
        }
        return false;
    }

    void TearDown() override {
        rusage usage{};
        ASSERT_EQ(getrusage(RUSAGE_SELF, &usage), 0);
        RecordProperty("peak_rss_kib", static_cast<int>(usage.ru_maxrss));
        EXPECT_EQ(metrics.connections, 0U);
    }
};

TEST_F(H2Limits, ResetBudget) {
    // Cancel an unfinished request. The extra cancellation must cause GOAWAY.
    std::array<uint8_t, 15> request{0, 0, 6, NGHTTP2_HEADERS, NGHTTP2_FLAG_END_HEADERS,
                                    0, 0, 0, 1, 0x82, 0x86, 0x84, 1, 1, 'x'};
    std::array<uint8_t, 13> cancel{0, 0, 4, NGHTTP2_RST_STREAM, 0, 0, 0, 0, 1,
                                   0, 0, 0, NGHTTP2_CANCEL};
    for (int i = 0; i <= 32; ++i) {
        request[8] = cancel[8] = static_cast<uint8_t>(2 * i + 1);
        ASSERT_TRUE(session.receive(request));
        ASSERT_TRUE(session.receive(cancel));
        ASSERT_EQ(goaway(), i == 32);
    }
    EXPECT_EQ(metrics.h2_requests, 0U);
}

TEST_F(H2Limits, ContinuationBudget) {
    // Split the authority "localhost" across the boundary of a valid GET.
    std::array<uint8_t, 14> start{0, 0, 5, NGHTTP2_HEADERS, NGHTTP2_FLAG_END_STREAM,
                                  0, 0, 0, 1, 0x82, 0x86, 0x84, 1, 9};
    constexpr std::string_view host = "localhost";
    for (uint8_t id : {1, 3}) {
        start[8] = id;
        ASSERT_TRUE(session.receive(start));
        for (const char ch : host.substr(0, 7)) {
            const std::array<uint8_t, 10> part{0, 0, 1, NGHTTP2_CONTINUATION, 0, 0, 0, 0, id,
                                                static_cast<uint8_t>(ch)};
            ASSERT_TRUE(session.receive(part));
        }
        if (id == 1) {
            const std::array<uint8_t, 11> end{0, 0, 2, NGHTTP2_CONTINUATION, NGHTTP2_FLAG_END_HEADERS,
                                               0, 0, 0, id, 's', 't'};
            ASSERT_TRUE(session.receive(end));
            ASSERT_FALSE(goaway());
            ASSERT_EQ(metrics.h2_requests, 1U);
        } else {
            const std::array<uint8_t, 10> eighth{0, 0, 1, NGHTTP2_CONTINUATION, 0, 0, 0, 0, id, 's'};
            const std::array<uint8_t, 10> ninth{0, 0, 1, NGHTTP2_CONTINUATION, NGHTTP2_FLAG_END_HEADERS,
                                                0, 0, 0, id, 't'};
            ASSERT_TRUE(session.receive(eighth));
            EXPECT_FALSE(session.receive(ninth));
            EXPECT_EQ(metrics.rejected, 1U);
            EXPECT_EQ(metrics.h2_requests, 1U);
        }
    }
}
}

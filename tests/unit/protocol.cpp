#include "h1.hpp"
#include "h2.hpp"
#include "parser.hpp"
#include "router.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <string>

namespace {
unsigned parse(std::string_view header) {
    vash::RequestParser parser;
    return vash::parse_header(header, parser);
}

TEST(Http1, AcceptsSingleLengthAndSingleChunkedCoding) {
    EXPECT_EQ(parse("POST / HTTP/1.1\r\nHost: localhost\r\nContent-Length: 3\r\n\r\n"), 0U);
    EXPECT_EQ(parse("POST / HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n"), 0U);
}

TEST(Http1, PreservesUriAndAuthorityCharacterSets) {
    constexpr std::string_view common =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~!$&'()*+;=";
    for (unsigned i = 0; i < 256; ++i) {
        const auto ch = static_cast<char>(i);
        const bool ordinary = common.find(ch) != std::string_view::npos;
        const bool path = std::string_view("/?:@,").find(ch) != std::string_view::npos;
        EXPECT_EQ(vash::origin_target(std::string("/a") + ch + "z"), ordinary || path) << i;
        const auto absolute = std::string("http://a") + ch + "z/";
        EXPECT_EQ(vash::request_path("GET", absolute).has_value(),
                  ordinary || ch == '/' || ch == '?') << i;
    }
    EXPECT_TRUE(vash::origin_target("/a%2Fb"));
    EXPECT_FALSE(vash::origin_target("/a%2G"));
}

TEST(Http1, RejectsAmbiguousFraming) {
    const std::array<std::string_view, 5> invalid{{
        "Content-Length: 0\r\nTransfer-Encoding: chunked",
        "Transfer-Encoding: chunked\r\nContent-Length: 0",
        "Content-Length: 0\r\nContent-Length: 0",
        "Content-Length: 0, 0",
        "Transfer-Encoding: gzip, chunked",
    }};
    for (const auto fields : invalid) {
        EXPECT_EQ(parse("POST / HTTP/1.1\r\nHost: localhost\r\n" + std::string(fields) + "\r\n\r\n"),
                  400U) << fields;
    }
}

TEST(Http1, CapsHeadersBodyAndTarget) {
    EXPECT_EQ(parse("GET / HTTP/1.1\r\nHost: localhost\r\nX: " +
                    std::string(vash::header_limit, 'a') + "\r\n\r\n"), 431U);
    EXPECT_EQ(parse("GET /" + std::string(vash::target_limit, 'a') + " HTTP/1.1\r\nHost: x\r\n\r\n"),
              414U);
    EXPECT_EQ(parse("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: " +
                    std::to_string(vash::body_limit + 1) + "\r\n\r\n"), 413U);
}

TEST(Http1, RejectsMissingHostAndObsoleteLineFolding) {
    EXPECT_EQ(parse("GET / HTTP/1.1\r\n\r\n"), 400U);
    EXPECT_EQ(parse("GET / HTTP/1.1\r\nHost: x\r\nX: a\r\n b\r\n\r\n"), 400U);
}

TEST(Http1, RecognizesMixedCaseFieldsAtTheFieldLimit) {
    std::string fields = "GET / HTTP/1.1\r\n";
    for (std::size_t i = 1; i < vash::field_limit; ++i) {
        fields += "X-Info: value\r\n";
    }
    EXPECT_EQ(parse(fields + "hOsT: localhost\r\n\r\n"), 0U);
    EXPECT_EQ(parse(fields + "X: one-more\r\nHost: localhost\r\n\r\n"), 400U);
    EXPECT_EQ(parse("GET / HTTP/1.1\r\nHost: a\r\neXpEcT: other\r\n\r\n"), 417U);
}

TEST(Http2, AdvertisesConnectionSettingsAndRequiresPreface) {
    vash::Metrics metrics;
    vash::H2 session(metrics);
    const auto output = session.next_output();
    ASSERT_GE(output.size(), 9U);
    EXPECT_EQ(output[3], NGHTTP2_SETTINGS);
    const std::array<unsigned char, 24> invalid{};
    EXPECT_FALSE(session.receive(invalid));
    EXPECT_EQ(metrics.rejected, 1U);
}

TEST(Http2, PartialInputDoesNotExtendConnectionDeadline) {
    vash::Metrics metrics;
    vash::H2 session(metrics);
    const auto deadline = session.deadline();
    const std::array<unsigned char, 2> prefix{'P', 'R'};
    EXPECT_TRUE(session.receive(prefix));
    EXPECT_EQ(session.deadline(), deadline);
}

TEST(Router, HealthAndMethodSemantics) {
    vash::Metrics metrics;
    EXPECT_EQ(vash::route("GET", "/healthz?probe=1", metrics).body, "{\"status\":\"ok\"}\n");
    EXPECT_EQ(vash::route("DELETE", "/healthz", metrics).status, 405);
    EXPECT_EQ(vash::route("GET", "/missing", metrics).status, 404);
}

TEST(Router, ReusesImmutablePagesButSnapshotsMetrics) {
    vash::Metrics metrics;
    for (auto path : {"/", "/app", "/pulse", "/arena"}) {
        const auto first = vash::route("GET", path, metrics);
        const auto second = vash::route("HEAD", path, metrics);
        EXPECT_EQ(first.body.data(), second.body.data());
        const auto* cached = vash::cached_h1(first);
        ASSERT_NE(cached, nullptr);
        EXPECT_EQ(cached->body().data(), first.body.data());
        EXPECT_EQ(cached, vash::cached_h1(second));
    }
    EXPECT_EQ(vash::route("GET", "/metrics", metrics).status, 404);
    EXPECT_EQ(vash::route("HEAD", "/metrics?test", metrics).status, 404);
    const auto before = vash::route("GET", "/metrics", metrics, vash::MetricsAccess::allow);
    ++metrics.accepted;
    const auto after = vash::route("GET", "/metrics", metrics, vash::MetricsAccess::allow);
    EXPECT_NE(before.body, after.body);
    EXPECT_EQ(vash::cached_h1(before), nullptr);
}

TEST(Metrics, WriteTimingStartsEmpty) {
    const vash::Metrics metrics;
    const auto snapshot = metrics.render();
    EXPECT_NE(snapshot.find("vash_write_p99_microseconds{protocol=\"h2\"} 0\n"), std::string::npos);
    EXPECT_NE(snapshot.find("vash_writes_total{protocol=\"h1\"} 0\n"), std::string::npos);
}

TEST(Metrics, RecentWritesWrapWithoutResettingTotals) {
    using namespace std::chrono_literals;
    vash::WriteStats writes;
    writes.record(1ms, 12);
    EXPECT_EQ(writes.slow, 1U);
    EXPECT_EQ(writes.percentiles()[0], 1000U);
    for (int us = 256; us > 0; --us) {
        writes.record(std::chrono::microseconds(us), 2);
    }
    EXPECT_EQ(writes.percentiles(), (std::array<std::uint32_t, 3>{128, 244, 254}));
    EXPECT_EQ(writes.count, 257U);
    EXPECT_EQ(writes.slow, 1U);
    EXPECT_EQ(writes.bytes, 524U);
}

TEST(Router, ServesEmbeddedStudio) {
    vash::Metrics metrics;
    const auto app = vash::route("GET", "/app?preview=1", metrics);
    ASSERT_EQ(app.status, 200);
    EXPECT_EQ(app.type, "text/html; charset=utf-8");
    EXPECT_TRUE(app.body.starts_with("<!doctype html>"));
    EXPECT_NE(app.body.find("<canvas"), std::string::npos);
    EXPECT_EQ(vash::route("HEAD", "/app/", metrics).body.size(), app.body.size());
    EXPECT_EQ(vash::route("POST", "/app", metrics).status, 405);
}
}

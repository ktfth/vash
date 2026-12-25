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

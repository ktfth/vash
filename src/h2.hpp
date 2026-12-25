#pragma once

#include "router.hpp"

#include <nghttp2/nghttp2.h>

#include <chrono>
#include <array>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>

namespace vash {
class H2 {
public:
    using Clock = std::chrono::steady_clock;

    explicit H2(Metrics& metrics, MetricsAccess access = MetricsAccess::deny);
    ~H2();
    H2(const H2&) = delete;
    H2& operator=(const H2&) = delete;

    bool receive(std::span<const unsigned char> bytes);
    std::span<const unsigned char> next_output();
    bool wants_input() const;
    Clock::time_point deadline() const;

private:
    struct Stream {
        Clock::time_point expires;
        std::size_t header_bytes = 0;
        std::size_t fields = 0;
        std::size_t body_bytes = 0;
        bool complete = false;
        std::string method;
        std::string target;
        Reply response{};
        std::size_t sent = 0;
    };

    static int begin_frame(nghttp2_session*, const nghttp2_frame_hd*, void*) noexcept;
    static int begin(nghttp2_session*, const nghttp2_frame*, void*) noexcept;
    static int header(nghttp2_session*, const nghttp2_frame*, const uint8_t*, size_t,
                      const uint8_t*, size_t, uint8_t, void*) noexcept;
    static int data(nghttp2_session*, uint8_t, int32_t, const uint8_t*, size_t, void*) noexcept;
    static int frame(nghttp2_session*, const nghttp2_frame*, void*) noexcept;
    static int close(nghttp2_session*, int32_t, uint32_t, void*) noexcept;
    static ssize_t read_body(nghttp2_session*, int32_t, uint8_t*, size_t,
                             uint32_t*, nghttp2_data_source*, void*) noexcept;

    int respond(int32_t id, Stream& stream);
    int refuse(int32_t id, uint32_t error);

    Metrics& metrics_;
    MetricsAccess access_;
    Clock::time_point idle_deadline_;
    int32_t highest_stream_id_ = -1;
    std::array<std::pair<int32_t, int32_t>, 64> skipped_ids_{};
    std::size_t gap_count_ = 0;
    std::unordered_map<int32_t, Stream> streams_;
    std::unique_ptr<nghttp2_session, decltype(&nghttp2_session_del)> session_{
        nullptr, nghttp2_session_del};
};
}

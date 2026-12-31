#include "h2.hpp"

#include "parser.hpp"
#include "router.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <string_view>

#if NGHTTP2_VERSION_NUM < 0x013b00
#error nghttp2 1.59 or newer is required
#endif

namespace vash {
namespace {
void check(int result) {
    if (result < 0) {
        throw std::runtime_error(nghttp2_strerror(result));
    }
}

nghttp2_nv field(std::string_view name, std::string_view value) {
    return {reinterpret_cast<uint8_t*>(const_cast<char*>(name.data())),
            reinterpret_cast<uint8_t*>(const_cast<char*>(value.data())),
            name.size(), value.size(), NGHTTP2_NV_FLAG_NONE};
}
}

H2::H2(Metrics& metrics, MetricsAccess access)
    : metrics_(metrics), access_(access), idle_deadline_(Clock::now() + request_deadline) {
    nghttp2_session_callbacks* raw_callbacks = nullptr;
    check(nghttp2_session_callbacks_new(&raw_callbacks));
    const std::unique_ptr<nghttp2_session_callbacks, decltype(&nghttp2_session_callbacks_del)>
        callbacks(raw_callbacks, nghttp2_session_callbacks_del);
    nghttp2_session_callbacks_set_on_begin_frame_callback(callbacks.get(), begin_frame);
    nghttp2_session_callbacks_set_on_begin_headers_callback(callbacks.get(), begin);
    nghttp2_session_callbacks_set_on_header_callback(callbacks.get(), header);
    nghttp2_session_callbacks_set_on_data_chunk_recv_callback(callbacks.get(), data);
    nghttp2_session_callbacks_set_on_frame_recv_callback(callbacks.get(), frame);
    nghttp2_session_callbacks_set_on_stream_close_callback(callbacks.get(), close);

    nghttp2_option* raw_options = nullptr;
    check(nghttp2_option_new(&raw_options));
    const std::unique_ptr<nghttp2_option, decltype(&nghttp2_option_del)>
        options(raw_options, nghttp2_option_del);
    nghttp2_option_set_stream_reset_rate_limit(options.get(), 32, 8);
    nghttp2_option_set_max_continuations(options.get(), 8);
    nghttp2_option_set_max_outbound_ack(options.get(), 32);
    nghttp2_option_set_max_settings(options.get(), 32);
    nghttp2_session* raw_session = nullptr;
    check(nghttp2_session_server_new2(&raw_session, callbacks.get(), this, options.get()));
    session_.reset(raw_session);

    const std::array<nghttp2_settings_entry, 2> settings{{
        {NGHTTP2_SETTINGS_MAX_CONCURRENT_STREAMS, stream_limit},
        {NGHTTP2_SETTINGS_MAX_HEADER_LIST_SIZE, header_limit},
    }};
    check(nghttp2_submit_settings(session_.get(), NGHTTP2_FLAG_NONE, settings.data(), settings.size()));
}

H2::~H2() = default;

bool H2::receive(std::span<const unsigned char> bytes) {
#ifdef VASH_PROGRESS_TRIAL
    // Only expire output streams on input. A silent connection is already
    // bounded by idle_deadline_. nghttp2 owns removal via the close callback.
    const auto now = Clock::now();
    for (auto& [id, stream] : streams_) {
        if (stream.complete && stream.expires <= now) {
            if (nghttp2_submit_rst_stream(session_.get(), NGHTTP2_FLAG_NONE, id, NGHTTP2_CANCEL) < 0) {
                return false;
            }
            stream.expires = Clock::time_point::max();
            ++metrics_.deadlines;
        }
    }
#endif
    const auto result = nghttp2_session_mem_recv(session_.get(), bytes.data(), bytes.size());
    if (result != static_cast<ssize_t>(bytes.size())) {
        ++metrics_.rejected;
        return false;
    }
    return true;
}

std::span<const unsigned char> H2::next_output() {
    const unsigned char* bytes = nullptr;
    const auto size = nghttp2_session_mem_send(session_.get(), &bytes);
    check(static_cast<int>(size));
    return {bytes, static_cast<std::size_t>(size)};
}

bool H2::wants_input() const {
    return nghttp2_session_want_read(session_.get()) != 0;
}

H2::Clock::time_point H2::deadline() const {
    auto deadline = idle_deadline_;
    for (const auto& entry : streams_) {
#ifdef VASH_PROGRESS_TRIAL
        if (entry.second.complete) {
            continue;
        }
#endif
        deadline = std::min(deadline, entry.second.expires);
    }
    return deadline;
}

int H2::begin_frame(nghttp2_session* session, const nghttp2_frame_hd* header, void* user) noexcept {
    const auto id = header->stream_id;
    if (header->type != NGHTTP2_HEADERS || id <= 0 || id % 2 == 0) {
        return 0;
    }
    auto& self = *static_cast<H2*>(user);
    if (id > self.highest_stream_id_) {
        if (id - 2 > self.highest_stream_id_) {
            if (self.gap_count_ == self.skipped_ids_.size()) {
                return nghttp2_session_terminate_session(session, NGHTTP2_NO_ERROR);
            }
            self.skipped_ids_[self.gap_count_++] = {self.highest_stream_id_ + 2, id - 2};
        }
        self.highest_stream_id_ = id;
        return 0;
    }
    // A known gap cannot hold an open stream or trailers in flight after a reset.
    for (std::size_t index = 0; index < self.gap_count_; ++index) {
        const auto [first, last] = self.skipped_ids_[index];
        if (id >= first && id <= last) {
            ++self.metrics_.rejected;
            return nghttp2_session_terminate_session(session, NGHTTP2_PROTOCOL_ERROR);
        }
    }
    return 0;
}

int H2::begin(nghttp2_session*, const nghttp2_frame* frame, void* user) noexcept {
    auto& self = *static_cast<H2*>(user);
    if (frame->headers.cat == NGHTTP2_HCAT_REQUEST) {
        if (self.streams_.size() >= stream_limit) {
            return self.refuse(frame->hd.stream_id, NGHTTP2_REFUSED_STREAM);
        }
        try {
            self.streams_.try_emplace(frame->hd.stream_id).first->second.expires =
                Clock::now() + request_deadline;
        } catch (...) {
            return NGHTTP2_ERR_CALLBACK_FAILURE;
        }
    }
    return 0;
}

int H2::header(nghttp2_session*, const nghttp2_frame* frame, const uint8_t* name, size_t name_size,
               const uint8_t* value, size_t value_size, uint8_t, void* user) noexcept {
    auto& self = *static_cast<H2*>(user);
    const auto found = self.streams_.find(frame->hd.stream_id);
    if (found == self.streams_.end()) {
        return 0;
    }
    auto& stream = found->second;
    stream.header_bytes += name_size + value_size + 32;
    if (stream.header_bytes > header_limit || ++stream.fields > field_limit) {
        return self.refuse(frame->hd.stream_id, NGHTTP2_ENHANCE_YOUR_CALM);
    }
    if (frame->headers.cat != NGHTTP2_HCAT_REQUEST) {
        return 0;
    }
    const std::string_view key(reinterpret_cast<const char*>(name), name_size);
    const std::string_view text(reinterpret_cast<const char*>(value), value_size);
    if (key == ":path" && text.size() > target_limit) {
        return self.refuse(frame->hd.stream_id, NGHTTP2_ENHANCE_YOUR_CALM);
    }
    try {
        if (key == ":path") {
            stream.target = text;
        } else if (key == ":method") {
            stream.method = text;
        }
    } catch (...) {
        return NGHTTP2_ERR_CALLBACK_FAILURE;
    }
    return 0;
}

int H2::data(nghttp2_session*, uint8_t, int32_t id, const uint8_t*, size_t size, void* user) noexcept {
    auto& self = *static_cast<H2*>(user);
    const auto found = self.streams_.find(id);
    if (found != self.streams_.end() && (found->second.body_bytes += size) > body_limit) {
        const auto result = self.refuse(id, NGHTTP2_ENHANCE_YOUR_CALM);
        // nghttp2 uses the queued reset to discard the rest of the stream's data.
        return result == NGHTTP2_ERR_CALLBACK_FAILURE ? result : 0;
    }
    return 0;
}

int H2::frame(nghttp2_session*, const nghttp2_frame* frame, void* user) noexcept {
    if ((frame->hd.type != NGHTTP2_HEADERS && frame->hd.type != NGHTTP2_DATA) ||
        (frame->hd.flags & NGHTTP2_FLAG_END_STREAM) == 0) {
        return 0;
    }
    auto& self = *static_cast<H2*>(user);
    const auto found = self.streams_.find(frame->hd.stream_id);
    if (found == self.streams_.end() || found->second.complete) {
        return 0;
    }
    try {
        return self.respond(found->first, found->second);
    } catch (...) {
        return NGHTTP2_ERR_CALLBACK_FAILURE;
    }
}

int H2::close(nghttp2_session*, int32_t id, uint32_t, void* user) noexcept {
    static_cast<H2*>(user)->streams_.erase(id);
    return 0;
}

ssize_t H2::read_body(nghttp2_session*, int32_t, uint8_t* destination, size_t capacity,
                      uint32_t* flags, nghttp2_data_source* source, [[maybe_unused]] void* user) noexcept {
    auto& stream = *static_cast<Stream*>(source->ptr);
    const auto body = stream.response.body;
    const auto size = std::min(capacity, body.size() - stream.sent);
    std::memcpy(destination, body.data() + stream.sent, size);
    stream.sent += size;
#ifdef VASH_PROGRESS_TRIAL
    // Only DATA on this stream counts. PING and credit alone cannot extend it.
    constexpr std::size_t quantum = 32 * 1024;
    if (stream.sent / quantum != (stream.sent - size) / quantum) {
        stream.expires = Clock::now() + write_deadline;
        static_cast<H2*>(user)->idle_deadline_ = stream.expires;
    }
#endif
    if (stream.sent == body.size()) {
        *flags |= NGHTTP2_DATA_FLAG_EOF;
    }
    return static_cast<ssize_t>(size);
}

int H2::respond(int32_t id, Stream& stream) {
    stream.complete = true;
#ifdef VASH_PROGRESS_TRIAL
    stream.expires = Clock::now() + write_deadline;
#endif
    if (stream.body_bytes > body_limit) {
        return 0;
    }
    ++metrics_.h2_requests;
    idle_deadline_ = Clock::now() + request_deadline;
    auto reply = route(stream.method, stream.target, metrics_, access_);
    if (!origin_target(stream.target) && !(stream.method == "OPTIONS" && stream.target == "*")) {
        ++metrics_.rejected;
        reply = {400, "text/plain", "invalid request target\n"};
    }
    const auto status = std::to_string(reply.status);
    const auto length = std::to_string(reply.body.size());
    const std::array<nghttp2_nv, 5> headers{{
        field(":status", status), field("content-type", reply.type), field("content-length", length),
        field("x-content-type-options", "nosniff"), field("content-security-policy", browser_policy),
    }};
    stream.response = std::move(reply);
    nghttp2_data_provider provider{};
    provider.source.ptr = &stream;
    provider.read_callback = read_body;
    const auto result = nghttp2_submit_response(session_.get(), id, headers.data(), headers.size(),
                                               stream.method == "HEAD" ? nullptr : &provider);
    return nghttp2_is_fatal(result) ? NGHTTP2_ERR_CALLBACK_FAILURE : 0;
}

int H2::refuse(int32_t id, uint32_t error) {
    ++metrics_.rejected;
    const auto result = nghttp2_submit_rst_stream(session_.get(), NGHTTP2_FLAG_NONE, id, error);
    return nghttp2_is_fatal(result) ? NGHTTP2_ERR_CALLBACK_FAILURE : NGHTTP2_ERR_TEMPORAL_CALLBACK_FAILURE;
}
}

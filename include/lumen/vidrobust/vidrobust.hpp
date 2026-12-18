#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace lumen::vidrobust {

enum class Container { unknown, mp4, mov, mkv, webm, wav };
enum class Codec { unknown, h264, hevc, av1, vp9, prores, aac, opus, pcm };
enum class MediaKind { video, audio_only };
enum class Severity { info, warning, error, fatal };

enum class ErrorCode {
    invalid_clip_id,
    invalid_layer_id,
    invalid_profile_id,
    empty_uri,
    missing_media,
    permission_denied,
    truncated_header,
    corrupt_header,
    truncated_stream,
    checksum_mismatch,
    invalid_media_format,
    unsupported_container,
    unsupported_codec,
    invalid_dimensions,
    invalid_frame_rate,
    invalid_duration,
    invalid_stream_size,
    invalid_audio_format,
    invalid_audio_channels,
    invalid_sample_rate,
    invalid_time_range,
    invalid_opacity,
    invalid_playback_rate,
    invalid_bitrate,
    invalid_profile,
    profile_mismatch,
    resource_limit,
    decoder_unavailable,
    io_error,
    cancelled,
    unknown
};

struct Rational {
    std::uint32_t numerator{};
    std::uint32_t denominator{};
};

struct Limits {
    std::uint32_t max_width{16384};
    std::uint32_t max_height{16384};
    Rational max_frame_rate{240, 1};
    std::uint64_t max_duration_ms{86'400'000};
    std::uint64_t max_stream_bytes{8ULL * 1024 * 1024 * 1024};
    std::uint32_t max_audio_channels{32};
    std::uint32_t max_sample_rate{384'000};
    std::uint32_t max_bitrate_kbps{1'000'000};
};

struct Error {
    ErrorCode code{ErrorCode::unknown};
    Severity severity{Severity::error};
    std::string field;
    std::string detail;
    bool recoverable{};
};

struct Validation {
    std::vector<Error> errors;

    [[nodiscard]] bool ok() const noexcept;
    [[nodiscard]] bool has(ErrorCode code) const noexcept;
};

struct Clip {
    std::string id;
    std::string uri;
    MediaKind kind{MediaKind::video};
    Container container{Container::unknown};
    Codec video_codec{Codec::unknown};
    Codec audio_codec{Codec::unknown};
    std::uint32_t width{};
    std::uint32_t height{};
    Rational frame_rate{30, 1};
    std::uint64_t duration_ms{};
    std::uint64_t encoded_bytes{};
    std::uint32_t audio_channels{};
    std::uint32_t audio_sample_rate{};

    // Probe-state inputs let callers classify media failures without a decoder.
    bool source_exists{true};
    bool readable{true};
    bool header_complete{true};
    bool header_valid{true};
    bool payload_complete{true};
    bool checksum_valid{true};
};

struct Layer {
    std::string id;
    std::string clip_id;
    std::uint64_t timeline_start_ms{};
    std::uint64_t source_in_ms{};
    std::uint64_t source_out_ms{};
    std::uint16_t opacity_basis_points{10'000};
    Rational playback_rate{1, 1};
    bool enabled{true};
};

struct EncodeProfile {
    std::string id;
    Container container{Container::unknown};
    Codec video_codec{Codec::unknown};
    Codec audio_codec{Codec::unknown};
    std::uint32_t width{};
    std::uint32_t height{};
    Rational frame_rate{30, 1};
    std::uint32_t video_bitrate_kbps{};
    std::uint32_t audio_channels{};
    std::uint32_t audio_sample_rate{};
    std::uint64_t max_output_bytes{1ULL * 1024 * 1024 * 1024};
};

struct DecodeProfile {
    std::string id;
    Container container{Container::unknown};
    bool allow_video{true};
    bool allow_audio_only{true};
    Codec video_codec{Codec::h264};
    Codec audio_codec{Codec::aac};
    std::uint32_t max_width{8192};
    std::uint32_t max_height{8192};
    Rational max_frame_rate{240, 1};
    std::uint32_t max_audio_channels{32};
    std::uint32_t max_sample_rate{384'000};
    std::uint64_t max_stream_bytes{8ULL * 1024 * 1024 * 1024};
};

enum class RecoveryAction {
    none,
    reject,
    retry_read,
    wait_for_media,
    request_permission,
    use_proxy,
    skip_layer,
    clamp_range,
    use_fallback_profile
};

struct RecoveryPolicy {
    bool allow_proxy{true};
    bool allow_skip_layer{};
    bool allow_range_clamp{};
    bool allow_fallback_profile{true};
    std::uint8_t max_read_retries{2};
};

struct RecoveryPlan {
    RecoveryAction action{RecoveryAction::reject};
    bool safe{true};
    bool requires_validation{};
    bool needs_user_action{};
    std::string note;
};

[[nodiscard]] Validation validate_clip(
    const Clip& clip, const Limits& limits = Limits{});
[[nodiscard]] Validation validate_layer(
    const Layer& layer, const Clip& clip, const Limits& limits = Limits{});
[[nodiscard]] Validation validate_encode_profile(
    const EncodeProfile& profile, const Limits& limits = Limits{});
[[nodiscard]] Validation validate_decode_profile(
    const DecodeProfile& profile, const Limits& limits = Limits{});
[[nodiscard]] Validation validate_decode_compatibility(
    const Clip& clip, const DecodeProfile& profile,
    const Limits& limits = Limits{});

[[nodiscard]] RecoveryPlan plan_recovery(
    ErrorCode error, const RecoveryPolicy& policy = RecoveryPolicy{},
    std::uint8_t attempts_used = 0);

} // namespace lumen::vidrobust

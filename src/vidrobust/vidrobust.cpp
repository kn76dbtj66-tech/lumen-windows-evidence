#include "lumen/vidrobust/vidrobust.hpp"

#include <algorithm>
#include <limits>
#include <utility>

namespace lumen::vidrobust {
namespace {

void add(Validation& result, ErrorCode code, std::string field,
         std::string detail, bool recoverable = false,
         Severity severity = Severity::error) {
    result.errors.push_back(
        Error{code, severity, std::move(field), std::move(detail), recoverable});
}

bool is_video_codec(Codec codec) {
    switch (codec) {
    case Codec::h264:
    case Codec::hevc:
    case Codec::av1:
    case Codec::vp9:
    case Codec::prores:
        return true;
    default:
        return false;
    }
}

bool is_audio_codec(Codec codec) {
    switch (codec) {
    case Codec::aac:
    case Codec::opus:
    case Codec::pcm:
        return true;
    default:
        return false;
    }
}

bool container_supports_video(Container container, Codec codec) {
    switch (codec) {
    case Codec::h264:
    case Codec::hevc:
        return container == Container::mp4 || container == Container::mov ||
               container == Container::mkv;
    case Codec::av1:
        return container == Container::mp4 || container == Container::mkv ||
               container == Container::webm;
    case Codec::vp9:
        return container == Container::mkv || container == Container::webm;
    case Codec::prores:
        return container == Container::mov || container == Container::mkv;
    default:
        return false;
    }
}

bool container_supports_audio(Container container, Codec codec) {
    switch (codec) {
    case Codec::aac:
        return container == Container::mp4 || container == Container::mov ||
               container == Container::mkv;
    case Codec::opus:
        return container == Container::mkv || container == Container::webm;
    case Codec::pcm:
        return container == Container::wav || container == Container::mov ||
               container == Container::mkv;
    default:
        return false;
    }
}

bool rate_exceeds(Rational value, Rational maximum) {
    if (value.denominator == 0 || maximum.denominator == 0) {
        return true;
    }
    const auto left = static_cast<std::uint64_t>(value.numerator) *
                      maximum.denominator;
    const auto right = static_cast<std::uint64_t>(maximum.numerator) *
                       value.denominator;
    return left > right;
}

bool valid_rate(Rational value, Rational maximum) {
    return value.numerator != 0 && value.denominator != 0 &&
           maximum.numerator != 0 && maximum.denominator != 0 &&
           !rate_exceeds(value, maximum);
}

void validate_audio_fields(Validation& result, Codec codec,
                           std::uint32_t channels, std::uint32_t sample_rate,
                           Container container, const Limits& limits,
                           const std::string& prefix) {
    if (codec == Codec::unknown) {
        if (channels != 0 || sample_rate != 0) {
            add(result, ErrorCode::invalid_audio_format, prefix,
                "Audio fields must be zero when no audio codec is declared.");
        }
        return;
    }
    if (!is_audio_codec(codec)) {
        add(result, ErrorCode::unsupported_codec, prefix + ".codec",
            "The declared codec is not an audio codec.");
        return;
    }
    if (!container_supports_audio(container, codec)) {
        add(result, ErrorCode::unsupported_container, prefix + ".container",
            "The container and audio codec combination is unsupported.");
    }
    if (channels == 0 || channels > limits.max_audio_channels) {
        add(result, ErrorCode::invalid_audio_channels, prefix + ".channels",
            "Audio channel count is outside the configured range.");
    }
    if (sample_rate == 0 || sample_rate > limits.max_sample_rate) {
        add(result, ErrorCode::invalid_sample_rate, prefix + ".sample_rate",
            "Audio sample rate is outside the configured range.");
    }
}

RecoveryPlan make_plan(RecoveryAction action, std::string note,
                       bool validation = false, bool user_action = false) {
    return RecoveryPlan{action, true, validation, user_action, std::move(note)};
}

RecoveryPlan proxy_or_skip(const RecoveryPolicy& policy) {
    if (policy.allow_proxy) {
        return make_plan(RecoveryAction::use_proxy,
                         "Use a validated proxy source.", true);
    }
    if (policy.allow_skip_layer) {
        return make_plan(RecoveryAction::skip_layer,
                         "Skip the affected layer.");
    }
    return make_plan(RecoveryAction::reject,
                     "Reject the affected media operation.");
}

} // namespace

bool Validation::ok() const noexcept {
    return errors.empty();
}

bool Validation::has(ErrorCode code) const noexcept {
    return std::any_of(errors.begin(), errors.end(),
                       [code](const Error& error) { return error.code == code; });
}

Validation validate_clip(const Clip& clip, const Limits& limits) {
    Validation result;
    if (clip.id.empty()) {
        add(result, ErrorCode::invalid_clip_id, "id", "Clip ID is empty.");
    }
    if (clip.uri.empty()) {
        add(result, ErrorCode::empty_uri, "uri", "Media URI is empty.");
    }
    if (!clip.source_exists) {
        add(result, ErrorCode::missing_media, "source",
            "Media source does not exist.", true);
    }
    if (!clip.readable) {
        add(result, ErrorCode::permission_denied, "source",
            "Media source is not readable.", true);
    }
    if (!clip.header_complete) {
        add(result, ErrorCode::truncated_header, "header",
            "Media header is incomplete.", true);
    } else if (!clip.header_valid) {
        add(result, ErrorCode::corrupt_header, "header",
            "Media header failed structural validation.", true);
    }
    if (!clip.payload_complete) {
        add(result, ErrorCode::truncated_stream, "payload",
            "Media payload is incomplete.", true);
    }
    if (!clip.checksum_valid) {
        add(result, ErrorCode::checksum_mismatch, "checksum",
            "Media checksum does not match.", true);
    }
    if (clip.duration_ms == 0) {
        add(result, ErrorCode::invalid_duration, "duration_ms",
            "Duration must be positive.");
    } else if (clip.duration_ms > limits.max_duration_ms) {
        add(result, ErrorCode::resource_limit, "duration_ms",
            "Duration exceeds the configured limit.", true);
    }
    if (clip.encoded_bytes == 0) {
        add(result, ErrorCode::invalid_stream_size, "encoded_bytes",
            "Encoded stream size must be positive.");
    } else if (clip.encoded_bytes > limits.max_stream_bytes) {
        add(result, ErrorCode::resource_limit, "encoded_bytes",
            "Stream exceeds the configured byte limit.", true);
    }

    if (clip.kind == MediaKind::video) {
        if (clip.width == 0 || clip.height == 0 ||
            clip.width > limits.max_width || clip.height > limits.max_height) {
            add(result, ErrorCode::invalid_dimensions, "dimensions",
                "Video dimensions are outside the configured range.");
        }
        if (!valid_rate(clip.frame_rate, limits.max_frame_rate)) {
            add(result, ErrorCode::invalid_frame_rate, "frame_rate",
                "Frame rate is zero, malformed, or exceeds the configured limit.");
        }
        if (!is_video_codec(clip.video_codec)) {
            add(result, ErrorCode::unsupported_codec, "video_codec",
                "A supported video codec is required.");
        } else if (!container_supports_video(clip.container, clip.video_codec)) {
            add(result, ErrorCode::unsupported_container, "container",
                "The container and video codec combination is unsupported.");
        }
        validate_audio_fields(result, clip.audio_codec, clip.audio_channels,
                              clip.audio_sample_rate, clip.container, limits,
                              "audio");
    } else if (clip.kind == MediaKind::audio_only) {
        if (clip.width != 0 || clip.height != 0 ||
            clip.frame_rate.numerator != 0 ||
            clip.frame_rate.denominator != 0 ||
            clip.video_codec != Codec::unknown) {
            add(result, ErrorCode::invalid_media_format, "video_fields",
                "Audio-only media must not declare video fields.");
        }
        validate_audio_fields(result, clip.audio_codec, clip.audio_channels,
                              clip.audio_sample_rate, clip.container, limits,
                              "audio");
    } else {
        add(result, ErrorCode::invalid_media_format, "kind",
            "Media kind is not recognized.");
    }
    return result;
}

Validation validate_layer(const Layer& layer, const Clip& clip,
                          const Limits& limits) {
    Validation result;
    if (layer.id.empty()) {
        add(result, ErrorCode::invalid_layer_id, "id", "Layer ID is empty.");
    }
    if (layer.clip_id.empty() || layer.clip_id != clip.id) {
        add(result, ErrorCode::profile_mismatch, "clip_id",
            "Layer does not reference the supplied clip.");
    }
    if (layer.opacity_basis_points > 10'000) {
        add(result, ErrorCode::invalid_opacity, "opacity_basis_points",
            "Opacity must be between 0 and 10000.");
    }
    if (!valid_rate(layer.playback_rate, Rational{8, 1})) {
        add(result, ErrorCode::invalid_playback_rate, "playback_rate",
            "Playback rate must be positive and no faster than 8x.");
    }
    if (clip.duration_ms == 0) {
        add(result, ErrorCode::invalid_duration, "clip.duration_ms",
            "Layer range cannot use a clip with zero duration.");
    }
    if (layer.source_in_ms >= layer.source_out_ms) {
        add(result, ErrorCode::invalid_time_range, "source_range",
            "Source in-point must precede the out-point.");
        return result;
    }
    if (layer.source_out_ms > clip.duration_ms) {
        add(result, ErrorCode::invalid_time_range, "source_out_ms",
            "Source out-point exceeds clip duration.");
    }
    if (layer.timeline_start_ms > limits.max_duration_ms) {
        add(result, ErrorCode::invalid_time_range, "timeline_start_ms",
            "Timeline start exceeds the configured duration limit.");
        return result;
    }
    if (!valid_rate(layer.playback_rate, Rational{8, 1})) {
        return result;
    }

    const auto source_length = layer.source_out_ms - layer.source_in_ms;
    const auto denominator =
        static_cast<std::uint64_t>(layer.playback_rate.denominator);
    const auto numerator =
        static_cast<std::uint64_t>(layer.playback_rate.numerator);
    if (source_length >
        std::numeric_limits<std::uint64_t>::max() / denominator) {
        add(result, ErrorCode::resource_limit, "source_range",
            "Scaled layer duration overflows the supported integer range.");
        return result;
    }
    const auto scaled = source_length * denominator;
    const auto timeline_length =
        scaled / numerator + (scaled % numerator == 0 ? 0 : 1);
    if (timeline_length > limits.max_duration_ms - layer.timeline_start_ms) {
        add(result, ErrorCode::invalid_time_range, "timeline_range",
            "Layer end exceeds the configured duration limit.");
    }
    return result;
}

Validation validate_encode_profile(const EncodeProfile& profile,
                                   const Limits& limits) {
    Validation result;
    if (profile.id.empty()) {
        add(result, ErrorCode::invalid_profile_id, "id",
            "Profile ID is empty.");
    }
    if (!is_video_codec(profile.video_codec)) {
        add(result, ErrorCode::unsupported_codec, "video_codec",
            "A supported video codec is required.");
    } else if (!container_supports_video(profile.container,
                                         profile.video_codec)) {
        add(result, ErrorCode::unsupported_container, "container",
            "The container and video codec combination is unsupported.");
    }
    if (profile.width == 0 || profile.height == 0 ||
        profile.width > limits.max_width || profile.height > limits.max_height) {
        add(result, ErrorCode::invalid_dimensions, "dimensions",
            "Profile dimensions are outside the configured range.");
    }
    if (!valid_rate(profile.frame_rate, limits.max_frame_rate)) {
        add(result, ErrorCode::invalid_frame_rate, "frame_rate",
            "Profile frame rate is invalid or exceeds the configured limit.");
    }
    if (profile.video_bitrate_kbps == 0 ||
        profile.video_bitrate_kbps > limits.max_bitrate_kbps) {
        add(result, ErrorCode::invalid_bitrate, "video_bitrate_kbps",
            "Video bitrate is outside the configured range.");
    }
    validate_audio_fields(result, profile.audio_codec, profile.audio_channels,
                          profile.audio_sample_rate, profile.container, limits,
                          "audio");
    if (profile.max_output_bytes == 0) {
        add(result, ErrorCode::invalid_stream_size, "max_output_bytes",
            "Maximum output size must be positive.");
    } else if (profile.max_output_bytes > limits.max_stream_bytes) {
        add(result, ErrorCode::resource_limit, "max_output_bytes",
            "Maximum output size exceeds the configured byte limit.", true);
    }
    return result;
}

Validation validate_decode_profile(const DecodeProfile& profile,
                                   const Limits& limits) {
    Validation result;
    if (profile.id.empty()) {
        add(result, ErrorCode::invalid_profile_id, "id",
            "Profile ID is empty.");
    }
    if (!profile.allow_video && !profile.allow_audio_only) {
        add(result, ErrorCode::invalid_profile, "media_kinds",
            "Profile must accept at least one media kind.");
    }
    if (profile.allow_video) {
        if (!is_video_codec(profile.video_codec)) {
            add(result, ErrorCode::unsupported_codec, "video_codec",
                "A supported video codec is required.");
        } else if (!container_supports_video(profile.container,
                                             profile.video_codec)) {
            add(result, ErrorCode::unsupported_container, "container",
                "The container and video codec combination is unsupported.");
        }
        if (profile.max_width == 0 || profile.max_height == 0 ||
            profile.max_width > limits.max_width ||
            profile.max_height > limits.max_height) {
            add(result, ErrorCode::invalid_dimensions, "max_dimensions",
                "Profile dimension limits are outside the configured range.");
        }
        if (!valid_rate(profile.max_frame_rate, limits.max_frame_rate)) {
            add(result, ErrorCode::invalid_frame_rate, "max_frame_rate",
                "Profile frame-rate limit is invalid or too high.");
        }
    } else if (profile.video_codec != Codec::unknown) {
        add(result, ErrorCode::invalid_profile, "video_codec",
            "Video codec must be unknown when video is disabled.");
    }

    if (profile.audio_codec != Codec::unknown) {
        if (!is_audio_codec(profile.audio_codec)) {
            add(result, ErrorCode::unsupported_codec, "audio_codec",
                "The declared codec is not an audio codec.");
        } else if (!container_supports_audio(profile.container,
                                             profile.audio_codec)) {
            add(result, ErrorCode::unsupported_container, "container",
                "The container and audio codec combination is unsupported.");
        }
        if (profile.max_audio_channels == 0 ||
            profile.max_audio_channels > limits.max_audio_channels) {
            add(result, ErrorCode::invalid_audio_channels,
                "max_audio_channels",
                "Profile channel limit is outside the configured range.");
        }
        if (profile.max_sample_rate == 0 ||
            profile.max_sample_rate > limits.max_sample_rate) {
            add(result, ErrorCode::invalid_sample_rate, "max_sample_rate",
                "Profile sample-rate limit is outside the configured range.");
        }
    } else if (profile.allow_audio_only) {
        add(result, ErrorCode::unsupported_codec, "audio_codec",
            "An audio codec is required for audio-only media.");
    }
    if (profile.max_stream_bytes == 0) {
        add(result, ErrorCode::invalid_stream_size, "max_stream_bytes",
            "Maximum stream size must be positive.");
    } else if (profile.max_stream_bytes > limits.max_stream_bytes) {
        add(result, ErrorCode::resource_limit, "max_stream_bytes",
            "Profile stream limit exceeds the configured byte limit.", true);
    }
    return result;
}

Validation validate_decode_compatibility(const Clip& clip,
                                         const DecodeProfile& profile,
                                         const Limits& limits) {
    Validation result = validate_clip(clip, limits);
    const auto profile_validation = validate_decode_profile(profile, limits);
    result.errors.insert(result.errors.end(), profile_validation.errors.begin(),
                         profile_validation.errors.end());

    if (clip.container != profile.container) {
        add(result, ErrorCode::profile_mismatch, "container",
            "Clip container does not match the decode profile.");
    }
    if (clip.encoded_bytes > profile.max_stream_bytes) {
        add(result, ErrorCode::resource_limit, "encoded_bytes",
            "Clip exceeds the decode profile stream-size limit.", true);
    }
    if (clip.kind == MediaKind::video) {
        if (!profile.allow_video || clip.video_codec != profile.video_codec) {
            add(result, ErrorCode::profile_mismatch, "video_codec",
                "Clip video format is not accepted by the decode profile.");
        }
        if (clip.width > profile.max_width ||
            clip.height > profile.max_height) {
            add(result, ErrorCode::resource_limit, "dimensions",
                "Clip dimensions exceed the decode profile limit.", true);
        }
        if (rate_exceeds(clip.frame_rate, profile.max_frame_rate)) {
            add(result, ErrorCode::resource_limit, "frame_rate",
                "Clip frame rate exceeds the decode profile limit.", true);
        }
    } else if (clip.kind == MediaKind::audio_only) {
        if (!profile.allow_audio_only ||
            clip.audio_codec != profile.audio_codec) {
            add(result, ErrorCode::profile_mismatch, "audio_codec",
                "Audio-only format is not accepted by the decode profile.");
        }
    }
    if (clip.audio_codec != Codec::unknown &&
        clip.audio_codec != profile.audio_codec) {
        add(result, ErrorCode::profile_mismatch, "audio_codec",
            "Clip audio codec does not match the decode profile.");
    }
    if (clip.audio_channels > profile.max_audio_channels) {
        add(result, ErrorCode::resource_limit, "audio_channels",
            "Clip channel count exceeds the decode profile limit.", true);
    }
    if (clip.audio_sample_rate > profile.max_sample_rate) {
        add(result, ErrorCode::resource_limit, "audio_sample_rate",
            "Clip sample rate exceeds the decode profile limit.", true);
    }
    return result;
}

RecoveryPlan plan_recovery(ErrorCode error, const RecoveryPolicy& policy,
                           std::uint8_t attempts_used) {
    switch (error) {
    case ErrorCode::missing_media:
        return make_plan(RecoveryAction::wait_for_media,
                         "Wait for the source to become available.", false, true);
    case ErrorCode::permission_denied:
        return make_plan(RecoveryAction::request_permission,
                         "Ask the user to grant source access.", false, true);
    case ErrorCode::truncated_header:
    case ErrorCode::truncated_stream:
    case ErrorCode::io_error:
        if (attempts_used < policy.max_read_retries) {
            return make_plan(RecoveryAction::retry_read,
                             "Retry the read within the configured limit.");
        }
        return proxy_or_skip(policy);
    case ErrorCode::corrupt_header:
    case ErrorCode::checksum_mismatch:
        return proxy_or_skip(policy);
    case ErrorCode::invalid_time_range:
        if (policy.allow_range_clamp) {
            return make_plan(RecoveryAction::clamp_range,
                             "Clamp the range, then validate and record the edit.",
                             true);
        }
        if (policy.allow_skip_layer) {
            return make_plan(RecoveryAction::skip_layer,
                             "Skip the layer with the invalid range.");
        }
        return make_plan(RecoveryAction::reject,
                         "Reject the invalid range.");
    case ErrorCode::resource_limit:
        if (policy.allow_fallback_profile) {
            return make_plan(RecoveryAction::use_fallback_profile,
                             "Select a lower-cost profile and validate it.", true);
        }
        return proxy_or_skip(policy);
    case ErrorCode::unsupported_codec:
    case ErrorCode::unsupported_container:
    case ErrorCode::decoder_unavailable:
    case ErrorCode::profile_mismatch:
        if (policy.allow_fallback_profile) {
            return make_plan(RecoveryAction::use_fallback_profile,
                             "Select a compatible profile and validate it.", true);
        }
        return proxy_or_skip(policy);
    case ErrorCode::cancelled:
        return make_plan(RecoveryAction::none, "Operation was cancelled.");
    default:
        return make_plan(RecoveryAction::reject,
                         "Reject malformed or unclassified input.");
    }
}

} // namespace lumen::vidrobust

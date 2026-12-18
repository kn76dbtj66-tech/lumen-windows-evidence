#include "lumen/vidrobust/vidrobust.hpp"

#include <iostream>

using namespace lumen::vidrobust;

namespace {

int checks{};
int passed{};

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (expression) {                                                     \
            ++passed;                                                         \
        } else {                                                              \
            std::cerr << "CHECK FAIL " << __LINE__ << ": " #expression "\n"; \
        }                                                                     \
    } while (false)

Clip video_clip() {
    Clip clip;
    clip.id = "clip-1";
    clip.uri = "media/example.mp4";
    clip.container = Container::mp4;
    clip.video_codec = Codec::h264;
    clip.audio_codec = Codec::aac;
    clip.width = 1920;
    clip.height = 1080;
    clip.frame_rate = Rational{30, 1};
    clip.duration_ms = 60'000;
    clip.encoded_bytes = 1'000'000;
    clip.audio_channels = 2;
    clip.audio_sample_rate = 48'000;
    return clip;
}

EncodeProfile encode_profile() {
    EncodeProfile profile;
    profile.id = "encode-1";
    profile.container = Container::mp4;
    profile.video_codec = Codec::h264;
    profile.audio_codec = Codec::aac;
    profile.width = 1920;
    profile.height = 1080;
    profile.frame_rate = Rational{30, 1};
    profile.video_bitrate_kbps = 8'000;
    profile.audio_channels = 2;
    profile.audio_sample_rate = 48'000;
    return profile;
}

DecodeProfile decode_profile() {
    DecodeProfile profile;
    profile.id = "decode-1";
    profile.container = Container::mp4;
    profile.video_codec = Codec::h264;
    profile.audio_codec = Codec::aac;
    return profile;
}

} // namespace

int main() {
    const auto clip = video_clip();
    CHECK(validate_clip(clip).ok());

    auto bad_clip = clip;
    bad_clip.id.clear();
    CHECK(validate_clip(bad_clip).has(ErrorCode::invalid_clip_id));

    bad_clip = clip;
    bad_clip.header_valid = false;
    CHECK(validate_clip(bad_clip).has(ErrorCode::corrupt_header));

    bad_clip = clip;
    bad_clip.payload_complete = false;
    CHECK(validate_clip(bad_clip).has(ErrorCode::truncated_stream));

    bad_clip = clip;
    bad_clip.checksum_valid = false;
    CHECK(validate_clip(bad_clip).has(ErrorCode::checksum_mismatch));

    bad_clip = clip;
    bad_clip.frame_rate = Rational{0, 1};
    CHECK(validate_clip(bad_clip).has(ErrorCode::invalid_frame_rate));

    bad_clip = clip;
    bad_clip.audio_channels = 0;
    CHECK(validate_clip(bad_clip).has(ErrorCode::invalid_audio_channels));

    Layer layer;
    layer.id = "layer-1";
    layer.clip_id = clip.id;
    layer.source_in_ms = 1'000;
    layer.source_out_ms = 10'000;
    CHECK(validate_layer(layer, clip).ok());

    auto bad_layer = layer;
    bad_layer.source_out_ms = clip.duration_ms + 1;
    CHECK(validate_layer(bad_layer, clip).has(ErrorCode::invalid_time_range));

    bad_layer = layer;
    bad_layer.opacity_basis_points = 10'001;
    CHECK(validate_layer(bad_layer, clip).has(ErrorCode::invalid_opacity));

    bad_layer = layer;
    bad_layer.playback_rate = Rational{0, 1};
    CHECK(validate_layer(bad_layer, clip).has(ErrorCode::invalid_playback_rate));

    bad_layer = layer;
    bad_layer.clip_id = "other-clip";
    CHECK(validate_layer(bad_layer, clip).has(ErrorCode::profile_mismatch));

    const auto encode = encode_profile();
    CHECK(validate_encode_profile(encode).ok());

    auto bad_encode = encode;
    bad_encode.width = 0;
    CHECK(validate_encode_profile(bad_encode).has(ErrorCode::invalid_dimensions));

    const auto decode = decode_profile();
    CHECK(validate_decode_profile(decode).ok());
    CHECK(validate_decode_compatibility(clip, decode).ok());

    auto mismatched_decode = decode;
    mismatched_decode.video_codec = Codec::vp9;
    CHECK(validate_decode_compatibility(clip, mismatched_decode)
              .has(ErrorCode::profile_mismatch));

    Clip audio;
    audio.id = "audio-1";
    audio.uri = "media/example.wav";
    audio.kind = MediaKind::audio_only;
    audio.container = Container::wav;
    audio.audio_codec = Codec::pcm;
    audio.duration_ms = 5'000;
    audio.encoded_bytes = 200'000;
    audio.audio_channels = 2;
    audio.audio_sample_rate = 48'000;
    audio.frame_rate = Rational{0, 0};
    CHECK(validate_clip(audio).ok());

    DecodeProfile audio_decode;
    audio_decode.id = "audio-decode";
    audio_decode.container = Container::wav;
    audio_decode.allow_video = false;
    audio_decode.allow_audio_only = true;
    audio_decode.video_codec = Codec::unknown;
    audio_decode.audio_codec = Codec::pcm;
    CHECK(validate_decode_compatibility(audio, audio_decode).ok());

    RecoveryPolicy policy;
    CHECK(plan_recovery(ErrorCode::truncated_stream, policy).action ==
          RecoveryAction::retry_read);

    policy.max_read_retries = 0;
    CHECK(plan_recovery(ErrorCode::truncated_stream, policy).action ==
          RecoveryAction::use_proxy);

    CHECK(plan_recovery(ErrorCode::permission_denied, policy).needs_user_action);

    policy.allow_range_clamp = true;
    CHECK(plan_recovery(ErrorCode::invalid_time_range, policy).action ==
          RecoveryAction::clamp_range);

    policy.allow_fallback_profile = false;
    policy.allow_proxy = false;
    CHECK(plan_recovery(ErrorCode::unsupported_codec, policy).action ==
          RecoveryAction::reject);

    CHECK(plan_recovery(ErrorCode::cancelled, policy).action ==
          RecoveryAction::none);

    if (passed != checks) {
        std::cerr << "CHECK FAIL " << passed << "/" << checks << '\n';
        return 1;
    }
    std::cout << "CHECK PASS " << passed << "/" << checks << '\n';
    return 0;
}

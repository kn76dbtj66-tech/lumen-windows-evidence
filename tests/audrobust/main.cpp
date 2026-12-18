#include "lumen/audrobust/audrobust.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace {

int checks = 0;
int passes = 0;

void check(bool condition, const char* label) {
    ++checks;
    if (condition) {
        ++passes;
    } else {
        std::cerr << "CHECK FAIL " << label << '\n';
    }
}

lumen::audrobust::Profile mono_profile(std::uint32_t samples) {
    lumen::audrobust::Profile profile;
    profile.channels = 1;
    profile.frame_samples = samples;
    profile.max_frame_samples = samples;
    return profile;
}

lumen::audrobust::CaptureFrame make_frame(
    std::vector<float> samples, std::uint16_t channels = 1,
    std::uint64_t sequence = 1, std::int64_t timestamp_ns = 100) {
    lumen::audrobust::CaptureFrame frame;
    frame.sequence = sequence;
    frame.timestamp_ns = timestamp_ns;
    frame.channels = channels;
    frame.declared_samples = static_cast<std::uint64_t>(samples.size());
    frame.samples = std::move(samples);
    return frame;
}

} // namespace

int main() {
    using namespace lumen::audrobust;

    Profile profile = mono_profile(4);
    check(validate_profile(profile).ok(), "default profile validates");

    Profile bad = profile;
    bad.sample_rate_hz = 1000;
    check(validate_profile(bad).errors.front() ==
              ErrorCode::invalid_sample_rate,
          "sample rate is validated");

    bad = profile;
    bad.channels = 0;
    check(validate_profile(bad).errors.front() ==
              ErrorCode::invalid_channel_count,
          "channel count is validated");

    bad = profile;
    bad.max_frame_samples = 2;
    check(validate_profile(bad).errors.front() ==
              ErrorCode::invalid_max_frame_size,
          "maximum frame size is validated");

    bad = profile;
    bad.max_abs_sample_milli = 0;
    check(validate_profile(bad).errors.front() ==
              ErrorCode::invalid_sample_limit,
          "sample limit is validated");

    bad = profile;
    bad.recovery = static_cast<RecoveryPolicy>(99);
    check(validate_profile(bad).errors.front() ==
              ErrorCode::invalid_recovery_policy,
          "recovery policy is validated");

    const EncodeResult encoded = encode_profile(profile);
    check(encoded.ok(), "profile encodes");

    const DecodeResult decoded = decode_profile(encoded.data);
    check(decoded.ok(), "encoded profile decodes");
    check(decoded.profile.sample_rate_hz == profile.sample_rate_hz &&
              decoded.profile.channels == profile.channels &&
              decoded.profile.frame_samples == profile.frame_samples &&
              decoded.profile.max_frame_samples == profile.max_frame_samples &&
              decoded.profile.max_abs_sample_milli ==
                  profile.max_abs_sample_milli &&
              decoded.profile.recovery == profile.recovery &&
              decoded.profile.allow_partial_frames ==
                  profile.allow_partial_frames,
          "profile round trips");

    std::string damaged = encoded.data;
    damaged[damaged.size() - 3] =
        damaged[damaged.size() - 3] == '0' ? '1' : '0';
    check(decode_profile(damaged).error == ErrorCode::checksum_mismatch,
          "checksum detects corruption");

    std::string future = encoded.data;
    future.replace(0, std::string("AUDROBUST_PROFILE 1").size(),
                   "AUDROBUST_PROFILE 2");
    check(decode_profile(future).error == ErrorCode::unsupported_version,
          "unsupported schema is reported");

    Analyzer analyzer;
    CaptureFrame frame = make_frame({-0.5F, 0.5F, 1.0F, -1.0F});
    const AnalysisResult normal = analyzer.analyze(profile, frame);
    check(normal.ok(), "normal frame analyzes");
    check(normal.metrics.analyzed_samples == 4 &&
              normal.metrics.dropped_samples == 0 &&
              normal.metrics.clamped_samples == 0,
          "normal sample counts are reported");
    check(std::abs(normal.metrics.mean) < 1e-12 &&
              std::abs(normal.metrics.rms - std::sqrt(0.625)) < 1e-12 &&
              std::abs(normal.metrics.peak - 1.0) < 1e-12,
          "mean rms and peak are deterministic");

    Profile reject_profile = mono_profile(2);
    Analyzer reject_analyzer;
    const AnalysisResult out_of_range =
        reject_analyzer.analyze(
            reject_profile, make_frame({0.0F, 1.5F}));
    check(out_of_range.error == ErrorCode::sample_out_of_range,
          "reject policy reports out of range sample");

    Profile drop_profile = mono_profile(4);
    drop_profile.recovery = RecoveryPolicy::drop_invalid_samples;
    Analyzer drop_analyzer;
    const AnalysisResult dropped = drop_analyzer.analyze(
        drop_profile,
        make_frame({0.5F, 2.0F, std::numeric_limits<float>::quiet_NaN(),
                    -0.5F}));
    check(dropped.ok() && dropped.recovered, "drop policy recovers");
    check(dropped.metrics.analyzed_samples == 2 &&
              dropped.metrics.dropped_samples == 2 &&
              std::abs(dropped.metrics.rms - 0.5) < 1e-12,
          "dropped samples are excluded from metrics");

    Profile clamp_profile = mono_profile(2);
    clamp_profile.recovery = RecoveryPolicy::clamp_out_of_range;
    Analyzer clamp_analyzer;
    const AnalysisResult clamped = clamp_analyzer.analyze(
        clamp_profile, make_frame({2.0F, -2.0F}));
    check(clamped.ok() && clamped.metrics.clamped_samples == 2 &&
              clamped.metrics.peak == 1.0,
          "clamp policy bounds finite samples");

    Analyzer clamp_nan_analyzer;
    const AnalysisResult clamp_nan = clamp_nan_analyzer.analyze(
        clamp_profile,
        make_frame({0.0F, std::numeric_limits<float>::infinity()}));
    check(clamp_nan.error == ErrorCode::non_finite_sample,
          "clamp policy rejects non-finite samples");

    Profile partial_profile = mono_profile(4);
    partial_profile.allow_partial_frames = true;
    Analyzer partial_analyzer;
    const AnalysisResult partial = partial_analyzer.analyze(
        partial_profile, make_frame({0.25F, -0.25F}));
    check(partial.ok() && partial.metrics.partial && partial.recovered,
          "allowed partial frame is reported");

    Profile strict_profile = mono_profile(4);
    Analyzer strict_analyzer;
    check(strict_analyzer.analyze(
              strict_profile, make_frame({0.25F, -0.25F})).error ==
              ErrorCode::partial_frame_disallowed,
          "disallowed partial frame is rejected");

    CaptureFrame truncated_frame = make_frame({0.25F, -0.25F});
    truncated_frame.declared_samples = 4;
    Analyzer truncated_analyzer;
    const AnalysisResult truncated =
        truncated_analyzer.analyze(partial_profile, truncated_frame);
    check(truncated.ok() && truncated.recovered &&
              truncated.metrics.partial,
          "truncated partial input can recover");

    Analyzer strict_truncated_analyzer;
    check(strict_truncated_analyzer.analyze(
              strict_profile, truncated_frame).error ==
              ErrorCode::truncated_input,
          "truncated input is classified");

    CaptureFrame extra_frame = make_frame({0.0F, 0.0F});
    extra_frame.declared_samples = 1;
    Analyzer extra_analyzer;
    check(extra_analyzer.analyze(mono_profile(2), extra_frame).error ==
              ErrorCode::extra_input,
          "extra input is classified");

    CaptureFrame wrong_channels = make_frame({0.0F, 0.0F}, 2);
    Analyzer channels_analyzer;
    check(channels_analyzer.analyze(mono_profile(2), wrong_channels).error ==
              ErrorCode::channel_mismatch,
          "channel mismatch is classified");

    CaptureFrame misaligned = make_frame({0.0F, 0.0F, 0.0F}, 2);
    Analyzer alignment_analyzer;
    check(alignment_analyzer.analyze(mono_profile(3), misaligned).error ==
              ErrorCode::channel_mismatch,
          "profile channel mismatch takes precedence");

    Profile stereo_profile;
    stereo_profile.frame_samples = 2;
    stereo_profile.max_frame_samples = 2;
    Analyzer stereo_analyzer;
    const AnalysisResult aligned = stereo_analyzer.analyze(
        stereo_profile, make_frame({0.0F, 0.0F, 0.0F, 0.0F}, 2));
    check(aligned.ok(), "interleaved stereo frame analyzes");

    CaptureFrame bad_alignment = make_frame({0.0F, 0.0F, 0.0F}, 2);
    Analyzer bad_alignment_analyzer;
    check(bad_alignment_analyzer.analyze(stereo_profile, bad_alignment).error ==
              ErrorCode::invalid_channel_alignment,
          "incomplete channel group is rejected");

    Analyzer empty_analyzer;
    check(empty_analyzer.analyze(
              mono_profile(2), make_frame({})).error ==
              ErrorCode::empty_input,
          "empty input is classified");

    Analyzer oversized_analyzer;
    check(oversized_analyzer.analyze(
              mono_profile(2), make_frame({0.0F, 0.0F, 0.0F})).error ==
              ErrorCode::frame_too_large,
          "oversized frame is rejected");

    Analyzer negative_time_analyzer;
    check(negative_time_analyzer.analyze(
              mono_profile(1), make_frame({0.0F}, 1, 1, -1)).error ==
              ErrorCode::invalid_timestamp,
          "negative timestamp is rejected");

    Analyzer timeline;
    const Profile one_sample = mono_profile(1);
    check(timeline.analyze(
              one_sample, make_frame({0.0F}, 1, 10, 100)).ok(),
          "first timeline frame succeeds");
    check(timeline.analyze(
              one_sample, make_frame({0.0F}, 1, 10, 200)).error ==
              ErrorCode::sequence_regression,
          "sequence regression is classified");
    check(timeline.analyze(
              one_sample, make_frame({0.0F}, 1, 11, 90)).error ==
              ErrorCode::timestamp_regression,
          "timestamp regression is classified");
    check(timeline.analyze(
              one_sample, make_frame({0.0F}, 1, 11, 200)).ok(),
          "failed frames do not advance timeline state");

    timeline.reset();
    check(timeline.analyze(
              one_sample, make_frame({0.0F}, 1, 1, 1)).ok(),
          "reset clears timeline state");

    if (passes == checks) {
        std::cout << "CHECK PASS " << passes << "/" << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << passes << "/" << checks << '\n';
    return 1;
}

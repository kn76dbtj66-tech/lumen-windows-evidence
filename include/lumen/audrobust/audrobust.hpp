#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::audrobust {

enum class RecoveryPolicy : std::uint8_t {
    reject_frame,
    drop_invalid_samples,
    clamp_out_of_range
};

enum class ErrorCode : std::uint8_t {
    none,
    invalid_sample_rate,
    invalid_channel_count,
    invalid_frame_size,
    invalid_max_frame_size,
    invalid_sample_limit,
    invalid_recovery_policy,
    empty_input,
    truncated_input,
    extra_input,
    channel_mismatch,
    invalid_channel_alignment,
    frame_too_large,
    partial_frame_disallowed,
    non_finite_sample,
    sample_out_of_range,
    no_valid_samples,
    invalid_timestamp,
    sequence_regression,
    timestamp_regression,
    malformed_encoding,
    unsupported_version,
    checksum_mismatch,
    partial_frame,
    sample_clamped
};

struct Profile {
    std::uint32_t sample_rate_hz{48000};
    std::uint16_t channels{2};
    std::uint32_t frame_samples{1024};
    std::uint32_t max_frame_samples{65536};
    std::uint32_t max_abs_sample_milli{1000};
    RecoveryPolicy recovery{RecoveryPolicy::reject_frame};
    bool allow_partial_frames{false};
};

struct ValidationResult {
    std::vector<ErrorCode> errors;

    bool ok() const noexcept;
};

ValidationResult validate_profile(const Profile& profile);
const char* to_string(ErrorCode code) noexcept;

struct CaptureFrame {
    std::uint64_t sequence{0};
    std::int64_t timestamp_ns{0};
    std::uint16_t channels{0};
    std::uint64_t declared_samples{0};
    std::vector<float> samples;
};

struct Diagnostic {
    ErrorCode code{ErrorCode::none};
    std::size_t sample_index{0};
};

struct Metrics {
    std::uint64_t sequence{0};
    std::int64_t timestamp_ns{0};
    std::uint16_t channels{0};
    std::size_t samples_seen{0};
    std::size_t analyzed_samples{0};
    std::size_t dropped_samples{0};
    std::size_t clamped_samples{0};
    double mean{0.0};
    double rms{0.0};
    double peak{0.0};
    bool partial{false};
};

struct AnalysisResult {
    ErrorCode error{ErrorCode::none};
    Metrics metrics{};
    std::vector<Diagnostic> diagnostics;
    bool diagnostics_truncated{false};
    bool recovered{false};

    bool ok() const noexcept;
};

class Analyzer {
public:
    AnalysisResult analyze(const Profile& profile, const CaptureFrame& frame);
    void reset() noexcept;

private:
    bool has_previous_{false};
    std::uint64_t previous_sequence_{0};
    std::int64_t previous_timestamp_ns_{0};
};

struct EncodeResult {
    ErrorCode error{ErrorCode::none};
    std::string data;

    bool ok() const noexcept;
};

struct DecodeResult {
    ErrorCode error{ErrorCode::none};
    Profile profile{};

    bool ok() const noexcept;
};

EncodeResult encode_profile(const Profile& profile);
DecodeResult decode_profile(std::string_view encoded);

} // namespace lumen::audrobust

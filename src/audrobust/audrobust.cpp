#include "lumen/audrobust/audrobust.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <system_error>

namespace lumen::audrobust {
namespace {

constexpr std::size_t kMaxDiagnostics = 16;
constexpr std::size_t kMaxEncodedSize = 512;
constexpr std::uint32_t kMaxFrameSamples = 65536;
constexpr std::uint16_t kMaxChannels = 8;

void add_diagnostic(AnalysisResult& result, ErrorCode code,
                    std::size_t sample_index = 0) {
    result.recovered = true;
    if (result.diagnostics.size() < kMaxDiagnostics) {
        result.diagnostics.push_back(Diagnostic{code, sample_index});
    } else {
        result.diagnostics_truncated = true;
    }
}

ErrorCode first_error(const ValidationResult& validation) {
    if (validation.errors.empty()) {
        return ErrorCode::none;
    }
    return validation.errors.front();
}

const char* policy_name(RecoveryPolicy policy) noexcept {
    switch (policy) {
    case RecoveryPolicy::reject_frame:
        return "reject";
    case RecoveryPolicy::drop_invalid_samples:
        return "drop";
    case RecoveryPolicy::clamp_out_of_range:
        return "clamp";
    }
    return nullptr;
}

std::uint32_t fnv1a(std::string_view bytes) noexcept {
    std::uint32_t hash = 2166136261U;
    for (const char byte : bytes) {
        hash ^= static_cast<unsigned char>(byte);
        hash *= 16777619U;
    }
    return hash;
}

std::string checksum_text(std::uint32_t checksum) {
    constexpr char digits[] = "0123456789abcdef";
    std::string output(8, '0');
    for (std::size_t i = 0; i < output.size(); ++i) {
        const auto shift = static_cast<unsigned>((output.size() - 1 - i) * 4);
        output[i] = digits[(checksum >> shift) & 0x0fU];
    }
    return output;
}

bool parse_checksum(std::string_view text, std::uint32_t& output) noexcept {
    if (text.size() != 8) {
        return false;
    }

    std::uint32_t value = 0;
    for (const char ch : text) {
        std::uint32_t digit = 0;
        if (ch >= '0' && ch <= '9') {
            digit = static_cast<std::uint32_t>(ch - '0');
        } else if (ch >= 'a' && ch <= 'f') {
            digit = static_cast<std::uint32_t>(ch - 'a' + 10);
        } else {
            return false;
        }
        value = (value << 4U) | digit;
    }
    output = value;
    return true;
}

bool parse_u32(std::string_view text, std::uint32_t& output) {
    if (text.empty()) {
        return false;
    }

    std::uint32_t value = 0;
    const char* const begin = text.data();
    const char* const end = begin + text.size();
    const auto parsed = std::from_chars(begin, end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end ||
        std::to_string(value) != text) {
        return false;
    }

    output = value;
    return true;
}

bool take_field(std::string_view line, std::string_view prefix,
                std::string_view& value) noexcept {
    if (line.size() < prefix.size() ||
        line.substr(0, prefix.size()) != prefix) {
        return false;
    }
    value = line.substr(prefix.size());
    return !value.empty();
}

} // namespace

bool ValidationResult::ok() const noexcept {
    return errors.empty();
}

ValidationResult validate_profile(const Profile& profile) {
    ValidationResult result;

    if (profile.sample_rate_hz < 8000U ||
        profile.sample_rate_hz > 384000U) {
        result.errors.push_back(ErrorCode::invalid_sample_rate);
    }
    if (profile.channels == 0 || profile.channels > kMaxChannels) {
        result.errors.push_back(ErrorCode::invalid_channel_count);
    }
    if (profile.frame_samples == 0 ||
        profile.frame_samples > kMaxFrameSamples) {
        result.errors.push_back(ErrorCode::invalid_frame_size);
    }
    if (profile.max_frame_samples == 0 ||
        profile.max_frame_samples > kMaxFrameSamples ||
        profile.max_frame_samples < profile.frame_samples) {
        result.errors.push_back(ErrorCode::invalid_max_frame_size);
    }
    if (profile.max_abs_sample_milli == 0 ||
        profile.max_abs_sample_milli > 16000U) {
        result.errors.push_back(ErrorCode::invalid_sample_limit);
    }
    if (policy_name(profile.recovery) == nullptr) {
        result.errors.push_back(ErrorCode::invalid_recovery_policy);
    }

    return result;
}

const char* to_string(ErrorCode code) noexcept {
    switch (code) {
    case ErrorCode::none: return "none";
    case ErrorCode::invalid_sample_rate: return "invalid_sample_rate";
    case ErrorCode::invalid_channel_count: return "invalid_channel_count";
    case ErrorCode::invalid_frame_size: return "invalid_frame_size";
    case ErrorCode::invalid_max_frame_size: return "invalid_max_frame_size";
    case ErrorCode::invalid_sample_limit: return "invalid_sample_limit";
    case ErrorCode::invalid_recovery_policy: return "invalid_recovery_policy";
    case ErrorCode::empty_input: return "empty_input";
    case ErrorCode::truncated_input: return "truncated_input";
    case ErrorCode::extra_input: return "extra_input";
    case ErrorCode::channel_mismatch: return "channel_mismatch";
    case ErrorCode::invalid_channel_alignment: return "invalid_channel_alignment";
    case ErrorCode::frame_too_large: return "frame_too_large";
    case ErrorCode::partial_frame_disallowed: return "partial_frame_disallowed";
    case ErrorCode::non_finite_sample: return "non_finite_sample";
    case ErrorCode::sample_out_of_range: return "sample_out_of_range";
    case ErrorCode::no_valid_samples: return "no_valid_samples";
    case ErrorCode::invalid_timestamp: return "invalid_timestamp";
    case ErrorCode::sequence_regression: return "sequence_regression";
    case ErrorCode::timestamp_regression: return "timestamp_regression";
    case ErrorCode::malformed_encoding: return "malformed_encoding";
    case ErrorCode::unsupported_version: return "unsupported_version";
    case ErrorCode::checksum_mismatch: return "checksum_mismatch";
    case ErrorCode::partial_frame: return "partial_frame";
    case ErrorCode::sample_clamped: return "sample_clamped";
    }
    return "unknown";
}

bool AnalysisResult::ok() const noexcept {
    return error == ErrorCode::none;
}

AnalysisResult Analyzer::analyze(const Profile& profile,
                                 const CaptureFrame& frame) {
    AnalysisResult result;

    const ValidationResult validation = validate_profile(profile);
    if (!validation.ok()) {
        result.error = first_error(validation);
        return result;
    }

    if (frame.timestamp_ns < 0) {
        result.error = ErrorCode::invalid_timestamp;
        return result;
    }
    if (has_previous_ && frame.sequence <= previous_sequence_) {
        result.error = ErrorCode::sequence_regression;
        return result;
    }
    if (has_previous_ && frame.timestamp_ns <= previous_timestamp_ns_) {
        result.error = ErrorCode::timestamp_regression;
        return result;
    }
    if (frame.channels != profile.channels) {
        result.error = ErrorCode::channel_mismatch;
        return result;
    }

    const std::size_t expected_samples =
        static_cast<std::size_t>(profile.frame_samples) * profile.channels;
    const std::size_t max_samples =
        static_cast<std::size_t>(profile.max_frame_samples) * profile.channels;
    const std::size_t actual_samples = frame.samples.size();
    const std::uint64_t actual_count =
        static_cast<std::uint64_t>(actual_samples);

    if (actual_samples > max_samples || frame.declared_samples > max_samples) {
        result.error = ErrorCode::frame_too_large;
        return result;
    }
    if (actual_samples == 0 && frame.declared_samples == 0) {
        result.error = ErrorCode::empty_input;
        return result;
    }
    if (frame.declared_samples < actual_count) {
        result.error = ErrorCode::extra_input;
        return result;
    }
    if (actual_samples > expected_samples) {
        result.error = ErrorCode::extra_input;
        return result;
    }
    if (actual_samples % profile.channels != 0) {
        result.error = ErrorCode::invalid_channel_alignment;
        return result;
    }
    if (actual_samples == 0) {
        result.error = ErrorCode::truncated_input;
        return result;
    }

    if (frame.declared_samples > actual_count) {
        if (!profile.allow_partial_frames ||
            actual_samples >= expected_samples) {
            result.error = ErrorCode::truncated_input;
            return result;
        }
        add_diagnostic(result, ErrorCode::truncated_input);
    }

    const bool partial = actual_samples < expected_samples;
    if (partial && !profile.allow_partial_frames) {
        result.error = ErrorCode::partial_frame_disallowed;
        return result;
    }
    if (partial) {
        add_diagnostic(result, ErrorCode::partial_frame);
    }

    if (has_previous_ && frame.sequence <= previous_sequence_) {
        result.error = ErrorCode::sequence_regression;
        return result;
    }

    const float limit =
        static_cast<float>(profile.max_abs_sample_milli) / 1000.0F;
    double sum = 0.0;
    double sum_squares = 0.0;
    double peak = 0.0;

    result.metrics.sequence = frame.sequence;
    result.metrics.timestamp_ns = frame.timestamp_ns;
    result.metrics.channels = frame.channels;
    result.metrics.samples_seen = actual_samples;
    result.metrics.partial = partial;

    for (std::size_t i = 0; i < actual_samples; ++i) {
        float sample = frame.samples[i];
        if (!std::isfinite(sample)) {
            if (profile.recovery == RecoveryPolicy::drop_invalid_samples) {
                ++result.metrics.dropped_samples;
                add_diagnostic(result, ErrorCode::non_finite_sample, i);
                continue;
            }
            result.error = ErrorCode::non_finite_sample;
            return result;
        }

        const float magnitude = std::abs(sample);
        if (magnitude > limit) {
            if (profile.recovery == RecoveryPolicy::reject_frame) {
                result.error = ErrorCode::sample_out_of_range;
                return result;
            }
            if (profile.recovery == RecoveryPolicy::drop_invalid_samples) {
                ++result.metrics.dropped_samples;
                add_diagnostic(result, ErrorCode::sample_out_of_range, i);
                continue;
            }

            sample = sample < 0.0F ? -limit : limit;
            ++result.metrics.clamped_samples;
            add_diagnostic(result, ErrorCode::sample_clamped, i);
        }

        const double value = static_cast<double>(sample);
        sum += value;
        sum_squares += value * value;
        const double absolute = std::abs(value);
        if (absolute > peak) {
            peak = absolute;
        }
        ++result.metrics.analyzed_samples;
    }

    if (result.metrics.analyzed_samples == 0) {
        result.error = ErrorCode::no_valid_samples;
        return result;
    }

    const double count =
        static_cast<double>(result.metrics.analyzed_samples);
    result.metrics.mean = sum / count;
    result.metrics.rms = std::sqrt(sum_squares / count);
    result.metrics.peak = peak;

    has_previous_ = true;
    previous_sequence_ = frame.sequence;
    previous_timestamp_ns_ = frame.timestamp_ns;
    return result;
}

void Analyzer::reset() noexcept {
    has_previous_ = false;
    previous_sequence_ = 0;
    previous_timestamp_ns_ = 0;
}

bool EncodeResult::ok() const noexcept {
    return error == ErrorCode::none;
}

bool DecodeResult::ok() const noexcept {
    return error == ErrorCode::none;
}

EncodeResult encode_profile(const Profile& profile) {
    EncodeResult result;
    const ValidationResult validation = validate_profile(profile);
    if (!validation.ok()) {
        result.error = first_error(validation);
        return result;
    }

    const char* const recovery = policy_name(profile.recovery);
    if (recovery == nullptr) {
        result.error = ErrorCode::invalid_recovery_policy;
        return result;
    }

    result.data = "AUDROBUST_PROFILE 1\n";
    result.data += "sample_rate_hz=" + std::to_string(profile.sample_rate_hz) + "\n";
    result.data += "channels=" + std::to_string(profile.channels) + "\n";
    result.data += "frame_samples=" + std::to_string(profile.frame_samples) + "\n";
    result.data += "max_frame_samples=" + std::to_string(profile.max_frame_samples) + "\n";
    result.data += "max_abs_sample_milli=" +
                   std::to_string(profile.max_abs_sample_milli) + "\n";
    result.data += "recovery=";
    result.data += recovery;
    result.data += "\nallow_partial=";
    result.data += profile.allow_partial_frames ? "1\n" : "0\n";

    const std::string checksum = checksum_text(fnv1a(result.data));
    result.data += "checksum=";
    result.data += checksum;
    result.data += '\n';
    return result;
}

DecodeResult decode_profile(std::string_view encoded) {
    DecodeResult result;
    if (encoded.empty() || encoded.size() > kMaxEncodedSize ||
        encoded.back() != '\n') {
        result.error = ErrorCode::malformed_encoding;
        return result;
    }

    std::array<std::string_view, 9> lines{};
    std::size_t line_count = 0;
    std::size_t position = 0;
    std::size_t checksum_offset = 0;

    while (position < encoded.size()) {
        if (line_count >= lines.size()) {
            result.error = ErrorCode::malformed_encoding;
            return result;
        }
        if (line_count == 8) {
            checksum_offset = position;
        }
        const std::size_t newline = encoded.find('\n', position);
        if (newline == std::string_view::npos) {
            result.error = ErrorCode::malformed_encoding;
            return result;
        }
        lines[line_count] = encoded.substr(position, newline - position);
        ++line_count;
        position = newline + 1;
    }

    if (line_count != lines.size()) {
        result.error = ErrorCode::malformed_encoding;
        return result;
    }

    constexpr std::string_view header = "AUDROBUST_PROFILE 1";
    constexpr std::string_view header_prefix = "AUDROBUST_PROFILE ";
    if (lines[0] != header) {
        if (lines[0].size() > header_prefix.size() &&
            lines[0].substr(0, header_prefix.size()) == header_prefix) {
            result.error = ErrorCode::unsupported_version;
        } else {
            result.error = ErrorCode::malformed_encoding;
        }
        return result;
    }

    std::string_view checksum_value;
    if (!take_field(lines[8], "checksum=", checksum_value)) {
        result.error = ErrorCode::malformed_encoding;
        return result;
    }
    std::uint32_t expected_checksum = 0;
    if (!parse_checksum(checksum_value, expected_checksum)) {
        result.error = ErrorCode::malformed_encoding;
        return result;
    }
    if (fnv1a(encoded.substr(0, checksum_offset)) != expected_checksum) {
        result.error = ErrorCode::checksum_mismatch;
        return result;
    }

    std::string_view value;
    if (!take_field(lines[1], "sample_rate_hz=", value) ||
        !parse_u32(value, result.profile.sample_rate_hz)) {
        result.error = ErrorCode::malformed_encoding;
        return result;
    }
    if (!take_field(lines[2], "channels=", value)) {
        result.error = ErrorCode::malformed_encoding;
        return result;
    }
    std::uint32_t parsed = 0;
    if (!parse_u32(value, parsed) || parsed > UINT16_MAX) {
        result.error = ErrorCode::malformed_encoding;
        return result;
    }
    result.profile.channels = static_cast<std::uint16_t>(parsed);

    if (!take_field(lines[3], "frame_samples=", value) ||
        !parse_u32(value, result.profile.frame_samples)) {
        result.error = ErrorCode::malformed_encoding;
        return result;
    }
    if (!take_field(lines[4], "max_frame_samples=", value) ||
        !parse_u32(value, result.profile.max_frame_samples)) {
        result.error = ErrorCode::malformed_encoding;
        return result;
    }
    if (!take_field(lines[5], "max_abs_sample_milli=", value) ||
        !parse_u32(value, result.profile.max_abs_sample_milli)) {
        result.error = ErrorCode::malformed_encoding;
        return result;
    }
    if (!take_field(lines[6], "recovery=", value)) {
        result.error = ErrorCode::malformed_encoding;
        return result;
    }
    if (value == "reject") {
        result.profile.recovery = RecoveryPolicy::reject_frame;
    } else if (value == "drop") {
        result.profile.recovery = RecoveryPolicy::drop_invalid_samples;
    } else if (value == "clamp") {
        result.profile.recovery = RecoveryPolicy::clamp_out_of_range;
    } else {
        result.error = ErrorCode::malformed_encoding;
        return result;
    }

    if (!take_field(lines[7], "allow_partial=", value)) {
        result.error = ErrorCode::malformed_encoding;
        return result;
    }
    if (value == "0") {
        result.profile.allow_partial_frames = false;
    } else if (value == "1") {
        result.profile.allow_partial_frames = true;
    } else {
        result.error = ErrorCode::malformed_encoding;
        return result;
    }

    const ValidationResult validation = validate_profile(result.profile);
    if (!validation.ok()) {
        result.error = first_error(validation);
    }
    return result;
}

} // namespace lumen::audrobust

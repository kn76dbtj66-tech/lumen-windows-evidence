#include "lumen/signrep/signrep.hpp"

#include <array>
#include <charconv>
#include <limits>
#include <string>
#include <system_error>

namespace lumen::signrep {
namespace {

constexpr unsigned kAllPipelineBits =
    (1U << static_cast<unsigned>(kPipelineStepCount)) - 1U;
constexpr unsigned kTimestampStepBit =
    1U << static_cast<unsigned>(PipelineStep::TimestampPolicyChecked);

bool is_hex(char value) noexcept {
    return (value >= '0' && value <= '9') ||
           (value >= 'a' && value <= 'f') ||
           (value >= 'A' && value <= 'F');
}

bool is_publisher_id_char(char value) noexcept {
    return (value >= 'a' && value <= 'z') ||
           (value >= 'A' && value <= 'Z') ||
           (value >= '0' && value <= '9') ||
           value == '.' || value == '_' || value == '-';
}

void append_field(
    std::string& output,
    std::string_view key,
    std::string_view value) {
    output.append(key);
    output.push_back('=');
    output.append(value);
    output.push_back('\n');
}

void append_number(
    std::string& output,
    std::string_view key,
    std::uint64_t value) {
    const std::string text = std::to_string(value);
    append_field(output, key, text);
}

bool split_lines(
    std::string_view text,
    std::array<std::string_view, 15>& lines) noexcept {
    std::size_t offset = 0;
    for (auto& line : lines) {
        const auto end = text.find('\n', offset);
        if (end == std::string_view::npos) {
            return false;
        }
        line = text.substr(offset, end - offset);
        offset = end + 1;
    }
    return offset == text.size();
}

std::optional<std::string_view> field_value(
    std::string_view line,
    std::string_view prefix) noexcept {
    if (!line.starts_with(prefix)) {
        return std::nullopt;
    }
    return line.substr(prefix.size());
}

bool parse_u64(std::string_view text, std::uint64_t& output) {
    if (text.empty()) {
        return false;
    }

    std::uint64_t parsed{};
    const auto result = std::from_chars(
        text.data(),
        text.data() + text.size(),
        parsed,
        10);
    if (result.ec != std::errc{} ||
        result.ptr != text.data() + text.size() ||
        std::to_string(parsed) != text) {
        return false;
    }

    output = parsed;
    return true;
}

bool parse_field(
    std::string_view line,
    std::string_view prefix,
    std::uint64_t& output) {
    const auto value = field_value(line, prefix);
    return value.has_value() && parse_u64(*value, output);
}

} // namespace

bool is_valid(const Certificate& certificate) noexcept {
    if (certificate.fingerprint_sha256.size() != 64U ||
        certificate.publisher_id.empty() ||
        certificate.publisher_id.size() > 64U ||
        certificate.not_after_utc <= certificate.not_before_utc ||
        static_cast<unsigned>(certificate.status) >
            static_cast<unsigned>(CertificateStatus::Rejected)) {
        return false;
    }

    for (const char value : certificate.fingerprint_sha256) {
        if (!is_hex(value)) {
            return false;
        }
    }
    for (const char value : certificate.publisher_id) {
        if (!is_publisher_id_char(value)) {
            return false;
        }
    }
    return true;
}

bool apply_event(
    Certificate& certificate,
    CertificateEvent event,
    std::uint64_t now_utc) noexcept {
    if (!is_valid(certificate)) {
        return false;
    }

    switch (event) {
    case CertificateEvent::Submit:
        if (certificate.status != CertificateStatus::Draft) {
            return false;
        }
        certificate.status = CertificateStatus::PendingValidation;
        return true;

    case CertificateEvent::Approve:
        if (certificate.status != CertificateStatus::PendingValidation ||
            !certificate.private_key_available ||
            now_utc < certificate.not_before_utc ||
            now_utc >= certificate.not_after_utc) {
            return false;
        }
        certificate.status = CertificateStatus::Active;
        return true;

    case CertificateEvent::Reject:
        if (certificate.status != CertificateStatus::PendingValidation) {
            return false;
        }
        certificate.status = CertificateStatus::Rejected;
        return true;

    case CertificateEvent::Revoke:
        if (certificate.status != CertificateStatus::Active &&
            certificate.status != CertificateStatus::Expiring) {
            return false;
        }
        certificate.status = CertificateStatus::Revoked;
        return true;
    }

    return false;
}

bool refresh_certificate(
    Certificate& certificate,
    std::uint64_t now_utc,
    std::uint32_t warning_days) noexcept {
    if (!is_valid(certificate) ||
        (certificate.status != CertificateStatus::Active &&
         certificate.status != CertificateStatus::Expiring)) {
        return false;
    }

    if (now_utc >= certificate.not_after_utc) {
        certificate.status = CertificateStatus::Expired;
        return true;
    }

    if (certificate.status == CertificateStatus::Active) {
        constexpr std::uint64_t seconds_per_day = 24U * 60U * 60U;
        const auto warning_seconds =
            static_cast<std::uint64_t>(warning_days) * seconds_per_day;
        if (certificate.not_after_utc - now_utc <= warning_seconds) {
            certificate.status = CertificateStatus::Expiring;
        }
    }
    return true;
}

bool is_valid(const TimestampPolicy& policy) noexcept {
    return static_cast<unsigned>(policy.mode) <=
           static_cast<unsigned>(TimestampMode::Forbidden);
}

bool timestamp_is_acceptable(
    const TimestampPolicy& policy,
    bool timestamp_present,
    std::uint64_t timestamp_utc,
    std::uint64_t now_utc) noexcept {
    if (!is_valid(policy)) {
        return false;
    }
    if (policy.mode == TimestampMode::Forbidden) {
        return !timestamp_present;
    }
    if (!timestamp_present) {
        return policy.mode == TimestampMode::Optional;
    }
    if (timestamp_utc <= now_utc) {
        return now_utc - timestamp_utc <= policy.max_age_seconds;
    }
    return timestamp_utc - now_utc <= policy.max_future_skew_seconds;
}

bool is_valid(const SigningPipeline& pipeline) noexcept {
    const auto mask = static_cast<unsigned>(pipeline.completed_mask);
    if (mask > kAllPipelineBits || (mask & (mask + 1U)) != 0U) {
        return false;
    }
    return !pipeline.timestamp_attached ||
           (mask & kTimestampStepBit) != 0U;
}

std::optional<PipelineStep> next_step(
    const SigningPipeline& pipeline) noexcept {
    if (!is_valid(pipeline)) {
        return std::nullopt;
    }

    const auto mask = static_cast<unsigned>(pipeline.completed_mask);
    for (std::size_t index = 0; index < kPipelineStepCount; ++index) {
        const auto bit = 1U << static_cast<unsigned>(index);
        if ((mask & bit) == 0U) {
            return static_cast<PipelineStep>(index);
        }
    }
    return std::nullopt;
}

bool complete_step(SigningPipeline& pipeline, PipelineStep step) noexcept {
    if (!is_valid(pipeline) ||
        static_cast<unsigned>(step) >=
            static_cast<unsigned>(kPipelineStepCount) ||
        step == PipelineStep::TimestampPolicyChecked) {
        return false;
    }

    const auto next = next_step(pipeline);
    if (!next.has_value() || *next != step) {
        return false;
    }

    const auto bit = 1U << static_cast<unsigned>(step);
    pipeline.completed_mask =
        static_cast<std::uint8_t>(
            static_cast<unsigned>(pipeline.completed_mask) | bit);
    return true;
}

bool record_timestamp_decision(
    SigningPipeline& pipeline,
    const TimestampPolicy& policy,
    bool timestamp_present,
    std::uint64_t timestamp_utc,
    std::uint64_t now_utc) noexcept {
    if (!is_valid(pipeline)) {
        return false;
    }

    const auto next = next_step(pipeline);
    if (!next.has_value() ||
        *next != PipelineStep::TimestampPolicyChecked ||
        !timestamp_is_acceptable(
            policy,
            timestamp_present,
            timestamp_utc,
            now_utc)) {
        return false;
    }

    pipeline.timestamp_attached = timestamp_present;
    pipeline.completed_mask =
        static_cast<std::uint8_t>(
            static_cast<unsigned>(pipeline.completed_mask) |
            kTimestampStepBit);
    return true;
}

bool pipeline_complete(const SigningPipeline& pipeline) noexcept {
    return is_valid(pipeline) &&
           static_cast<unsigned>(pipeline.completed_mask) ==
               kAllPipelineBits;
}

bool is_valid(const Reputation& reputation) noexcept {
    return reputation.releases_seen != 0U ||
           reputation.clean_downloads == 0U;
}

bool record_release(Reputation& reputation) noexcept {
    if (reputation.releases_seen ==
        std::numeric_limits<std::uint32_t>::max()) {
        return false;
    }
    ++reputation.releases_seen;
    return true;
}

bool record_clean_downloads(
    Reputation& reputation,
    std::uint64_t count) noexcept {
    if (reputation.releases_seen == 0U || count == 0U ||
        reputation.clean_downloads ==
            std::numeric_limits<std::uint64_t>::max()) {
        return false;
    }

    const auto remaining =
        std::numeric_limits<std::uint64_t>::max() -
        reputation.clean_downloads;
    reputation.clean_downloads += count > remaining ? remaining : count;
    return true;
}

bool record_warning(Reputation& reputation) noexcept {
    if (reputation.warning_events ==
        std::numeric_limits<std::uint32_t>::max()) {
        return false;
    }
    ++reputation.warning_events;
    return true;
}

ReputationTier reputation_tier(const Reputation& reputation) noexcept {
    if (reputation.releases_seen == 0U) {
        return ReputationTier::Unknown;
    }
    if (reputation.clean_downloads < 100U) {
        return ReputationTier::Initial;
    }
    if (reputation.clean_downloads < 1'000U) {
        return ReputationTier::Building;
    }
    if (reputation.clean_downloads < 10'000U) {
        return ReputationTier::Growing;
    }
    return ReputationTier::Established;
}

std::uint8_t recommended_rollout_percent(
    const Reputation& reputation) noexcept {
    if (reputation.releases_seen == 0U) {
        return 0U;
    }

    std::uint8_t percent = 5U;
    if (reputation.clean_downloads >= 50'000U) {
        percent = 100U;
    } else if (reputation.clean_downloads >= 10'000U) {
        percent = 50U;
    } else if (reputation.clean_downloads >= 1'000U) {
        percent = 25U;
    } else if (reputation.clean_downloads >= 100U) {
        percent = 10U;
    }

    return reputation.warning_events == 0U || percent <= 5U ? percent : 5U;
}

bool is_valid(const State& state) noexcept {
    return is_valid(state.certificate) &&
           is_valid(state.timestamp_policy) &&
           is_valid(state.pipeline) &&
           is_valid(state.reputation);
}

std::optional<std::string> encode(const State& state) {
    if (!is_valid(state)) {
        return std::nullopt;
    }

    std::string output = "LUMEN_SIGNREP 1\n";
    append_field(
        output,
        "certificate.fingerprint_sha256",
        state.certificate.fingerprint_sha256);
    append_field(
        output,
        "certificate.publisher_id",
        state.certificate.publisher_id);
    append_number(
        output,
        "certificate.status",
        static_cast<unsigned>(state.certificate.status));
    append_number(
        output,
        "certificate.not_before_utc",
        state.certificate.not_before_utc);
    append_number(
        output,
        "certificate.not_after_utc",
        state.certificate.not_after_utc);
    append_number(
        output,
        "certificate.private_key_available",
        state.certificate.private_key_available ? 1U : 0U);
    append_number(
        output,
        "timestamp.mode",
        static_cast<unsigned>(state.timestamp_policy.mode));
    append_number(
        output,
        "timestamp.max_age_seconds",
        state.timestamp_policy.max_age_seconds);
    append_number(
        output,
        "timestamp.max_future_skew_seconds",
        state.timestamp_policy.max_future_skew_seconds);
    append_number(
        output,
        "pipeline.completed_mask",
        static_cast<unsigned>(state.pipeline.completed_mask));
    append_number(
        output,
        "pipeline.timestamp_attached",
        state.pipeline.timestamp_attached ? 1U : 0U);
    append_number(
        output,
        "reputation.clean_downloads",
        state.reputation.clean_downloads);
    append_number(
        output,
        "reputation.releases_seen",
        state.reputation.releases_seen);
    append_number(
        output,
        "reputation.warning_events",
        state.reputation.warning_events);
    return output;
}

std::optional<State> decode(std::string_view text) {
    std::array<std::string_view, 15> lines{};
    if (!split_lines(text, lines) || lines[0] != "LUMEN_SIGNREP 1") {
        return std::nullopt;
    }

    const auto fingerprint =
        field_value(lines[1], "certificate.fingerprint_sha256=");
    const auto publisher =
        field_value(lines[2], "certificate.publisher_id=");
    if (!fingerprint.has_value() || !publisher.has_value()) {
        return std::nullopt;
    }

    std::uint64_t status{};
    std::uint64_t not_before{};
    std::uint64_t not_after{};
    std::uint64_t private_key{};
    std::uint64_t timestamp_mode{};
    std::uint64_t max_age{};
    std::uint64_t max_future_skew{};
    std::uint64_t pipeline_mask{};
    std::uint64_t timestamp_attached{};
    std::uint64_t clean_downloads{};
    std::uint64_t releases_seen{};
    std::uint64_t warning_events{};

    if (!parse_field(lines[3], "certificate.status=", status) ||
        !parse_field(lines[4], "certificate.not_before_utc=", not_before) ||
        !parse_field(lines[5], "certificate.not_after_utc=", not_after) ||
        !parse_field(
            lines[6],
            "certificate.private_key_available=",
            private_key) ||
        !parse_field(lines[7], "timestamp.mode=", timestamp_mode) ||
        !parse_field(lines[8], "timestamp.max_age_seconds=", max_age) ||
        !parse_field(
            lines[9],
            "timestamp.max_future_skew_seconds=",
            max_future_skew) ||
        !parse_field(lines[10], "pipeline.completed_mask=", pipeline_mask) ||
        !parse_field(
            lines[11],
            "pipeline.timestamp_attached=",
            timestamp_attached) ||
        !parse_field(
            lines[12],
            "reputation.clean_downloads=",
            clean_downloads) ||
        !parse_field(lines[13], "reputation.releases_seen=", releases_seen) ||
        !parse_field(
            lines[14],
            "reputation.warning_events=",
            warning_events)) {
        return std::nullopt;
    }

    if (status > static_cast<unsigned>(CertificateStatus::Rejected) ||
        private_key > 1U ||
        timestamp_mode > static_cast<unsigned>(TimestampMode::Forbidden) ||
        pipeline_mask > kAllPipelineBits ||
        timestamp_attached > 1U ||
        releases_seen > std::numeric_limits<std::uint32_t>::max() ||
        warning_events > std::numeric_limits<std::uint32_t>::max()) {
        return std::nullopt;
    }

    State state;
    state.certificate = Certificate{
        std::string(*fingerprint),
        std::string(*publisher),
        static_cast<CertificateStatus>(status),
        not_before,
        not_after,
        private_key != 0U};
    state.timestamp_policy = TimestampPolicy{
        static_cast<TimestampMode>(timestamp_mode),
        max_age,
        max_future_skew};
    state.pipeline = SigningPipeline{
        static_cast<std::uint8_t>(pipeline_mask),
        timestamp_attached != 0U};
    state.reputation = Reputation{
        clean_downloads,
        static_cast<std::uint32_t>(releases_seen),
        static_cast<std::uint32_t>(warning_events)};

    if (!is_valid(state)) {
        return std::nullopt;
    }
    return state;
}

} // namespace lumen::signrep

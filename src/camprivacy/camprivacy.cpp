#include "lumen/camprivacy/camprivacy.hpp"

#include <charconv>
#include <limits>
#include <sstream>
#include <system_error>
#include <utility>

namespace lumen::camprivacy {
namespace {

constexpr std::string_view kHeader = "LUMEN-CAMPRIVACY/1";
constexpr std::size_t kMaximumRecordSize = 512;

[[nodiscard]] bool valid_state(ConsentState state) noexcept {
    switch (state) {
        case ConsentState::Unknown:
        case ConsentState::Granted:
        case ConsentState::Denied:
        case ConsentState::Revoked:
            return true;
    }
    return false;
}

[[nodiscard]] bool valid_indicator_policy(
    LiveIndicatorPolicy policy) noexcept {
    switch (policy) {
        case LiveIndicatorPolicy::RequiredWhileLive:
        case LiveIndicatorPolicy::RequiredAlways:
            return true;
    }
    return false;
}

[[nodiscard]] bool valid_record(const ConsentRecord& record) noexcept {
    return valid_state(record.state) &&
           record.local_only &&
           valid_indicator_policy(record.indicator_policy) &&
           valid_retention_policy(record.retention);
}

[[nodiscard]] std::string_view state_name(ConsentState state) noexcept {
    switch (state) {
        case ConsentState::Unknown:
            return "unknown";
        case ConsentState::Granted:
            return "granted";
        case ConsentState::Denied:
            return "denied";
        case ConsentState::Revoked:
            return "revoked";
    }
    return {};
}

[[nodiscard]] std::optional<ConsentState> parse_state(
    std::string_view value) noexcept {
    if (value == "unknown") {
        return ConsentState::Unknown;
    }
    if (value == "granted") {
        return ConsentState::Granted;
    }
    if (value == "denied") {
        return ConsentState::Denied;
    }
    if (value == "revoked") {
        return ConsentState::Revoked;
    }
    return std::nullopt;
}

[[nodiscard]] std::string_view indicator_name(
    LiveIndicatorPolicy policy) noexcept {
    switch (policy) {
        case LiveIndicatorPolicy::RequiredWhileLive:
            return "required_while_live";
        case LiveIndicatorPolicy::RequiredAlways:
            return "required_always";
    }
    return {};
}

[[nodiscard]] std::optional<LiveIndicatorPolicy> parse_indicator(
    std::string_view value) noexcept {
    if (value == "required_while_live") {
        return LiveIndicatorPolicy::RequiredWhileLive;
    }
    if (value == "required_always") {
        return LiveIndicatorPolicy::RequiredAlways;
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<bool> parse_bool(
    std::string_view value) noexcept {
    if (value == "0") {
        return false;
    }
    if (value == "1") {
        return true;
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<std::uint64_t> parse_u64(
    std::string_view value) noexcept {
    if (value.empty()) {
        return std::nullopt;
    }

    std::uint64_t parsed = 0;
    const auto result = std::from_chars(
        value.data(), value.data() + value.size(), parsed, 10);
    if (result.ec != std::errc{} ||
        result.ptr != value.data() + value.size()) {
        return std::nullopt;
    }
    return parsed;
}

}  // namespace

bool valid_retention_policy(const RetentionPolicy& policy) noexcept {
    if (!policy.enabled) {
        return policy.max_age_seconds == 0 && policy.max_items == 0;
    }
    return policy.max_age_seconds > 0 && policy.max_items > 0;
}

RetentionDecision assess_retention(
    const RetentionPolicy& policy,
    std::uint64_t created_at_seconds,
    std::uint64_t now_seconds,
    std::uint32_t stored_item_count) noexcept {
    if (!valid_retention_policy(policy)) {
        return RetentionDecision::InvalidPolicy;
    }
    if (!policy.enabled) {
        return RetentionDecision::Disabled;
    }
    if (now_seconds < created_at_seconds) {
        return RetentionDecision::InvalidTime;
    }
    if (now_seconds - created_at_seconds >= policy.max_age_seconds) {
        return RetentionDecision::Expired;
    }
    if (stored_item_count >= policy.max_items) {
        return RetentionDecision::CapacityReached;
    }
    return RetentionDecision::Retain;
}

std::optional<std::string> encode_consent_record(
    const ConsentRecord& record) {
    if (!valid_record(record)) {
        return std::nullopt;
    }

    std::string encoded;
    encoded.reserve(192);
    encoded.append(kHeader);
    encoded.push_back('\n');
    encoded.append("state=");
    encoded.append(state_name(record.state));
    encoded.push_back('\n');
    encoded.append("local_only=1\n");
    encoded.append("indicator=");
    encoded.append(indicator_name(record.indicator_policy));
    encoded.push_back('\n');
    encoded.append("retention_enabled=");
    encoded.append(record.retention.enabled ? "1\n" : "0\n");
    encoded.append("retention_max_age_seconds=");
    encoded.append(std::to_string(record.retention.max_age_seconds));
    encoded.push_back('\n');
    encoded.append("retention_max_items=");
    encoded.append(std::to_string(record.retention.max_items));
    encoded.push_back('\n');
    encoded.append("revision=");
    encoded.append(std::to_string(record.revision));
    encoded.push_back('\n');
    return encoded;
}

std::optional<ConsentRecord> decode_consent_record(
    std::string_view encoded) {
    if (encoded.empty() ||
        encoded.size() > kMaximumRecordSize ||
        encoded.back() != '\n') {
        return std::nullopt;
    }

    std::istringstream input{std::string(encoded)};
    std::string line;
    if (!std::getline(input, line) || line != kHeader) {
        return std::nullopt;
    }

    const auto read_value = [&input](
        std::string_view key) -> std::optional<std::string> {
        std::string next_line;
        const std::string prefix = std::string(key) + "=";
        if (!std::getline(input, next_line) ||
            next_line.compare(0, prefix.size(), prefix) != 0) {
            return std::nullopt;
        }
        return next_line.substr(prefix.size());
    };

    const auto state_text = read_value("state");
    const auto local_only_text = read_value("local_only");
    const auto indicator_text = read_value("indicator");
    const auto retention_enabled_text = read_value("retention_enabled");
    const auto retention_age_text =
        read_value("retention_max_age_seconds");
    const auto retention_items_text = read_value("retention_max_items");
    const auto revision_text = read_value("revision");

    std::string trailing;
    if (!state_text || !local_only_text || !indicator_text ||
        !retention_enabled_text || !retention_age_text ||
        !retention_items_text || !revision_text ||
        std::getline(input, trailing)) {
        return std::nullopt;
    }

    const auto state = parse_state(*state_text);
    const auto local_only = parse_bool(*local_only_text);
    const auto indicator = parse_indicator(*indicator_text);
    const auto retention_enabled = parse_bool(*retention_enabled_text);
    const auto retention_age = parse_u64(*retention_age_text);
    const auto retention_items = parse_u64(*retention_items_text);
    const auto revision = parse_u64(*revision_text);

    if (!state || !local_only || !*local_only || !indicator ||
        !retention_enabled || !retention_age || !retention_items ||
        !revision ||
        *retention_items > std::numeric_limits<std::uint32_t>::max()) {
        return std::nullopt;
    }

    ConsentRecord record;
    record.state = *state;
    record.local_only = *local_only;
    record.indicator_policy = *indicator;
    record.retention.enabled = *retention_enabled;
    record.retention.max_age_seconds = *retention_age;
    record.retention.max_items =
        static_cast<std::uint32_t>(*retention_items);
    record.revision = *revision;

    if (!valid_record(record)) {
        return std::nullopt;
    }
    return record;
}

ConsentState PrivacyModel::consent_state() const noexcept {
    return state_;
}

bool PrivacyModel::local_only_guaranteed() const noexcept {
    return true;
}

bool PrivacyModel::recording_enabled() const noexcept {
    return recording_enabled_;
}

bool PrivacyModel::live_active() const noexcept {
    return live_active_;
}

bool PrivacyModel::should_show_live_indicator() const noexcept {
    return indicator_policy_ == LiveIndicatorPolicy::RequiredAlways ||
           live_active_;
}

LiveIndicatorPolicy PrivacyModel::indicator_policy() const noexcept {
    return indicator_policy_;
}

const RetentionPolicy& PrivacyModel::retention_policy() const noexcept {
    return retention_;
}

ConsentTransitionResult PrivacyModel::transition_consent(
    ConsentState next) noexcept {
    if (!valid_state(next)) {
        return ConsentTransitionResult::Rejected;
    }
    if (next == state_) {
        return ConsentTransitionResult::Unchanged;
    }

    bool allowed = false;
    switch (state_) {
        case ConsentState::Unknown:
            allowed = next == ConsentState::Granted ||
                      next == ConsentState::Denied;
            break;
        case ConsentState::Granted:
            allowed = next == ConsentState::Denied ||
                      next == ConsentState::Revoked;
            break;
        case ConsentState::Denied:
            allowed = next == ConsentState::Granted;
            break;
        case ConsentState::Revoked:
            allowed = next == ConsentState::Granted ||
                      next == ConsentState::Denied;
            break;
    }

    if (!allowed || !bump_revision()) {
        return ConsentTransitionResult::Rejected;
    }

    state_ = next;
    if (state_ != ConsentState::Granted) {
        live_active_ = false;
        recording_enabled_ = false;
    }
    return ConsentTransitionResult::Applied;
}

LiveStartResult PrivacyModel::start_live(
    bool indicator_available) noexcept {
    if (live_active_) {
        return LiveStartResult::AlreadyActive;
    }
    if (state_ != ConsentState::Granted) {
        return LiveStartResult::ConsentRequired;
    }
    if (!indicator_available) {
        return LiveStartResult::IndicatorUnavailable;
    }
    live_active_ = true;
    return LiveStartResult::Started;
}

void PrivacyModel::stop_live() noexcept {
    live_active_ = false;
    recording_enabled_ = false;
}

bool PrivacyModel::set_recording_enabled(bool enabled) noexcept {
    if (!enabled) {
        recording_enabled_ = false;
        return true;
    }
    if (state_ != ConsentState::Granted || !live_active_) {
        return false;
    }
    recording_enabled_ = true;
    return true;
}

bool PrivacyModel::set_indicator_policy(
    LiveIndicatorPolicy policy) noexcept {
    if (!valid_indicator_policy(policy)) {
        return false;
    }
    if (policy == indicator_policy_) {
        return true;
    }
    if (!bump_revision()) {
        return false;
    }
    indicator_policy_ = policy;
    return true;
}

bool PrivacyModel::set_retention_policy(
    const RetentionPolicy& policy) noexcept {
    if (!valid_retention_policy(policy)) {
        return false;
    }
    if (policy.enabled == retention_.enabled &&
        policy.max_age_seconds == retention_.max_age_seconds &&
        policy.max_items == retention_.max_items) {
        return true;
    }
    if (!bump_revision()) {
        return false;
    }
    retention_ = policy;
    return true;
}

ConsentRecord PrivacyModel::consent_record() const noexcept {
    ConsentRecord record;
    record.state = state_;
    record.local_only = true;
    record.indicator_policy = indicator_policy_;
    record.retention = retention_;
    record.revision = revision_;
    return record;
}

bool PrivacyModel::restore_consent_record(
    const ConsentRecord& record) noexcept {
    if (!valid_record(record)) {
        return false;
    }
    state_ = record.state;
    indicator_policy_ = record.indicator_policy;
    retention_ = record.retention;
    revision_ = record.revision;
    live_active_ = false;
    recording_enabled_ = false;
    return true;
}

bool PrivacyModel::bump_revision() noexcept {
    if (revision_ == std::numeric_limits<std::uint64_t>::max()) {
        return false;
    }
    ++revision_;
    return true;
}

}  // namespace lumen::camprivacy

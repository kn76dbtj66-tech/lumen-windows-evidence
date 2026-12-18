#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace lumen::camprivacy {

// Policy and data model only. This API does not access cameras or send data.
enum class ConsentState : std::uint8_t {
    Unknown,
    Granted,
    Denied,
    Revoked
};

enum class LiveIndicatorPolicy : std::uint8_t {
    RequiredWhileLive,
    RequiredAlways
};

enum class ConsentTransitionResult : std::uint8_t {
    Applied,
    Unchanged,
    Rejected
};

enum class LiveStartResult : std::uint8_t {
    Started,
    AlreadyActive,
    ConsentRequired,
    IndicatorUnavailable
};

enum class RetentionDecision : std::uint8_t {
    Retain,
    Disabled,
    Expired,
    CapacityReached,
    InvalidTime,
    InvalidPolicy
};

struct RetentionPolicy {
    bool enabled{false};
    std::uint64_t max_age_seconds{0};
    std::uint32_t max_items{0};
};

struct ConsentRecord {
    ConsentState state{ConsentState::Unknown};
    bool local_only{true};
    LiveIndicatorPolicy indicator_policy{
        LiveIndicatorPolicy::RequiredWhileLive};
    RetentionPolicy retention{};
    std::uint64_t revision{0};
};

[[nodiscard]] bool valid_retention_policy(
    const RetentionPolicy& policy) noexcept;

// At exactly max_age_seconds, an item is considered expired.
[[nodiscard]] RetentionDecision assess_retention(
    const RetentionPolicy& policy,
    std::uint64_t created_at_seconds,
    std::uint64_t now_seconds,
    std::uint32_t stored_item_count) noexcept;

// Records use a strict, versioned text format. Invalid records cannot encode.
[[nodiscard]] std::optional<std::string> encode_consent_record(
    const ConsentRecord& record);

[[nodiscard]] std::optional<ConsentRecord> decode_consent_record(
    std::string_view encoded);

class PrivacyModel final {
public:
    PrivacyModel() noexcept = default;

    [[nodiscard]] ConsentState consent_state() const noexcept;
    [[nodiscard]] bool local_only_guaranteed() const noexcept;
    [[nodiscard]] bool recording_enabled() const noexcept;
    [[nodiscard]] bool live_active() const noexcept;
    [[nodiscard]] bool should_show_live_indicator() const noexcept;
    [[nodiscard]] LiveIndicatorPolicy indicator_policy() const noexcept;
    [[nodiscard]] const RetentionPolicy& retention_policy() const noexcept;

    [[nodiscard]] ConsentTransitionResult transition_consent(
        ConsentState next) noexcept;

    // Starting a modeled live session requires consent and an available
    // indicator. No camera is opened by this operation.
    [[nodiscard]] LiveStartResult start_live(
        bool indicator_available) noexcept;
    void stop_live() noexcept;

    // Recording is OFF by default and can be enabled only during an
    // authorized modeled live session.
    [[nodiscard]] bool set_recording_enabled(bool enabled) noexcept;

    [[nodiscard]] bool set_indicator_policy(
        LiveIndicatorPolicy policy) noexcept;
    [[nodiscard]] bool set_retention_policy(
        const RetentionPolicy& policy) noexcept;

    [[nodiscard]] ConsentRecord consent_record() const noexcept;

    // Restoring a record always leaves live activity and recording OFF.
    [[nodiscard]] bool restore_consent_record(
        const ConsentRecord& record) noexcept;

private:
    [[nodiscard]] bool bump_revision() noexcept;

    ConsentState state_{ConsentState::Unknown};
    LiveIndicatorPolicy indicator_policy_{
        LiveIndicatorPolicy::RequiredWhileLive};
    RetentionPolicy retention_{};
    std::uint64_t revision_{0};
    bool live_active_{false};
    bool recording_enabled_{false};
};

}  // namespace lumen::camprivacy

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace lumen::signrep {

// This is a deterministic release-planning model. It performs no signing,
// certificate-store access, network requests, or SmartScreen queries.
enum class CertificateStatus : std::uint8_t {
    Draft,
    PendingValidation,
    Active,
    Expiring,
    Expired,
    Revoked,
    Rejected
};

enum class CertificateEvent : std::uint8_t {
    Submit,
    Approve,
    Reject,
    Revoke
};

struct Certificate {
    std::string fingerprint_sha256;
    std::string publisher_id;
    CertificateStatus status{CertificateStatus::Draft};
    std::uint64_t not_before_utc{};
    std::uint64_t not_after_utc{};
    bool private_key_available{};

    friend bool operator==(const Certificate&, const Certificate&) = default;
};

bool is_valid(const Certificate& certificate) noexcept;
bool apply_event(
    Certificate& certificate,
    CertificateEvent event,
    std::uint64_t now_utc) noexcept;

// Moves Active certificates to Expiring inside the warning window, or to
// Expired at/after not_after_utc. Returns false for invalid or inapplicable
// certificate states.
bool refresh_certificate(
    Certificate& certificate,
    std::uint64_t now_utc,
    std::uint32_t warning_days) noexcept;

enum class TimestampMode : std::uint8_t {
    Required,
    Optional,
    Forbidden
};

struct TimestampPolicy {
    TimestampMode mode{TimestampMode::Required};
    std::uint64_t max_age_seconds{7U * 24U * 60U * 60U};
    std::uint64_t max_future_skew_seconds{300U};

    friend bool operator==(const TimestampPolicy&, const TimestampPolicy&) = default;
};

bool is_valid(const TimestampPolicy& policy) noexcept;
bool timestamp_is_acceptable(
    const TimestampPolicy& policy,
    bool timestamp_present,
    std::uint64_t timestamp_utc,
    std::uint64_t now_utc) noexcept;

enum class PipelineStep : std::uint8_t {
    ArtifactReviewed,
    CertificateChecked,
    SignaturePrepared,
    TimestampPolicyChecked,
    SignatureVerified,
    PackageReviewed
};

inline constexpr std::size_t kPipelineStepCount = 6;

struct SigningPipeline {
    std::uint8_t completed_mask{};
    bool timestamp_attached{};

    friend bool operator==(const SigningPipeline&, const SigningPipeline&) = default;
};

bool is_valid(const SigningPipeline& pipeline) noexcept;
std::optional<PipelineStep> next_step(const SigningPipeline& pipeline) noexcept;

// Completes the next checklist item. TimestampPolicyChecked must be recorded
// through record_timestamp_decision so policy is evaluated first.
bool complete_step(SigningPipeline& pipeline, PipelineStep step) noexcept;
bool record_timestamp_decision(
    SigningPipeline& pipeline,
    const TimestampPolicy& policy,
    bool timestamp_present,
    std::uint64_t timestamp_utc,
    std::uint64_t now_utc) noexcept;
bool pipeline_complete(const SigningPipeline& pipeline) noexcept;

enum class ReputationTier : std::uint8_t {
    Unknown,
    Initial,
    Building,
    Growing,
    Established
};

// Transparent rollout heuristic; this does not predict or query Microsoft's
// SmartScreen reputation service.
struct Reputation {
    std::uint64_t clean_downloads{};
    std::uint32_t releases_seen{};
    std::uint32_t warning_events{};

    friend bool operator==(const Reputation&, const Reputation&) = default;
};

bool is_valid(const Reputation& reputation) noexcept;
bool record_release(Reputation& reputation) noexcept;
bool record_clean_downloads(
    Reputation& reputation,
    std::uint64_t count) noexcept;
bool record_warning(Reputation& reputation) noexcept;
ReputationTier reputation_tier(const Reputation& reputation) noexcept;
std::uint8_t recommended_rollout_percent(
    const Reputation& reputation) noexcept;

struct State {
    Certificate certificate;
    TimestampPolicy timestamp_policy;
    SigningPipeline pipeline;
    Reputation reputation;

    friend bool operator==(const State&, const State&) = default;
};

bool is_valid(const State& state) noexcept;

// Encodes canonical LUMEN_SIGNREP 1 text. Invalid states are rejected.
std::optional<std::string> encode(const State& state);
std::optional<State> decode(std::string_view text);

} // namespace lumen::signrep

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::autoupdate {

enum class Channel {
    stable,
    beta,
    nightly
};

enum class UpdateState {
    disabled,
    idle,
    checking,
    update_available,
    consent_required,
    authorized,
    installing,
    completed,
    rollback_required,
    rolled_back,
    failed
};

struct Version {
    std::uint32_t major{0};
    std::uint32_t minor{0};
    std::uint32_t patch{0};
    std::string prerelease;

    bool operator==(const Version&) const = default;
};

bool is_valid_version(const Version& version);
std::optional<Version> parse_version(std::string_view text);
std::string format_version(const Version& version);

// Returns -1, 0, or 1 using SemVer precedence. Build metadata is unsupported.
int compare_versions(const Version& left, const Version& right);
bool channel_allows(Channel channel, const Version& candidate);

struct Profile {
    bool enabled{false};
    bool install_opt_in{false};
    Channel channel{Channel::stable};
    Version current{};

    bool operator==(const Profile&) const = default;
};

// Encoded profiles use a strict, canonical, newline-terminated format.
// An empty result means the supplied profile cannot be encoded.
std::string encode_profile(const Profile& profile);
std::optional<Profile> decode_profile(std::string_view text);

struct VerificationPolicy {
    bool require_signature{true};
    bool require_checksum{true};
    bool require_trusted_signer{true};
    std::vector<std::string> trusted_signers;
};

// Evidence is supplied by a verifier. This model performs no cryptography.
struct VerificationEvidence {
    bool signature_present{false};
    bool signature_valid{false};
    std::string signer;
    bool checksum_present{false};
    bool checksum_valid{false};
};

enum class VerificationResult {
    accepted,
    invalid_state,
    signature_missing,
    signature_invalid,
    signer_untrusted,
    checksum_missing,
    checksum_invalid
};

VerificationResult verify_artifact(
    const VerificationPolicy& policy,
    const VerificationEvidence& evidence);

enum class CandidateResult {
    accepted,
    invalid_state,
    disabled,
    invalid_version,
    not_newer,
    channel_rejected
};

struct RollbackPlan {
    Version from_version;
    Version to_version;
    bool explicit_confirmation_required{true};

    bool operator==(const RollbackPlan&) const = default;
};

// State and policy model only. It does not check a network, download, or install
// an artifact; callers provide candidate and verification evidence explicitly.
class UpdateMachine {
public:
    explicit UpdateMachine(Profile profile);

    const Profile& profile() const;
    UpdateState state() const;
    const std::optional<Version>& candidate() const;
    const std::optional<RollbackPlan>& rollback_plan() const;

    bool begin_check();
    CandidateResult offer_candidate(const Version& version);
    VerificationResult verify_candidate(
        const VerificationPolicy& policy,
        const VerificationEvidence& evidence);
    bool grant_consent();
    bool begin_install();
    bool complete_install();
    bool fail_install();
    bool request_rollback();
    bool confirm_rollback(bool confirmed);

private:
    Profile profile_;
    UpdateState state_;
    std::optional<Version> candidate_;
    std::optional<Version> previous_version_;
    std::optional<RollbackPlan> rollback_plan_;
    bool candidate_verified_{false};
};

}  // namespace lumen::autoupdate

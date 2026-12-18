#include "lumen/autoupdate/autoupdate.hpp"

#include <algorithm>
#include <charconv>
#include <system_error>

namespace lumen::autoupdate {
namespace {

bool valid_channel(Channel channel)
{
    switch (channel) {
    case Channel::stable:
    case Channel::beta:
    case Channel::nightly:
        return true;
    }
    return false;
}

std::string_view channel_name(Channel channel)
{
    switch (channel) {
    case Channel::stable:
        return "stable";
    case Channel::beta:
        return "beta";
    case Channel::nightly:
        return "nightly";
    }
    return {};
}

std::optional<Channel> parse_channel(std::string_view text)
{
    if (text == "stable") {
        return Channel::stable;
    }
    if (text == "beta") {
        return Channel::beta;
    }
    if (text == "nightly") {
        return Channel::nightly;
    }
    return std::nullopt;
}

bool parse_uint32(std::string_view text, std::uint32_t& value)
{
    if (text.empty() || (text.size() > 1U && text.front() == '0')) {
        return false;
    }

    const char* const begin = text.data();
    const char* const end = begin + text.size();
    const auto result = std::from_chars(begin, end, value, 10);
    return result.ec == std::errc{} && result.ptr == end;
}

bool is_ascii_alphanumeric(char character)
{
    return (character >= 'a' && character <= 'z')
        || (character >= 'A' && character <= 'Z')
        || (character >= '0' && character <= '9');
}

bool is_numeric(std::string_view text)
{
    return !text.empty()
        && std::all_of(text.begin(), text.end(), [](char character) {
               return character >= '0' && character <= '9';
           });
}

bool valid_prerelease(std::string_view prerelease)
{
    if (prerelease.empty()) {
        return true;
    }

    std::size_t start = 0;
    while (start < prerelease.size()) {
        const std::size_t end = prerelease.find('.', start);
        const std::size_t length = (end == std::string_view::npos)
            ? prerelease.size() - start
            : end - start;
        const std::string_view identifier = prerelease.substr(start, length);
        if (identifier.empty()) {
            return false;
        }

        for (const char character : identifier) {
            if (!is_ascii_alphanumeric(character) && character != '-') {
                return false;
            }
        }
        if (is_numeric(identifier) && identifier.size() > 1U
            && identifier.front() == '0') {
            return false;
        }

        if (end == std::string_view::npos) {
            return true;
        }
        start = end + 1U;
    }
    return false;
}

bool next_line(std::string_view text, std::size_t& offset,
               std::string_view& line)
{
    const std::size_t newline = text.find('\n', offset);
    if (newline == std::string_view::npos) {
        return false;
    }
    line = text.substr(offset, newline - offset);
    offset = newline + 1U;
    return true;
}

bool parse_bool_field(std::string_view line, std::string_view key, bool& value)
{
    const std::string prefix = std::string(key) + "=";
    if (!line.starts_with(prefix)) {
        return false;
    }

    const std::string_view encoded = line.substr(prefix.size());
    if (encoded == "0") {
        value = false;
        return true;
    }
    if (encoded == "1") {
        value = true;
        return true;
    }
    return false;
}

int compare_identifiers(std::string_view left, std::string_view right)
{
    const bool left_numeric = is_numeric(left);
    const bool right_numeric = is_numeric(right);

    if (left_numeric && right_numeric) {
        if (left.size() != right.size()) {
            return left.size() < right.size() ? -1 : 1;
        }
        if (left == right) {
            return 0;
        }
        return left < right ? -1 : 1;
    }
    if (left_numeric != right_numeric) {
        return left_numeric ? -1 : 1;
    }
    if (left == right) {
        return 0;
    }
    return left < right ? -1 : 1;
}

int compare_prerelease(std::string_view left, std::string_view right)
{
    if (left.empty() && right.empty()) {
        return 0;
    }
    if (left.empty()) {
        return 1;
    }
    if (right.empty()) {
        return -1;
    }

    std::size_t left_start = 0;
    std::size_t right_start = 0;
    while (left_start < left.size() && right_start < right.size()) {
        const std::size_t left_end = left.find('.', left_start);
        const std::size_t right_end = right.find('.', right_start);
        const std::size_t left_stop = left_end == std::string_view::npos
            ? left.size()
            : left_end;
        const std::size_t right_stop = right_end == std::string_view::npos
            ? right.size()
            : right_end;
        const std::string_view left_id =
            left.substr(left_start, left_stop - left_start);
        const std::string_view right_id =
            right.substr(right_start, right_stop - right_start);

        const int result = compare_identifiers(left_id, right_id);
        if (result != 0) {
            return result;
        }

        left_start = left_stop == left.size() ? left.size() : left_stop + 1U;
        right_start =
            right_stop == right.size() ? right.size() : right_stop + 1U;
    }

    if (left_start == left.size() && right_start == right.size()) {
        return 0;
    }
    return left_start == left.size() ? -1 : 1;
}

}  // namespace

bool is_valid_version(const Version& version)
{
    return valid_prerelease(version.prerelease);
}

std::optional<Version> parse_version(std::string_view text)
{
    const std::size_t dash = text.find('-');
    const std::string_view core = text.substr(0, dash);
    const std::string_view prerelease = dash == std::string_view::npos
        ? std::string_view{}
        : text.substr(dash + 1U);

    const std::size_t first_dot = core.find('.');
    if (first_dot == std::string_view::npos) {
        return std::nullopt;
    }
    const std::size_t second_dot = core.find('.', first_dot + 1U);
    if (second_dot == std::string_view::npos
        || core.find('.', second_dot + 1U) != std::string_view::npos) {
        return std::nullopt;
    }

    Version version;
    if (!parse_uint32(core.substr(0, first_dot), version.major)
        || !parse_uint32(core.substr(first_dot + 1U,
                                    second_dot - first_dot - 1U),
                         version.minor)
        || !parse_uint32(core.substr(second_dot + 1U), version.patch)
        || !valid_prerelease(prerelease)) {
        return std::nullopt;
    }

    version.prerelease = std::string(prerelease);
    return version;
}

std::string format_version(const Version& version)
{
    if (!is_valid_version(version)) {
        return {};
    }

    std::string result = std::to_string(version.major) + "."
        + std::to_string(version.minor) + "." + std::to_string(version.patch);
    if (!version.prerelease.empty()) {
        result += "-" + version.prerelease;
    }
    return result;
}

int compare_versions(const Version& left, const Version& right)
{
    if (left.major != right.major) {
        return left.major < right.major ? -1 : 1;
    }
    if (left.minor != right.minor) {
        return left.minor < right.minor ? -1 : 1;
    }
    if (left.patch != right.patch) {
        return left.patch < right.patch ? -1 : 1;
    }
    return compare_prerelease(left.prerelease, right.prerelease);
}

bool channel_allows(Channel channel, const Version& candidate)
{
    if (!valid_channel(channel) || !is_valid_version(candidate)) {
        return false;
    }

    switch (channel) {
    case Channel::stable:
        return candidate.prerelease.empty();
    case Channel::beta:
        if (candidate.prerelease.empty()) {
            return true;
        }
        return candidate.prerelease.substr(
                   0, candidate.prerelease.find('.')) == "beta";
    case Channel::nightly:
        return true;
    }
    return false;
}

std::string encode_profile(const Profile& profile)
{
    if (!valid_channel(profile.channel) || !is_valid_version(profile.current)) {
        return {};
    }

    return "lumen-autoupdate-profile-v1\n"
        + std::string("enabled=") + (profile.enabled ? "1\n" : "0\n")
        + "install_opt_in=" + (profile.install_opt_in ? "1\n" : "0\n")
        + "channel=" + std::string(channel_name(profile.channel)) + "\n"
        + "current=" + format_version(profile.current) + "\n";
}

std::optional<Profile> decode_profile(std::string_view text)
{
    std::size_t offset = 0;
    std::string_view header;
    std::string_view enabled_line;
    std::string_view opt_in_line;
    std::string_view channel_line;
    std::string_view current_line;

    if (!next_line(text, offset, header)
        || !next_line(text, offset, enabled_line)
        || !next_line(text, offset, opt_in_line)
        || !next_line(text, offset, channel_line)
        || !next_line(text, offset, current_line)
        || offset != text.size()
        || header != "lumen-autoupdate-profile-v1") {
        return std::nullopt;
    }

    Profile profile;
    if (!parse_bool_field(enabled_line, "enabled", profile.enabled)
        || !parse_bool_field(
            opt_in_line, "install_opt_in", profile.install_opt_in)
        || !channel_line.starts_with("channel=")
        || !current_line.starts_with("current=")) {
        return std::nullopt;
    }

    const auto channel = parse_channel(channel_line.substr(8U));
    const auto current = parse_version(current_line.substr(8U));
    if (!channel || !current) {
        return std::nullopt;
    }
    profile.channel = *channel;
    profile.current = *current;

    if (encode_profile(profile) != text) {
        return std::nullopt;
    }
    return profile;
}

VerificationResult verify_artifact(
    const VerificationPolicy& policy,
    const VerificationEvidence& evidence)
{
    if (!evidence.signature_present) {
        if (policy.require_signature) {
            return VerificationResult::signature_missing;
        }
    } else {
        if (!evidence.signature_valid) {
            return VerificationResult::signature_invalid;
        }
        if (policy.require_trusted_signer
            && (evidence.signer.empty()
                || std::find(policy.trusted_signers.begin(),
                             policy.trusted_signers.end(), evidence.signer)
                    == policy.trusted_signers.end())) {
            return VerificationResult::signer_untrusted;
        }
    }

    if (!evidence.checksum_present) {
        if (policy.require_checksum) {
            return VerificationResult::checksum_missing;
        }
    } else if (!evidence.checksum_valid) {
        return VerificationResult::checksum_invalid;
    }

    return VerificationResult::accepted;
}

UpdateMachine::UpdateMachine(Profile profile)
    : profile_(std::move(profile)),
      state_(profile_.enabled ? UpdateState::idle : UpdateState::disabled)
{
}

const Profile& UpdateMachine::profile() const
{
    return profile_;
}

UpdateState UpdateMachine::state() const
{
    return state_;
}

const std::optional<Version>& UpdateMachine::candidate() const
{
    return candidate_;
}

const std::optional<RollbackPlan>& UpdateMachine::rollback_plan() const
{
    return rollback_plan_;
}

bool UpdateMachine::begin_check()
{
    if (!profile_.enabled) {
        state_ = UpdateState::disabled;
        return false;
    }
    if (state_ != UpdateState::idle && state_ != UpdateState::failed
        && state_ != UpdateState::completed
        && state_ != UpdateState::rolled_back) {
        return false;
    }
    if (!valid_channel(profile_.channel)
        || !is_valid_version(profile_.current)) {
        state_ = UpdateState::failed;
        return false;
    }

    candidate_.reset();
    previous_version_.reset();
    rollback_plan_.reset();
    candidate_verified_ = false;
    state_ = UpdateState::checking;
    return true;
}

CandidateResult UpdateMachine::offer_candidate(const Version& version)
{
    if (!profile_.enabled) {
        return CandidateResult::disabled;
    }
    if (state_ != UpdateState::checking) {
        return CandidateResult::invalid_state;
    }
    if (!is_valid_version(version)) {
        return CandidateResult::invalid_version;
    }
    if (!channel_allows(profile_.channel, version)) {
        state_ = UpdateState::idle;
        return CandidateResult::channel_rejected;
    }
    if (compare_versions(version, profile_.current) <= 0) {
        state_ = UpdateState::idle;
        return CandidateResult::not_newer;
    }

    candidate_ = version;
    candidate_verified_ = false;
    state_ = UpdateState::consent_required;
    return CandidateResult::accepted;
}

VerificationResult UpdateMachine::verify_candidate(
    const VerificationPolicy& policy,
    const VerificationEvidence& evidence)
{
    if (state_ != UpdateState::consent_required || !candidate_) {
        return VerificationResult::invalid_state;
    }

    const VerificationResult result = verify_artifact(policy, evidence);
    if (result != VerificationResult::accepted) {
        state_ = UpdateState::failed;
        return result;
    }

    candidate_verified_ = true;
    if (profile_.install_opt_in) {
        state_ = UpdateState::authorized;
    }
    return VerificationResult::accepted;
}

bool UpdateMachine::grant_consent()
{
    if (state_ != UpdateState::consent_required || !candidate_
        || !candidate_verified_) {
        return false;
    }
    state_ = UpdateState::authorized;
    return true;
}

bool UpdateMachine::begin_install()
{
    if (state_ != UpdateState::authorized || !candidate_
        || !candidate_verified_) {
        return false;
    }
    state_ = UpdateState::installing;
    return true;
}

bool UpdateMachine::complete_install()
{
    if (state_ != UpdateState::installing || !candidate_) {
        return false;
    }

    previous_version_ = profile_.current;
    profile_.current = *candidate_;
    state_ = UpdateState::completed;
    return true;
}

bool UpdateMachine::fail_install()
{
    if (state_ != UpdateState::installing || !candidate_) {
        return false;
    }

    rollback_plan_ = RollbackPlan{*candidate_, profile_.current, true};
    state_ = UpdateState::rollback_required;
    return true;
}

bool UpdateMachine::request_rollback()
{
    if (state_ != UpdateState::completed || !previous_version_) {
        return false;
    }

    rollback_plan_ =
        RollbackPlan{profile_.current, *previous_version_, true};
    state_ = UpdateState::rollback_required;
    return true;
}

bool UpdateMachine::confirm_rollback(bool confirmed)
{
    if (state_ != UpdateState::rollback_required || !rollback_plan_
        || !confirmed) {
        return false;
    }

    profile_.current = rollback_plan_->to_version;
    state_ = UpdateState::rolled_back;
    return true;
}

}  // namespace lumen::autoupdate

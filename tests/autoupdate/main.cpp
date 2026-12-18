#include "lumen/autoupdate/autoupdate.hpp"

#include <iostream>
#include <string>

namespace {

int checks = 0;
int passed = 0;

#define CHECK(expression)                                                      \
    do {                                                                       \
        ++checks;                                                              \
        if (expression) {                                                      \
            ++passed;                                                          \
        } else {                                                               \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n";   \
        }                                                                      \
    } while (false)

using namespace lumen::autoupdate;

VerificationEvidence valid_evidence()
{
    VerificationEvidence evidence;
    evidence.signature_present = true;
    evidence.signature_valid = true;
    evidence.signer = "release-key";
    evidence.checksum_present = true;
    evidence.checksum_valid = true;
    return evidence;
}

}  // namespace

int main()
{
    const auto stable = parse_version("2.4.0");
    const auto beta_2 = parse_version("2.4.0-beta.2");
    const auto beta_10 = parse_version("2.4.0-beta.10");

    CHECK(stable.has_value());
    CHECK(beta_2.has_value());
    CHECK(beta_10.has_value());
    CHECK(!parse_version("02.4.0").has_value());
    CHECK(!parse_version("2.4.0-beta..2").has_value());
    CHECK(compare_versions(*stable, *beta_2) > 0);
    CHECK(compare_versions(*beta_2, *beta_10) < 0);
    CHECK(channel_allows(Channel::stable, *stable));
    CHECK(channel_allows(Channel::beta, *beta_2));
    CHECK(!channel_allows(Channel::beta, *parse_version("2.4.0-alpha")));
    CHECK(channel_allows(Channel::nightly, *parse_version("2.4.0-alpha")));

    Profile profile;
    profile.enabled = true;
    profile.install_opt_in = false;
    profile.channel = Channel::beta;
    profile.current = *parse_version("1.2.3");
    const std::string encoded = encode_profile(profile);
    const auto decoded = decode_profile(encoded);
    CHECK(decoded.has_value());
    CHECK(*decoded == profile);
    CHECK(!decode_profile(encoded + "extra=1\n").has_value());
    CHECK(!decode_profile("lumen-autoupdate-profile-v1\n").has_value());

    VerificationPolicy policy;
    policy.trusted_signers.push_back("release-key");
    VerificationEvidence evidence = valid_evidence();
    CHECK(verify_artifact(policy, evidence) == VerificationResult::accepted);
    evidence.signature_valid = false;
    CHECK(verify_artifact(policy, evidence)
          == VerificationResult::signature_invalid);
    evidence = valid_evidence();
    evidence.signer = "unknown-key";
    CHECK(verify_artifact(policy, evidence)
          == VerificationResult::signer_untrusted);
    evidence = valid_evidence();
    evidence.checksum_valid = false;
    CHECK(verify_artifact(policy, evidence)
          == VerificationResult::checksum_invalid);

    UpdateMachine machine(profile);
    CHECK(machine.state() == UpdateState::idle);
    CHECK(machine.begin_check());
    const Version candidate = *parse_version("1.3.0-beta.1");
    CHECK(machine.offer_candidate(candidate) == CandidateResult::accepted);
    CHECK(machine.state() == UpdateState::consent_required);
    CHECK(!machine.begin_install());
    evidence = valid_evidence();
    CHECK(machine.verify_candidate(policy, evidence)
          == VerificationResult::accepted);
    CHECK(machine.state() == UpdateState::consent_required);
    CHECK(machine.grant_consent());
    CHECK(machine.begin_install());
    CHECK(machine.complete_install());
    CHECK(machine.profile().current == candidate);
    CHECK(machine.request_rollback());
    CHECK(machine.rollback_plan().has_value());
    CHECK(machine.rollback_plan()->to_version == profile.current);
    CHECK(!machine.confirm_rollback(false));
    CHECK(machine.confirm_rollback(true));
    CHECK(machine.profile().current == profile.current);
    CHECK(machine.state() == UpdateState::rolled_back);

    Profile opted_in = profile;
    opted_in.install_opt_in = true;
    UpdateMachine automatic_machine(opted_in);
    CHECK(automatic_machine.begin_check());
    CHECK(automatic_machine.offer_candidate(candidate)
          == CandidateResult::accepted);
    CHECK(automatic_machine.verify_candidate(policy, valid_evidence())
          == VerificationResult::accepted);
    CHECK(automatic_machine.state() == UpdateState::authorized);

    Profile disabled = profile;
    disabled.enabled = false;
    UpdateMachine disabled_machine(disabled);
    CHECK(disabled_machine.state() == UpdateState::disabled);
    CHECK(!disabled_machine.begin_check());

    std::cout << "CHECK PASS " << passed << "/" << checks << "\n";
    return passed == checks ? 0 : 1;
}

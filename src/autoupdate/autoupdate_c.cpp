#include "lumen/autoupdate/autoupdate_c.h"
#include "lumen/autoupdate/autoupdate.hpp"
int lumen_autoupdate_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::autoupdate;
    Profile profile; profile.enabled = true; profile.install_opt_in = false;
    profile.channel = Channel::beta; profile.current = *parse_version("1.2.3");
    VerificationPolicy policy; policy.trusted_signers.push_back("release-key");
    VerificationEvidence evidence; evidence.signature_present = true;
    evidence.signature_valid = true; evidence.signer = "release-key";
    evidence.checksum_present = true; evidence.checksum_valid = true;
    UpdateMachine machine(profile);
    machine.begin_check();
    auto candidate = *parse_version("1.3.0-beta.1");
    bool accepted = machine.offer_candidate(candidate) == CandidateResult::accepted;
    bool verified = machine.verify_candidate(policy, evidence) == VerificationResult::accepted;
    bool consent = machine.grant_consent();
    bool installed = machine.begin_install() && machine.complete_install();
    bool rollback = machine.request_rollback() && machine.confirm_rollback(true);
    auto encoded = encode_profile(profile);
    auto decoded = decode_profile(encoded);
    out[0]=accepted?1.0:0.0; out[1]=verified?1.0:0.0; out[2]=consent?1.0:0.0;
    out[3]=installed?1.0:0.0; out[4]=rollback?1.0:0.0;
    out[5]=static_cast<double>(encoded.size());
    out[6]=decoded.has_value() && *decoded==profile?1.0:0.0;
    return 7;
}

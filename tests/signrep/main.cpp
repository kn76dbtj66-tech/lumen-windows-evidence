#include "lumen/signrep/signrep.hpp"

#include <cstdint>
#include <iostream>
#include <string>

using namespace lumen::signrep;

int main() {
    int total = 0;
    int passed = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++total;                                                              \
        if (expression) {                                                     \
            ++passed;                                                         \
        } else {                                                              \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n";   \
        }                                                                     \
    } while (false)

    Certificate certificate{
        std::string(64U, 'A'),
        "lumen.publisher",
        CertificateStatus::Draft,
        100U,
        1'000'000U,
        true};

    CHECK(is_valid(certificate));
    CHECK(apply_event(certificate, CertificateEvent::Submit, 100U));
    CHECK(apply_event(certificate, CertificateEvent::Approve, 100U));
    CHECK(certificate.status == CertificateStatus::Active);

    const Certificate active_certificate = certificate;
    CHECK(refresh_certificate(certificate, 999'000U, 1U));
    CHECK(certificate.status == CertificateStatus::Expiring);
    CHECK(apply_event(certificate, CertificateEvent::Revoke, 999'000U));
    CHECK(certificate.status == CertificateStatus::Revoked);

    Certificate expired = active_certificate;
    CHECK(refresh_certificate(expired, 1'000'000U, 30U));
    CHECK(expired.status == CertificateStatus::Expired);

    Certificate no_key = active_certificate;
    no_key.status = CertificateStatus::Draft;
    no_key.private_key_available = false;
    CHECK(apply_event(no_key, CertificateEvent::Submit, 100U));
    CHECK(!apply_event(no_key, CertificateEvent::Approve, 100U));

    TimestampPolicy required{
        TimestampMode::Required,
        3'600U,
        60U};
    CHECK(timestamp_is_acceptable(required, true, 9'000U, 10'000U));
    CHECK(!timestamp_is_acceptable(required, false, 0U, 10'000U));
    CHECK(!timestamp_is_acceptable(required, true, 1U, 10'000U));
    CHECK(timestamp_is_acceptable(required, true, 10'030U, 10'000U));
    CHECK(!timestamp_is_acceptable(required, true, 10'061U, 10'000U));

    TimestampPolicy optional{
        TimestampMode::Optional,
        3'600U,
        60U};
    CHECK(timestamp_is_acceptable(optional, false, 0U, 10'000U));

    TimestampPolicy forbidden{
        TimestampMode::Forbidden,
        0U,
        0U};
    CHECK(timestamp_is_acceptable(forbidden, false, 0U, 10'000U));
    CHECK(!timestamp_is_acceptable(forbidden, true, 10'000U, 10'000U));

    SigningPipeline pipeline;
    CHECK(!complete_step(pipeline, PipelineStep::CertificateChecked));
    CHECK(complete_step(pipeline, PipelineStep::ArtifactReviewed));
    CHECK(complete_step(pipeline, PipelineStep::CertificateChecked));
    CHECK(complete_step(pipeline, PipelineStep::SignaturePrepared));
    CHECK(!record_timestamp_decision(
        pipeline,
        required,
        false,
        0U,
        10'000U));
    CHECK(record_timestamp_decision(
        pipeline,
        required,
        true,
        9'000U,
        10'000U));
    CHECK(complete_step(pipeline, PipelineStep::SignatureVerified));
    CHECK(complete_step(pipeline, PipelineStep::PackageReviewed));
    CHECK(pipeline_complete(pipeline));
    CHECK(!complete_step(pipeline, PipelineStep::PackageReviewed));

    Reputation reputation;
    CHECK(reputation_tier(reputation) == ReputationTier::Unknown);
    CHECK(recommended_rollout_percent(reputation) == 0U);
    CHECK(record_clean_downloads(reputation, 1U) == false);
    CHECK(record_release(reputation));
    CHECK(recommended_rollout_percent(reputation) == 5U);
    CHECK(record_clean_downloads(reputation, 100U));
    CHECK(reputation_tier(reputation) == ReputationTier::Building);
    CHECK(recommended_rollout_percent(reputation) == 10U);
    CHECK(record_clean_downloads(reputation, 900U));
    CHECK(reputation_tier(reputation) == ReputationTier::Growing);
    CHECK(recommended_rollout_percent(reputation) == 25U);
    CHECK(record_clean_downloads(reputation, 9'000U));
    CHECK(reputation_tier(reputation) == ReputationTier::Established);
    CHECK(recommended_rollout_percent(reputation) == 50U);
    CHECK(record_clean_downloads(reputation, 40'000U));
    CHECK(recommended_rollout_percent(reputation) == 100U);
    CHECK(record_warning(reputation));
    CHECK(recommended_rollout_percent(reputation) == 5U);

    State state{
        active_certificate,
        required,
        pipeline,
        reputation};
    CHECK(is_valid(state));

    const auto encoded = encode(state);
    CHECK(encoded.has_value());
    CHECK(encoded.has_value() && encode(state) == encoded);

    const auto decoded = encoded.has_value()
        ? decode(*encoded)
        : std::optional<State>{};
    CHECK(decoded.has_value());
    CHECK(decoded.has_value() && *decoded == state);

    if (encoded.has_value()) {
        std::string malformed = *encoded;
        malformed[0] = 'X';
        CHECK(!decode(malformed).has_value());
    } else {
        CHECK(false);
    }

    State invalid_state = state;
    invalid_state.certificate.fingerprint_sha256.clear();
    CHECK(!encode(invalid_state).has_value());

#undef CHECK

    if (passed == total) {
        std::cout << "CHECK PASS " << passed << "/" << total << "\n";
    } else {
        std::cout << "CHECK FAIL " << passed << "/" << total << "\n";
    }
    return passed == total ? 0 : 1;
}

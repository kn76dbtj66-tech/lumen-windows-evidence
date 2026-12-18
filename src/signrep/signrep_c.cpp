#include "lumen/signrep/signrep_c.h"
#include "lumen/signrep/signrep.hpp"
int lumen_signrep_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::signrep;
    State state;
    state.certificate.fingerprint_sha256 = std::string(64, 'a');
    state.certificate.publisher_id = "lumen";
    state.certificate.not_before_utc = 1000;
    state.certificate.not_after_utc = 2000000000ULL;
    state.certificate.private_key_available = true;
    (void)apply_event(state.certificate, CertificateEvent::Submit, 2000);
    (void)apply_event(state.certificate, CertificateEvent::Approve, 3000);
    (void)complete_step(state.pipeline, PipelineStep::ArtifactReviewed);
    (void)complete_step(state.pipeline, PipelineStep::CertificateChecked);
    (void)complete_step(state.pipeline, PipelineStep::SignaturePrepared);
    (void)record_timestamp_decision(state.pipeline, state.timestamp_policy, true, 4000, 4000);
    (void)complete_step(state.pipeline, PipelineStep::SignatureVerified);
    (void)complete_step(state.pipeline, PipelineStep::PackageReviewed);
    (void)record_release(state.reputation);
    (void)record_clean_downloads(state.reputation, 5000);
    auto encoded = encode(state);
    auto decoded = encoded ? decode(*encoded) : std::nullopt;
    out[0] = static_cast<double>(static_cast<int>(state.certificate.status));
    out[1] = pipeline_complete(state.pipeline) ? 1.0 : 0.0;
    out[2] = static_cast<double>(static_cast<int>(reputation_tier(state.reputation)));
    out[3] = recommended_rollout_percent(state.reputation);
    out[4] = static_cast<double>(state.reputation.clean_downloads);
    out[5] = encoded ? static_cast<double>(encoded->size()) : 0;
    out[6] = (decoded && *decoded == state) ? 1.0 : 0.0;
    return 7;
}

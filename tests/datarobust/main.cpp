#include "lumen/datarobust/datarobust.hpp"

#include <iostream>
#include <string>
#include <vector>

using namespace lumen::datarobust;

namespace {

std::size_t checks = 0;
std::size_t failures = 0;

#define CHECK(expression)                                                   \
    do {                                                                    \
        ++checks;                                                           \
        if (!(expression)) {                                                \
            ++failures;                                                     \
            std::cerr << "CHECK FAIL " << checks << ": " #expression "\n"; \
        }                                                                   \
    } while (false)

Example verified_example(
    std::string id,
    std::string content,
    Split split,
    bool label) {
    Example example;
    example.id = std::move(id);
    example.content = std::move(content);
    example.split = split;
    example.label = label;
    example.provenance.status = ProvenanceStatus::verified;
    example.provenance.source = "local test fixture";
    example.provenance.content_digest = fingerprint(example.content);
    return example;
}

} // namespace

int main() {
    ModelProfile profile;
    profile.bias = -0.25;
    profile.weights = {{"bright", 1.0}, {"dark", -1.0}};

    const Prediction bright = predict(profile, "BRIGHT light!");
    CHECK(bright.valid);
    CHECK(bright.label);
    CHECK(bright.score == 0.75);

    const std::string encoded = encode_profile(profile);
    const DecodeResult decoded = decode_profile(encoded);
    CHECK(static_cast<bool>(decoded));
    CHECK(decoded.profile->weights == profile.weights);
    CHECK(decoded.profile->bias == profile.bias);

    ModelProfile fallback;
    fallback.bias = 0.5;
    fallback.weights = {{"safe", 2.0}};
    std::string corrupt = encoded;
    corrupt[corrupt.size() - 2] = corrupt[corrupt.size() - 2] == '0' ? '1' : '0';
    const RecoveryResult recovered = recover_profile(corrupt, fallback);
    CHECK(recovered.used_fallback);
    CHECK(recovered.profile.weights == fallback.weights);
    CHECK(!recovered.reason.empty());

    Example unverified;
    unverified.id = "unknown";
    unverified.content = "bright";
    unverified.provenance.source = "claimed local source";
    unverified.provenance.content_digest = fingerprint(unverified.content);
    CHECK(!validate_provenance(unverified).eligible);
    CHECK(validate_provenance(unverified).reason == "provenance is UNVERIFIED");

    Example train = verified_example("train-1", "bright", Split::train, true);
    Example validation =
        verified_example("validation-1", "bright", Split::validation, true);
    const std::vector<Example> leaking_dataset = {train, validation};
    const DatasetAudit leaking = audit_dataset(leaking_dataset);
    CHECK(!leaking.leakage_free());
    CHECK(leaking.training_allowed() == false);
    CHECK(training_examples(leaking_dataset).empty());

    Example clean_train =
        verified_example("train-clean", "bright", Split::train, true);
    Example clean_validation =
        verified_example("validation-clean", "dark", Split::validation, false);
    Example blocked_validation = unverified;
    blocked_validation.content = "unverified unique content";
    blocked_validation.provenance.content_digest =
        fingerprint(blocked_validation.content);
    blocked_validation.split = Split::validation;
    const std::vector<Example> clean_dataset = {
        clean_train, clean_validation, blocked_validation};
    const DatasetAudit clean_audit = audit_dataset(clean_dataset);
    CHECK(clean_audit.leakage_free());
    CHECK(clean_audit.eligible_training == 1);
    CHECK(clean_audit.blocked_records == 1);
    CHECK(training_examples(clean_dataset).size() == 1);

    const Evaluation evaluation =
        evaluate(profile, clean_dataset, Split::validation);
    CHECK(!evaluation.blocked_by_guard);
    CHECK(evaluation.considered == 2);
    CHECK(evaluation.evaluated == 1);
    CHECK(evaluation.blocked_records == 1);
    CHECK(evaluation.accuracy == 1.0);

    const MutationReport first = run_mutation_sweep(profile, "bright", 32);
    const MutationReport second = run_mutation_sweep(profile, "bright", 32);
    CHECK(first.valid);
    CHECK(first.cases > 1);
    CHECK(first.cases == second.cases);
    CHECK(first.label_changes == second.label_changes);
    CHECK(first.minimum_score == second.minimum_score);
    CHECK(first.maximum_score == second.maximum_score);
    CHECK(first.label_changes > 0);
    CHECK(!first.robust());

    std::cout << "CHECK PASS " << checks - failures << "/" << checks << '\n';
    return failures == 0 ? 0 : 1;
}

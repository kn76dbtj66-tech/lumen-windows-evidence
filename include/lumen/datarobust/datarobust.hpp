#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::datarobust {

enum class Split { train, validation, test };
enum class ProvenanceStatus { unverified, verified };

struct Provenance {
    ProvenanceStatus status = ProvenanceStatus::unverified;
    std::string source;
    std::string content_digest;
};

struct Example {
    std::string id;
    std::string content;
    Split split = Split::train;
    bool label = false;
    Provenance provenance;
};

struct ProvenanceCheck {
    bool eligible = false;
    std::string reason;
};

std::string fingerprint(std::string_view content);
ProvenanceCheck validate_provenance(const Example& example);

struct LeakageFinding {
    std::string key;
    Split first_split = Split::train;
    Split second_split = Split::train;
    bool content_match = false;
};

struct AuditEntry {
    std::string id;
    std::string reason;
};

struct DatasetAudit {
    std::size_t total = 0;
    std::size_t provenance_eligible = 0;
    std::size_t eligible_training = 0;
    std::size_t blocked_records = 0;
    std::vector<AuditEntry> blocked;
    std::vector<LeakageFinding> leakage;

    bool leakage_free() const noexcept { return leakage.empty(); }
    bool training_allowed() const noexcept {
        return leakage_free() && eligible_training > 0;
    }
};

DatasetAudit audit_dataset(std::span<const Example> examples);
std::vector<Example> training_examples(std::span<const Example> examples);

struct ModelProfile {
    unsigned schema_version = 1;
    double bias = 0.0;
    double threshold = 0.0;
    std::map<std::string, double> weights;
};

bool valid_profile(const ModelProfile& profile);
std::string encode_profile(const ModelProfile& profile);

struct DecodeResult {
    std::optional<ModelProfile> profile;
    std::string error;

    explicit operator bool() const noexcept { return profile.has_value(); }
};

DecodeResult decode_profile(std::string_view encoded);

struct RecoveryResult {
    ModelProfile profile;
    bool used_fallback = false;
    std::string reason;
};

RecoveryResult recover_profile(
    std::string_view encoded,
    const ModelProfile& fallback = ModelProfile{});

struct Prediction {
    bool valid = false;
    bool label = false;
    double score = 0.0;
};

Prediction predict(const ModelProfile& profile, std::string_view content);

struct Evaluation {
    bool blocked_by_guard = false;
    std::string reason;
    std::size_t considered = 0;
    std::size_t evaluated = 0;
    std::size_t blocked_records = 0;
    std::size_t correct = 0;
    double accuracy = 0.0;
};

Evaluation evaluate(
    const ModelProfile& profile,
    std::span<const Example> examples,
    Split split);

struct MutationReport {
    bool valid = false;
    std::size_t cases = 0;
    std::size_t label_changes = 0;
    bool baseline_label = false;
    double baseline_score = 0.0;
    double minimum_score = 0.0;
    double maximum_score = 0.0;

    bool robust() const noexcept {
        return valid && label_changes == 0;
    }
};

// max_cases includes the baseline case and is capped at 256.
MutationReport run_mutation_sweep(
    const ModelProfile& profile,
    std::string_view content,
    std::size_t max_cases = 64);

} // namespace lumen::datarobust

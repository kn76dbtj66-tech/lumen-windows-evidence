#pragma once
// LUMEN Teach AI — model registry, versioned lifecycle, A/B harness.
//
// Lifecycle (state machine, enforced):
//   Draft -> Training -> Evaluated -> Approved -> Active
//   Draft/Training/Evaluated -> Rejected
//   Active -> Approved (superseded by a newer activation, kept for rollback)
//   Approved/Active -> Retired
//   Rollback: re-activate a previously Approved version; the version it
//   replaces returns to Approved and the event is logged.
// Approved/Active weights are immutable: editing requires a new draft.
// Approval is gated on held-out metrics (see ApprovalGate); overriding a
// failed gate requires a written reason and is flagged in the log.
// Demo mode only — "Active" means "used to rank virtual suggestions".
#include "lumen/teach/teach.hpp"

namespace lumen::teach {

enum class VersionState {
    Draft, Training, Evaluated, Approved, Active, Retired, Rejected
};
const char* toString(VersionState s);
std::optional<VersionState> versionStateFromString(const std::string& s);

struct ApprovalGate {
    std::size_t minHeldOutExamples = 30;
    double minPairwiseAccuracy = 0.55;
    double maxEce = 0.15;
    double maxSafetyViolationRate = 0.0;
    bool requireBeatsPrior = true;  // held-out accuracy must beat the prior
};

struct ModelVersion {
    std::string id;            // e.g. "festival-pulse/v3"
    std::string profileId;
    int version = 0;
    VersionState state = VersionState::Draft;
    AdapterWeights weights;
    std::string parentId;              // version this draft derived from
    std::string datasetHash;           // snapshot the training used
    std::string trainConfigSummary;
    std::optional<EvalMetrics> heldOutMetrics;
    std::optional<EvalMetrics> priorMetrics;
    std::string createdBy;
    std::int64_t createdAt = 0;
    std::int64_t updatedAt = 0;
    std::string changelog;
    std::string approvedBy;
    std::string approvalReason;
    bool approvalOverride = false;
    std::string checksum;  // weights checksum, verified on load/activate

    std::string toJson() const;
    static std::optional<ModelVersion> fromJson(const std::string& json,
                                                std::string* error = nullptr);
};

struct GateResult {
    bool passed = false;
    std::vector<std::string> failures;
};

class ModelRegistry {
public:
    explicit ModelRegistry(ExplainLog* log = nullptr) : log_(log) {}

    // Create the next draft version for a profile (v1, v2, ...).
    std::optional<ModelVersion> createDraft(const std::string& profileId,
                                            const AdapterWeights& initial,
                                            std::string createdBy,
                                            std::int64_t now,
                                            std::string changelog = {},
                                            std::string parentId = {});
    bool markTraining(const std::string& id, std::int64_t now,
                      std::string* error = nullptr);
    // Attach trained weights + held-out metrics: Training -> Evaluated.
    // (Also allowed directly from Draft for imported artifacts.)
    bool completeTraining(const std::string& id, AdapterWeights weights,
                          EvalMetrics heldOut, EvalMetrics prior,
                          std::string datasetHash,
                          std::string trainConfigSummary, std::int64_t now,
                          std::string* error = nullptr);
    // Replace metrics after a fresh held-out evaluation (stays Evaluated;
    // re-evaluating an Approved version is refused — make a new draft).
    bool recordEvaluation(const std::string& id, EvalMetrics heldOut,
                          std::int64_t now, std::string* error = nullptr);
    // Draft/Training only. Approved weights are immutable.
    bool updateDraftWeights(const std::string& id, AdapterWeights weights,
                            std::int64_t now, std::string* error = nullptr);

    GateResult checkGate(const std::string& id,
                         const ApprovalGate& gate = {}) const;
    // Evaluated -> Approved. Fails the gate unless overrideReason non-empty.
    bool approve(const std::string& id, std::string approvedBy,
                 std::int64_t now, const ApprovalGate& gate = {},
                 std::string overrideReason = {},
                 std::string* error = nullptr);
    // Approved -> Active; previous Active (same profile) -> Approved.
    bool activate(const std::string& id, std::string actor, std::int64_t now,
                  std::string* error = nullptr);
    // Re-activate `targetId`, or the most recently superseded version of the
    // profile when targetId is empty. Returns the now-active version id.
    std::optional<std::string> rollback(const std::string& profileId,
                                        std::string actor, std::int64_t now,
                                        std::string targetId = {},
                                        std::string* error = nullptr);
    bool reject(const std::string& id, std::string actor, std::int64_t now,
                std::string reason, std::string* error = nullptr);
    bool retire(const std::string& id, std::string actor, std::int64_t now,
                std::string* error = nullptr);

    const ModelVersion* get(const std::string& id) const;
    const ModelVersion* active(const std::string& profileId) const;
    std::vector<ModelVersion> list(const std::string& profileId = {}) const;
    std::vector<std::string> activationHistory(const std::string& profileId) const;
    bool verifyChecksums(std::string* error = nullptr) const;

    std::string toJson() const;
    bool fromJson(const std::string& json, std::string* error = nullptr);

private:
    ModelVersion* find(const std::string& id);
    void logEvent(std::int64_t now, const std::string& actor,
                  const std::string& action, const std::string& subject,
                  const std::string& rationale, double confidence = -1);
    std::map<std::string, ModelVersion> versions_;
    std::map<std::string, std::vector<std::string>> history_;  // per profile
    ExplainLog* log_ = nullptr;
};

// ------------------------------------------------------------------- A/B
struct ABTrial {
    std::string sessionId;
    std::string assignedArm;   // "A" or "B" (sticky per session)
    int chosenArm = -1;        // 0 = A look chosen, 1 = B look, -1 = no choice
    double latencyMs = -1;
    std::string section;
    std::int64_t timestamp = 0;
    bool safetyViolation = false;  // chosen look broke the strobe cap
};

struct ABResults {
    std::size_t trials = 0, choices = 0, winsA = 0, winsB = 0;
    double winRateB = 0.0;
    double winRateBLo = 0.0, winRateBHi = 0.0;  // Wilson 95%
    double pValue = 1.0;         // two-sided sign test (normal approx.)
    double meanLatencyMsA = -1, meanLatencyMsB = -1;
    std::size_t safetyViolations = 0;
    // "insufficient_data" | "promote_b" | "keep_a" | "inconclusive" |
    // "stop_safety"
    std::string recommendation;
    std::string toJson() const;
};

// Blind, sticky A/B comparison of two adapter versions for one profile.
// Arm labels are hidden from the operator UI model (blindLabels()).
class ABExperiment {
public:
    ABExperiment(std::string id, std::string profileId, std::string versionA,
                 std::string versionB, double trafficToB = 0.5,
                 std::size_t minChoices = 30);

    const std::string& id() const { return id_; }
    // Deterministic sticky assignment: same session -> same arm, split by
    // trafficToB. Returns "A" or "B".
    std::string assign(const std::string& sessionId) const;
    std::pair<std::string, std::string> blindLabels() const {
        return {"Look 1", "Look 2"};
    }
    bool recordTrial(ABTrial trial, std::string* error = nullptr);
    const std::vector<ABTrial>& trials() const { return trials_; }
    ABResults results() const;
    // Offline replay: score both versions on held-out pairwise examples and
    // report how often each ranks the operator's choice first.
    struct ReplayResult {
        std::size_t pairs = 0;
        double accuracyA = 0, accuracyB = 0, agreement = 0;
    };
    static ReplayResult offlineReplay(const AdapterWeights& a,
                                      const AdapterWeights& b,
                                      const std::vector<PreferenceExample>& ex);
    std::string toJson() const;

private:
    std::string id_, profileId_, versionA_, versionB_;
    double trafficToB_;
    std::size_t minChoices_;
    std::vector<ABTrial> trials_;
};

}  // namespace lumen::teach

#pragma once
// LUMEN Teach AI / AI Studio — preference learning core.
//
// HONESTY / SAFETY: this module learns *operator taste* from approved
// scenes and explicit feedback, locally and offline. It never drives
// output: a learned score is a ranking signal for suggestions that must
// still pass the normal validated-intent + safety path (strobe caps,
// blackout, human override). Demo mode only; no physical DMX/network
// output exists behind this code. The shipped adapter artifact
// (ai/teach/models/) is trained ONLY on synthetic feedback from virtual
// operators (ai/teach/synthetic.py) — not on real shows or real people.
//
// Model: an interpretable linear preference adapter
//   score(scene, context) = bias
//     + sum_i w_i * (scene_i - 0.5)
//     + sum_j c_j * (context_j - 0.5)
//     + sum_i u_i * (scene_i - 0.5) * (energy - 0.5)
// Every term is attributable, which is what makes the explainability
// log (contribution breakdowns) exact rather than approximate.
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::teach {

inline constexpr int kSceneDim = 12;
inline constexpr int kContextDim = 6;

// Scene feature names, index-stable (persisted in JSON artifacts).
const std::array<const char*, kSceneDim>& sceneFeatureNames();
// Context feature names: energy, tension, tempo, chorus, breakdown, crowd.
const std::array<const char*, kContextDim>& contextFeatureNames();
int sceneFeatureIndex(const std::string& name);    // -1 if unknown
int contextFeatureIndex(const std::string& name);  // -1 if unknown

struct SceneFeatures {
    std::array<double, kSceneDim> v{};  // each in [0,1]
    double get(const std::string& name) const;
    void set(const std::string& name, double value);  // clamps; throws on bad name
    bool valid(std::string* error = nullptr) const;   // finite + in range
    SceneFeatures clamped() const;
    std::string toJson() const;
    static std::optional<SceneFeatures> fromJson(const std::string& json,
                                                 std::string* error = nullptr);
};

struct ShowContext {
    std::array<double, kContextDim> v{};  // each in [0,1]
    std::string section;                  // intro/verse/build/chorus/drop/...
    std::string genre;
    double energy() const { return v[0]; }
    bool valid(std::string* error = nullptr) const;
    std::string toJson() const;
    static std::optional<ShowContext> fromJson(const std::string& json,
                                               std::string* error = nullptr);
};

// ---------------------------------------------------------------- profiles
struct StyleConstraints {
    double maxStrobe = 0.8;       // learned ranking must not favour above this
    double minIntensity = 0.0;
    double maxIntensity = 1.0;
    double maxMovementSpeed = 1.0;
    bool allowBlackoutLooks = true;
};

struct StyleProfile {
    std::string id;
    std::string name;
    std::string author;        // pseudonym, never required to be a real name
    std::string description;
    std::vector<std::string> tags;
    // Prior taste: weight per scene feature (positive = prefers more of it)
    // and the target look the profile aims at (for diffs / previews).
    std::array<double, kSceneDim> weights{};
    std::array<double, kSceneDim> targets{};
    StyleConstraints constraints;
    int version = 1;
    std::string parentId;      // profile this was cloned/derived from
    std::int64_t createdAt = 0;   // logical clock supplied by caller
    std::int64_t updatedAt = 0;
    int feedbackCount = 0;        // examples attributed to this profile
    double confidence = 0.0;      // 0..1, grows with evaluated feedback

    bool valid(std::string* error = nullptr) const;
    // Constraint violations of a scene under this profile (empty = ok).
    std::vector<std::string> violations(const SceneFeatures& scene) const;
    std::string toJson() const;
    static std::optional<StyleProfile> fromJson(const std::string& json,
                                                std::string* error = nullptr);
};

struct ProfileDiff {
    std::vector<std::string> changedWeights;  // "saturation: 0.40 -> 0.90"
    double weightDistance = 0.0;              // L2 over weights
    double targetDistance = 0.0;
    bool constraintsDiffer = false;
};

class ProfileStore {
public:
    // Built-in original presets (Warm Theatre, Festival Pulse, ...).
    static std::vector<StyleProfile> builtinPresets();
    void loadBuiltins();

    bool add(StyleProfile profile, std::string* error = nullptr);  // unique id
    // Edit bumps version + updatedAt; id/parent/createdAt are immutable.
    bool update(const StyleProfile& profile, std::int64_t now,
                std::string* error = nullptr);
    bool remove(const std::string& id);
    const StyleProfile* get(const std::string& id) const;
    std::vector<StyleProfile> list() const;  // sorted by name
    // Case-insensitive search over name/description/tags/author.
    std::vector<StyleProfile> search(const std::string& query) const;
    std::vector<StyleProfile> byTag(const std::string& tag) const;
    // Clone under a new id (parentId recorded, version reset to 1).
    std::optional<StyleProfile> clone(const std::string& id, std::string newId,
                                      std::string newName, std::int64_t now) const;
    // Weighted blend of two profiles (t in [0,1] toward b). Constraints take
    // the stricter of the two (safety never loosens by merging).
    static std::optional<StyleProfile> merge(const StyleProfile& a,
                                             const StyleProfile& b, double t,
                                             std::string newId,
                                             std::string newName,
                                             std::int64_t now);
    static ProfileDiff diff(const StyleProfile& a, const StyleProfile& b);
    std::size_t size() const { return profiles_.size(); }

    std::string toJson() const;
    bool fromJson(const std::string& json, std::string* error = nullptr);

private:
    std::map<std::string, StyleProfile> profiles_;
};

// ---------------------------------------------------------------- feedback
enum class FeedbackSource {
    ApprovedScene,   // operator stored/fired this look and kept it
    RejectedScene,   // operator explicitly rejected a suggestion
    PairwiseChoice,  // A/B pick
    Rating,          // 0..1 star-style rating
    EditDelta,       // operator edited suggestion A into B (B preferred)
    Annotation,      // consensus label from the annotation queue
};
const char* toString(FeedbackSource s);
std::optional<FeedbackSource> feedbackSourceFromString(const std::string& s);

struct PreferenceExample {
    std::string id;
    std::string profileId;
    std::string operatorPseudonym;  // hashed/pseudonymous, local only
    std::string sessionId;          // group key: splits never share a session
    FeedbackSource source = FeedbackSource::ApprovedScene;
    ShowContext context;
    SceneFeatures sceneA;
    std::optional<SceneFeatures> sceneB;  // pairwise / edit-delta only
    int chosen = -1;    // 0 = A preferred, 1 = B preferred, -1 = n/a
    int labelA = -1;    // pointwise label for A: 1 approved, 0 rejected, -1 n/a
    double rating = -1; // 0..1 when source == Rating, else -1
    double weight = 1.0;          // sample weight (recency / trust)
    std::int64_t timestamp = 0;
    std::string provenanceId;     // dataset item / consent record id
    std::string note;

    bool isPairwise() const { return sceneB.has_value() && chosen >= 0; }
    bool isPointwise() const { return labelA >= 0 || rating >= 0; }
    bool valid(std::string* error = nullptr) const;
    std::string toJson() const;
    static std::optional<PreferenceExample> fromJson(const std::string& json,
                                                     std::string* error = nullptr);
};

// Collects feedback with dedup, undo, privacy erasure and stats. This is
// the Teach inbox: nothing here trains anything by itself.
class FeedbackCollector {
public:
    bool add(PreferenceExample ex, std::string* error = nullptr);  // dedup by id
    // Convenience constructors (ids supplied by caller for determinism).
    bool addApproved(std::string id, std::string profileId, ShowContext ctx,
                     SceneFeatures scene, std::string sessionId,
                     std::string provenanceId, std::int64_t now);
    bool addRejected(std::string id, std::string profileId, ShowContext ctx,
                     SceneFeatures scene, std::string sessionId,
                     std::string provenanceId, std::int64_t now);
    bool addPairwise(std::string id, std::string profileId, ShowContext ctx,
                     SceneFeatures a, SceneFeatures b, int chosen,
                     std::string sessionId, std::string provenanceId,
                     std::int64_t now);
    bool addRating(std::string id, std::string profileId, ShowContext ctx,
                   SceneFeatures scene, double rating, std::string sessionId,
                   std::string provenanceId, std::int64_t now);
    // Edit delta: strength scales with edit magnitude (tiny nudges are weak
    // evidence); identical before/after is rejected as no signal.
    bool addEditDelta(std::string id, std::string profileId, ShowContext ctx,
                      SceneFeatures before, SceneFeatures after,
                      std::string sessionId, std::string provenanceId,
                      std::int64_t now, std::string* error = nullptr);

    bool undoLast();                       // remove most recently added
    std::size_t eraseOperator(const std::string& pseudonym);  // privacy erasure
    std::size_t eraseSession(const std::string& sessionId);
    const std::vector<PreferenceExample>& examples() const { return examples_; }
    std::vector<PreferenceExample> forProfile(const std::string& profileId) const;
    struct Stats {
        std::size_t total = 0, pairwise = 0, pointwise = 0, approved = 0,
                    rejected = 0, sessions = 0, operators = 0;
        std::map<std::string, std::size_t> bySource;
        std::map<std::string, std::size_t> bySection;
    };
    Stats stats() const;
    // Content hash of the example set (order-independent): dataset snapshot id.
    std::string snapshotHash() const;
    std::string toJsonLines() const;
    bool fromJsonLines(const std::string& text, std::string* error = nullptr);

private:
    std::vector<PreferenceExample> examples_;
};

// ---------------------------------------------------------------- adapter
struct AdapterWeights {
    double bias = 0.0;
    std::array<double, kSceneDim> scene{};
    std::array<double, kContextDim> context{};
    std::array<double, kSceneDim> energyInteraction{};
    double temperature = 1.0;  // calibration, fitted on validation split

    double score(const SceneFeatures& s, const ShowContext& c) const;
    // Calibrated P(approve) for a single scene.
    double probability(const SceneFeatures& s, const ShowContext& c) const;
    // P(A preferred over B) under Bradley-Terry on the same score.
    double preferenceProbability(const SceneFeatures& a, const SceneFeatures& b,
                                 const ShowContext& c) const;
    double norm() const;
    std::string checksum() const;  // FNV-1a hex over canonical weights text
    std::string toJson() const;
    static std::optional<AdapterWeights> fromJson(const std::string& json,
                                                  std::string* error = nullptr);
    // Prior adapter implied by a style profile (pre-training baseline).
    static AdapterWeights fromProfile(const StyleProfile& profile);
};

struct Contribution {
    std::string feature;
    double value = 0.0;       // signed contribution to the score
    std::string direction;    // "raises" / "lowers"
};
struct Explanation {
    double score = 0.0;
    double probability = 0.0;
    std::vector<Contribution> contributions;  // sorted by |value| desc
    std::string summary;                      // human-readable, for UI/log
    std::vector<std::string> constraintWarnings;
};
Explanation explainScore(const AdapterWeights& w, const SceneFeatures& s,
                         const ShowContext& c,
                         const StyleProfile* profile = nullptr);
// Why A beats B (or not): per-feature score-difference contributions.
Explanation explainChoice(const AdapterWeights& w, const SceneFeatures& a,
                          const SceneFeatures& b, const ShowContext& c,
                          const StyleProfile* profile = nullptr);

// Constraint-aware ranking: candidates violating the profile (strobe cap
// etc.) are demoted below every eligible candidate regardless of learned
// score — taste never overrides a safety cap. Within each group, order is
// by score descending. This is the only ranking AI Studio should show.
struct RankedCandidate {
    std::size_t index = 0;
    double score = 0.0;
    double probability = 0.0;
    bool eligible = true;
    std::vector<std::string> violations;
};
std::vector<RankedCandidate> rankCandidates(
    const AdapterWeights& w, const std::vector<SceneFeatures>& candidates,
    const ShowContext& context, const StyleProfile& profile);

// ---------------------------------------------------------------- metrics
struct EvalMetrics {
    std::size_t n = 0;          // examples evaluated
    std::size_t nPairwise = 0;
    std::size_t nPointwise = 0;
    double pairwiseAccuracy = 0.0;   // fraction of pairs ranked correctly
    double pairwiseAccuracyLo = 0.0; // Wilson 95% interval
    double pairwiseAccuracyHi = 0.0;
    double auc = 0.5;                // pointwise approve/reject ranking
    double logLoss = 0.0;
    double brier = 0.0;
    double ece = 0.0;                // expected calibration error (10 bins)
    double approvalRateAtTop = 0.0;  // label rate in top-scored decile
    double safetyViolationRate = 0.0;  // preferred scene breaks strobe cap
    std::map<std::string, double> accuracyBySection;  // pairwise, per section
    std::string toJson() const;
};

// Held-out evaluation. `strobeCap` defines the safety-violation check.
EvalMetrics evaluate(const AdapterWeights& w,
                     const std::vector<PreferenceExample>& examples,
                     double strobeCap = 0.8);

// Ranking metrics over candidate sets with graded relevance (0..3).
struct CandidateSet {
    ShowContext context;
    std::vector<SceneFeatures> candidates;
    std::vector<double> relevance;
};
struct RankingMetrics {
    std::size_t sets = 0;
    double top1Accuracy = 0.0;  // argmax score == argmax relevance
    double mrr = 0.0;           // reciprocal rank of best candidate
    double ndcgAt3 = 0.0;
};
RankingMetrics evaluateRanking(const AdapterWeights& w,
                               const std::vector<CandidateSet>& sets);

// Wilson score interval for a binomial proportion.
std::pair<double, double> wilsonInterval(std::size_t successes, std::size_t n,
                                         double z = 1.959964);

// ---------------------------------------------------------------- training
struct TrainConfig {
    int epochs = 300;
    double learningRate = 0.5;
    double l2 = 1e-3;            // weight decay toward zero
    double priorStrength = 0.02; // pull toward the profile prior weights
    double validationFraction = 0.25;
    int earlyStopPatience = 40;  // epochs without val improvement
    std::uint64_t seed = 42;
    std::size_t minExamples = 20;
    bool fitTemperature = true;  // calibrate on validation split
};

struct TrainResult {
    bool ok = false;
    std::string error;
    AdapterWeights weights;
    EvalMetrics trainMetrics;
    EvalMetrics validationMetrics;   // held-out (group-disjoint sessions)
    EvalMetrics priorValidationMetrics;  // profile prior on the same split
    std::size_t trainSize = 0, validationSize = 0;
    std::size_t trainSessions = 0, validationSessions = 0;
    int epochsRun = 0;
    std::vector<double> lossHistory;
    std::string datasetHash;
    std::vector<std::string> warnings;
};

// Deterministic full-batch gradient descent on pairwise logistic
// (Bradley-Terry) + pointwise logistic losses. The split is by session
// group so the same show/session never appears on both sides; with a
// single session it falls back to a random split and warns (leakage risk).
TrainResult trainAdapter(const std::vector<PreferenceExample>& examples,
                         const StyleProfile& priorProfile,
                         const TrainConfig& config = {});

// Fit temperature (grid search minimising log-loss) on labelled examples.
double fitTemperature(const AdapterWeights& w,
                      const std::vector<PreferenceExample>& examples);

// ------------------------------------------------------- explainability log
struct ExplainEntry {
    std::uint64_t seq = 0;
    std::int64_t timestamp = 0;
    std::string actor;        // pseudonym or "system"
    std::string action;       // train/evaluate/approve/activate/rollback/...
    std::string subjectId;    // model version / profile / experiment id
    std::string rationale;
    double confidence = -1;   // -1 = n/a
    std::string detailJson;   // structured detail (metrics, contributions)
    std::string prevHash;
    std::string hash;
    std::string toJson() const;
};

// Append-only, hash-chained audit log. The chain is tamper-evident
// (FNV-1a, not cryptographic — it detects edits, it does not sign).
class ExplainLog {
public:
    ExplainEntry append(std::int64_t now, std::string actor, std::string action,
                        std::string subjectId, std::string rationale,
                        double confidence = -1, std::string detailJson = {});
    const std::vector<ExplainEntry>& entries() const { return entries_; }
    std::vector<ExplainEntry> query(const std::string& actionFilter,
                                    const std::string& subjectFilter) const;
    bool verifyChain(std::string* error = nullptr) const;
    std::string toJsonLines() const;
    bool fromJsonLines(const std::string& text, std::string* error = nullptr);

private:
    std::vector<ExplainEntry> entries_;
};

// Shared helpers (also used by registry/dataset translation units).
std::string fnv1aHex(const std::string& data);
std::uint64_t fnv1a(const std::string& data);
double sigmoid(double x);

}  // namespace lumen::teach

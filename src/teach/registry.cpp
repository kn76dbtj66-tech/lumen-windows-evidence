// LUMEN Teach AI — model registry lifecycle + A/B comparison harness.
#include "lumen/teach/registry.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "lumen/core/json.hpp"

namespace lumen::teach {
namespace {
using lumen::core::json::Value;
namespace json = lumen::core::json;
bool fail(std::string* error, const std::string& msg) {
    if (error) *error = msg;
    return false;
}
}  // namespace

const char* toString(VersionState s) {
    switch (s) {
        case VersionState::Draft: return "draft";
        case VersionState::Training: return "training";
        case VersionState::Evaluated: return "evaluated";
        case VersionState::Approved: return "approved";
        case VersionState::Active: return "active";
        case VersionState::Retired: return "retired";
        case VersionState::Rejected: return "rejected";
    }
    return "unknown";
}
std::optional<VersionState> versionStateFromString(const std::string& s) {
    for (auto v : {VersionState::Draft, VersionState::Training,
                   VersionState::Evaluated, VersionState::Approved,
                   VersionState::Active, VersionState::Retired,
                   VersionState::Rejected})
        if (s == toString(v)) return v;
    return std::nullopt;
}

std::string ModelVersion::toJson() const {
    Value o(Value::Object{});
    o.set("id", Value(id)); o.set("profile_id", Value(profileId));
    o.set("version", Value(version)); o.set("state", Value(toString(state)));
    o.set("weights", json::parse(weights.toJson()).value);
    o.set("parent_id", Value(parentId));
    o.set("dataset_hash", Value(datasetHash));
    o.set("train_config", Value(trainConfigSummary));
    if (heldOutMetrics)
        o.set("held_out_metrics", json::parse(heldOutMetrics->toJson()).value);
    if (priorMetrics)
        o.set("prior_metrics", json::parse(priorMetrics->toJson()).value);
    o.set("created_by", Value(createdBy));
    o.set("created_at", Value(static_cast<double>(createdAt)));
    o.set("updated_at", Value(static_cast<double>(updatedAt)));
    o.set("changelog", Value(changelog));
    o.set("approved_by", Value(approvedBy));
    o.set("approval_reason", Value(approvalReason));
    o.set("approval_override", Value(approvalOverride));
    o.set("checksum", Value(checksum));
    return o.dump();
}
namespace {
std::optional<EvalMetrics> metricsFromJson(const Value* v) {
    if (!v || !v->isObject()) return std::nullopt;
    EvalMetrics m;
    auto num = [&](const char* k) {
        const Value* x = v->find(k); return x ? x->asNumber() : 0.0;
    };
    m.n = static_cast<std::size_t>(num("n"));
    m.nPairwise = static_cast<std::size_t>(num("n_pairwise"));
    m.nPointwise = static_cast<std::size_t>(num("n_pointwise"));
    m.pairwiseAccuracy = num("pairwise_accuracy");
    m.pairwiseAccuracyLo = num("pairwise_accuracy_ci95_lo");
    m.pairwiseAccuracyHi = num("pairwise_accuracy_ci95_hi");
    m.auc = num("auc"); m.logLoss = num("log_loss"); m.brier = num("brier");
    m.ece = num("ece");
    m.approvalRateAtTop = num("approval_rate_at_top_decile");
    m.safetyViolationRate = num("safety_violation_rate");
    if (const Value* sec = v->find("accuracy_by_section"); sec && sec->isObject())
        for (auto& [k, val] : sec->asObject()) m.accuracyBySection[k] = val.asNumber();
    return m;
}
}  // namespace
std::optional<ModelVersion> ModelVersion::fromJson(const std::string& text,
                                                   std::string* error) {
    auto parsed = json::parse(text);
    if (!parsed.ok || !parsed.value.isObject()) {
        if (error) *error = "model version JSON parse failed: " + parsed.error;
        return std::nullopt;
    }
    const Value& o = parsed.value;
    ModelVersion mv;
    auto str = [&](const char* k) {
        const Value* v = o.find(k); return v ? v->asString() : std::string{};
    };
    mv.id = str("id"); mv.profileId = str("profile_id");
    mv.parentId = str("parent_id"); mv.datasetHash = str("dataset_hash");
    mv.trainConfigSummary = str("train_config");
    mv.createdBy = str("created_by"); mv.changelog = str("changelog");
    mv.approvedBy = str("approved_by"); mv.approvalReason = str("approval_reason");
    mv.checksum = str("checksum");
    if (const Value* v = o.find("version")) mv.version = v->asInt();
    if (const Value* v = o.find("created_at")) mv.createdAt = static_cast<std::int64_t>(v->asNumber());
    if (const Value* v = o.find("updated_at")) mv.updatedAt = static_cast<std::int64_t>(v->asNumber());
    if (const Value* v = o.find("approval_override")) mv.approvalOverride = v->asBool();
    auto state = versionStateFromString(str("state"));
    if (!state) { if (error) *error = "unknown version state"; return std::nullopt; }
    mv.state = *state;
    const Value* w = o.find("weights");
    if (!w) { if (error) *error = "model version missing weights"; return std::nullopt; }
    auto weights = AdapterWeights::fromJson(w->dump(), error);
    if (!weights) return std::nullopt;
    mv.weights = *weights;
    mv.heldOutMetrics = metricsFromJson(o.find("held_out_metrics"));
    mv.priorMetrics = metricsFromJson(o.find("prior_metrics"));
    if (mv.id.empty() || mv.profileId.empty()) {
        if (error) *error = "model version missing id/profile_id";
        return std::nullopt;
    }
    if (!mv.checksum.empty() && mv.checksum != mv.weights.checksum()) {
        if (error) *error = "model version checksum mismatch (tampered weights?)";
        return std::nullopt;
    }
    return mv;
}

ModelVersion* ModelRegistry::find(const std::string& id) {
    auto it = versions_.find(id);
    return it == versions_.end() ? nullptr : &it->second;
}
void ModelRegistry::logEvent(std::int64_t now, const std::string& actor,
                             const std::string& action, const std::string& subject,
                             const std::string& rationale, double confidence) {
    if (log_) log_->append(now, actor, action, subject, rationale, confidence);
}

std::optional<ModelVersion> ModelRegistry::createDraft(
    const std::string& profileId, const AdapterWeights& initial,
    std::string createdBy, std::int64_t now, std::string changelog,
    std::string parentId) {
    if (profileId.empty()) return std::nullopt;
    int next = 1;
    for (auto& [id, mv] : versions_)
        if (mv.profileId == profileId) next = std::max(next, mv.version + 1);
    ModelVersion mv;
    mv.profileId = profileId;
    mv.version = next;
    mv.id = profileId + "/v" + std::to_string(next);
    mv.state = VersionState::Draft;
    mv.weights = initial;
    mv.checksum = initial.checksum();
    mv.parentId = std::move(parentId);
    mv.createdBy = createdBy;
    mv.createdAt = mv.updatedAt = now;
    mv.changelog = std::move(changelog);
    versions_.emplace(mv.id, mv);
    logEvent(now, createdBy, "create_draft", mv.id,
             mv.changelog.empty() ? "draft created" : mv.changelog);
    return mv;
}
bool ModelRegistry::markTraining(const std::string& id, std::int64_t now,
                                 std::string* error) {
    ModelVersion* mv = find(id);
    if (!mv) return fail(error, "unknown version: " + id);
    if (mv->state != VersionState::Draft)
        return fail(error, "only a draft can enter training (state=" +
                           std::string(toString(mv->state)) + ")");
    mv->state = VersionState::Training;
    mv->updatedAt = now;
    logEvent(now, mv->createdBy, "train_start", id, "training started");
    return true;
}
bool ModelRegistry::completeTraining(const std::string& id, AdapterWeights weights,
                                     EvalMetrics heldOut, EvalMetrics prior,
                                     std::string datasetHash,
                                     std::string trainConfigSummary,
                                     std::int64_t now, std::string* error) {
    ModelVersion* mv = find(id);
    if (!mv) return fail(error, "unknown version: " + id);
    if (mv->state != VersionState::Training && mv->state != VersionState::Draft)
        return fail(error, "completeTraining requires draft/training state");
    mv->weights = weights;
    mv->checksum = weights.checksum();
    mv->heldOutMetrics = heldOut;
    mv->priorMetrics = prior;
    mv->datasetHash = std::move(datasetHash);
    mv->trainConfigSummary = std::move(trainConfigSummary);
    mv->state = VersionState::Evaluated;
    mv->updatedAt = now;
    if (log_)
        log_->append(now, mv->createdBy, "evaluate", id,
                     "held-out evaluation attached", heldOut.pairwiseAccuracy,
                     heldOut.toJson());
    return true;
}
bool ModelRegistry::recordEvaluation(const std::string& id, EvalMetrics heldOut,
                                     std::int64_t now, std::string* error) {
    ModelVersion* mv = find(id);
    if (!mv) return fail(error, "unknown version: " + id);
    if (mv->state != VersionState::Evaluated)
        return fail(error, "re-evaluation only before approval; "
                           "approved versions are immutable, create a new draft");
    mv->heldOutMetrics = heldOut;
    mv->updatedAt = now;
    if (log_)
        log_->append(now, mv->createdBy, "evaluate", id,
                     "held-out evaluation refreshed", heldOut.pairwiseAccuracy,
                     heldOut.toJson());
    return true;
}
bool ModelRegistry::updateDraftWeights(const std::string& id,
                                       AdapterWeights weights, std::int64_t now,
                                       std::string* error) {
    ModelVersion* mv = find(id);
    if (!mv) return fail(error, "unknown version: " + id);
    if (mv->state != VersionState::Draft && mv->state != VersionState::Training)
        return fail(error, "weights are immutable once evaluated/approved; "
                           "create a new draft");
    mv->weights = weights;
    mv->checksum = weights.checksum();
    mv->updatedAt = now;
    return true;
}
GateResult ModelRegistry::checkGate(const std::string& id,
                                    const ApprovalGate& gate) const {
    GateResult r;
    auto it = versions_.find(id);
    if (it == versions_.end()) { r.failures.push_back("unknown version"); return r; }
    const ModelVersion& mv = it->second;
    if (!mv.heldOutMetrics) {
        r.failures.push_back("no held-out metrics attached");
        return r;
    }
    const EvalMetrics& m = *mv.heldOutMetrics;
    char buf[192];
    if (m.n < gate.minHeldOutExamples) {
        std::snprintf(buf, sizeof buf, "held-out n=%zu < required %zu", m.n,
                      gate.minHeldOutExamples);
        r.failures.emplace_back(buf);
    }
    if (m.nPairwise > 0 && m.pairwiseAccuracy < gate.minPairwiseAccuracy) {
        std::snprintf(buf, sizeof buf, "pairwise accuracy %.3f < %.3f",
                      m.pairwiseAccuracy, gate.minPairwiseAccuracy);
        r.failures.emplace_back(buf);
    }
    if (m.nPointwise > 0 && m.ece > gate.maxEce) {
        std::snprintf(buf, sizeof buf, "calibration ECE %.3f > %.3f", m.ece,
                      gate.maxEce);
        r.failures.emplace_back(buf);
    }
    if (m.safetyViolationRate > gate.maxSafetyViolationRate) {
        std::snprintf(buf, sizeof buf, "safety violation rate %.3f > %.3f",
                      m.safetyViolationRate, gate.maxSafetyViolationRate);
        r.failures.emplace_back(buf);
    }
    if (gate.requireBeatsPrior && mv.priorMetrics &&
        mv.priorMetrics->nPairwise > 0 && m.nPairwise > 0 &&
        m.pairwiseAccuracy < mv.priorMetrics->pairwiseAccuracy)
        r.failures.push_back("does not beat profile prior on held-out pairs");
    r.passed = r.failures.empty();
    return r;
}
bool ModelRegistry::approve(const std::string& id, std::string approvedBy,
                            std::int64_t now, const ApprovalGate& gate,
                            std::string overrideReason, std::string* error) {
    ModelVersion* mv = find(id);
    if (!mv) return fail(error, "unknown version: " + id);
    if (mv->state != VersionState::Evaluated)
        return fail(error, "only an evaluated version can be approved (state=" +
                           std::string(toString(mv->state)) + ")");
    GateResult g = checkGate(id, gate);
    if (!g.passed && overrideReason.empty()) {
        std::string msg = "approval gate failed:";
        for (auto& f : g.failures) msg += " " + f + ";";
        msg += " (override requires a written reason)";
        return fail(error, msg);
    }
    mv->state = VersionState::Approved;
    mv->approvedBy = approvedBy;
    mv->approvalOverride = !g.passed;
    mv->approvalReason = overrideReason;
    mv->updatedAt = now;
    double conf = mv->heldOutMetrics ? mv->heldOutMetrics->pairwiseAccuracy : -1;
    logEvent(now, approvedBy, "approve", id,
             g.passed ? "approval gate passed"
                      : "gate OVERRIDDEN: " + overrideReason, conf);
    return true;
}
bool ModelRegistry::activate(const std::string& id, std::string actor,
                             std::int64_t now, std::string* error) {
    ModelVersion* mv = find(id);
    if (!mv) return fail(error, "unknown version: " + id);
    if (mv->state != VersionState::Approved)
        return fail(error, "only an approved version can be activated (state=" +
                           std::string(toString(mv->state)) + ")");
    if (mv->checksum != mv->weights.checksum())
        return fail(error, "checksum mismatch; refusing to activate");
    for (auto& [otherId, other] : versions_)
        if (other.profileId == mv->profileId && other.state == VersionState::Active) {
            other.state = VersionState::Approved;  // kept for rollback
            other.updatedAt = now;
        }
    mv->state = VersionState::Active;
    mv->updatedAt = now;
    history_[mv->profileId].push_back(id);
    logEvent(now, actor, "activate", id, "version activated for profile " +
                                         mv->profileId);
    return true;
}
std::optional<std::string> ModelRegistry::rollback(const std::string& profileId,
                                                   std::string actor,
                                                   std::int64_t now,
                                                   std::string targetId,
                                                   std::string* error) {
    std::string target = targetId;
    if (target.empty()) {
        const ModelVersion* current = active(profileId);
        auto it = history_.find(profileId);
        if (it != history_.end())
            for (auto rit = it->second.rbegin(); rit != it->second.rend(); ++rit)
                if (!current || *rit != current->id) { target = *rit; break; }
    }
    if (target.empty()) {
        if (error) *error = "no previous version to roll back to";
        return std::nullopt;
    }
    ModelVersion* mv = find(target);
    if (!mv || mv->profileId != profileId) {
        if (error) *error = "rollback target not in profile: " + target;
        return std::nullopt;
    }
    if (mv->state == VersionState::Active) return target;  // already there
    if (mv->state != VersionState::Approved) {
        if (error) *error = "rollback target must be approved (state=" +
                            std::string(toString(mv->state)) + ")";
        return std::nullopt;
    }
    if (!activate(target, actor, now, error)) return std::nullopt;
    logEvent(now, actor, "rollback", target,
             "rolled back profile " + profileId + " to " + target);
    return target;
}
bool ModelRegistry::reject(const std::string& id, std::string actor,
                           std::int64_t now, std::string reason,
                           std::string* error) {
    ModelVersion* mv = find(id);
    if (!mv) return fail(error, "unknown version: " + id);
    if (mv->state == VersionState::Approved || mv->state == VersionState::Active)
        return fail(error, "approved/active versions are retired, not rejected");
    mv->state = VersionState::Rejected;
    mv->updatedAt = now;
    logEvent(now, actor, "reject", id, reason);
    return true;
}
bool ModelRegistry::retire(const std::string& id, std::string actor,
                           std::int64_t now, std::string* error) {
    ModelVersion* mv = find(id);
    if (!mv) return fail(error, "unknown version: " + id);
    if (mv->state != VersionState::Approved && mv->state != VersionState::Active)
        return fail(error, "only approved/active versions can be retired");
    mv->state = VersionState::Retired;
    mv->updatedAt = now;
    logEvent(now, actor, "retire", id, "version retired");
    return true;
}
const ModelVersion* ModelRegistry::get(const std::string& id) const {
    auto it = versions_.find(id);
    return it == versions_.end() ? nullptr : &it->second;
}
const ModelVersion* ModelRegistry::active(const std::string& profileId) const {
    for (auto& [id, mv] : versions_)
        if (mv.profileId == profileId && mv.state == VersionState::Active)
            return &mv;
    return nullptr;
}
std::vector<ModelVersion> ModelRegistry::list(const std::string& profileId) const {
    std::vector<ModelVersion> out;
    for (auto& [id, mv] : versions_)
        if (profileId.empty() || mv.profileId == profileId) out.push_back(mv);
    std::sort(out.begin(), out.end(), [](const ModelVersion& a, const ModelVersion& b) {
        return a.profileId != b.profileId ? a.profileId < b.profileId
                                          : a.version < b.version;
    });
    return out;
}
std::vector<std::string> ModelRegistry::activationHistory(
    const std::string& profileId) const {
    auto it = history_.find(profileId);
    return it == history_.end() ? std::vector<std::string>{} : it->second;
}
bool ModelRegistry::verifyChecksums(std::string* error) const {
    for (auto& [id, mv] : versions_)
        if (mv.checksum != mv.weights.checksum()) {
            if (error) *error = "checksum mismatch: " + id;
            return false;
        }
    return true;
}
std::string ModelRegistry::toJson() const {
    Value::Array arr;
    for (auto& mv : list()) arr.push_back(json::parse(mv.toJson()).value);
    Value o(Value::Object{});
    o.set("versions", Value(std::move(arr)));
    Value hist(Value::Object{});
    for (auto& [profile, ids] : history_) {
        Value::Array a;
        for (auto& id : ids) a.push_back(Value(id));
        hist.set(profile, Value(std::move(a)));
    }
    o.set("activation_history", hist);
    return o.dump(true);
}
bool ModelRegistry::fromJson(const std::string& text, std::string* error) {
    auto parsed = json::parse(text);
    const Value* arr = parsed.ok ? parsed.value.find("versions") : nullptr;
    if (!arr || !arr->isArray())
        return fail(error, "registry JSON missing 'versions' array");
    std::map<std::string, ModelVersion> next;
    std::map<std::string, int> activePerProfile;
    for (auto& e : arr->asArray()) {
        auto mv = ModelVersion::fromJson(e.dump(), error);
        if (!mv) return false;
        if (mv->state == VersionState::Active &&
            ++activePerProfile[mv->profileId] > 1)
            return fail(error, "multiple active versions for " + mv->profileId);
        if (!next.emplace(mv->id, *mv).second)
            return fail(error, "duplicate version id in import: " + mv->id);
    }
    std::map<std::string, std::vector<std::string>> hist;
    if (const Value* h = parsed.value.find("activation_history");
        h && h->isObject())
        for (auto& [profile, ids] : h->asObject())
            if (ids.isArray())
                for (auto& id : ids.asArray()) hist[profile].push_back(id.asString());
    versions_ = std::move(next);
    history_ = std::move(hist);
    return true;
}

// --------------------------------------------------------------------- A/B
ABExperiment::ABExperiment(std::string id, std::string profileId,
                           std::string versionA, std::string versionB,
                           double trafficToB, std::size_t minChoices)
    : id_(std::move(id)), profileId_(std::move(profileId)),
      versionA_(std::move(versionA)), versionB_(std::move(versionB)),
      trafficToB_(std::clamp(trafficToB, 0.0, 1.0)), minChoices_(minChoices) {}

std::string ABExperiment::assign(const std::string& sessionId) const {
    double bucket = static_cast<double>(fnv1a(id_ + "|" + sessionId) % 100000) / 100000.0;
    return bucket < trafficToB_ ? "B" : "A";
}
bool ABExperiment::recordTrial(ABTrial trial, std::string* error) {
    if (trial.sessionId.empty()) return fail(error, "trial sessionId empty");
    if (trial.chosenArm < -1 || trial.chosenArm > 1)
        return fail(error, "chosenArm must be -1, 0 or 1");
    trial.assignedArm = assign(trial.sessionId);  // assignment is not caller-set
    trials_.push_back(std::move(trial));
    return true;
}
ABResults ABExperiment::results() const {
    ABResults r;
    r.trials = trials_.size();
    double latA = 0, latB = 0;
    std::size_t nLatA = 0, nLatB = 0;
    for (const auto& t : trials_) {
        if (t.safetyViolation) ++r.safetyViolations;
        if (t.latencyMs >= 0) {
            if (t.assignedArm == "A") { latA += t.latencyMs; ++nLatA; }
            else { latB += t.latencyMs; ++nLatB; }
        }
        if (t.chosenArm < 0) continue;
        ++r.choices;
        if (t.chosenArm == 1) ++r.winsB; else ++r.winsA;
    }
    if (nLatA) r.meanLatencyMsA = latA / nLatA;
    if (nLatB) r.meanLatencyMsB = latB / nLatB;
    if (r.choices) {
        r.winRateB = static_cast<double>(r.winsB) / r.choices;
        auto [lo, hi] = wilsonInterval(r.winsB, r.choices);
        r.winRateBLo = lo; r.winRateBHi = hi;
        // Two-sided sign test, normal approximation with continuity corr.
        double n = static_cast<double>(r.choices);
        double z = (std::abs(static_cast<double>(r.winsB) - n / 2) - 0.5) /
                   (std::sqrt(n) / 2);
        z = std::max(0.0, z);
        r.pValue = std::clamp(2 * (1 - 0.5 * (1 + std::erf(z / std::sqrt(2)))),
                              0.0, 1.0);
    }
    if (r.safetyViolations > 0) r.recommendation = "stop_safety";
    else if (r.choices < minChoices_) r.recommendation = "insufficient_data";
    else if (r.winRateBLo > 0.5) r.recommendation = "promote_b";
    else if (r.winRateBHi < 0.5) r.recommendation = "keep_a";
    else r.recommendation = "inconclusive";
    return r;
}
std::string ABResults::toJson() const {
    Value o(Value::Object{});
    o.set("trials", Value(static_cast<double>(trials)));
    o.set("choices", Value(static_cast<double>(choices)));
    o.set("wins_a", Value(static_cast<double>(winsA)));
    o.set("wins_b", Value(static_cast<double>(winsB)));
    o.set("win_rate_b", Value(winRateB));
    o.set("win_rate_b_ci95_lo", Value(winRateBLo));
    o.set("win_rate_b_ci95_hi", Value(winRateBHi));
    o.set("p_value_sign_test", Value(pValue));
    o.set("mean_latency_ms_a", Value(meanLatencyMsA));
    o.set("mean_latency_ms_b", Value(meanLatencyMsB));
    o.set("safety_violations", Value(static_cast<double>(safetyViolations)));
    o.set("recommendation", Value(recommendation));
    return o.dump();
}
ABExperiment::ReplayResult ABExperiment::offlineReplay(
    const AdapterWeights& a, const AdapterWeights& b,
    const std::vector<PreferenceExample>& examples) {
    ReplayResult r;
    std::size_t correctA = 0, correctB = 0, agree = 0;
    for (const auto& ex : examples) {
        if (!ex.isPairwise()) continue;
        ++r.pairs;
        int predA = a.score(ex.sceneA, ex.context) >= a.score(*ex.sceneB, ex.context) ? 0 : 1;
        int predB = b.score(ex.sceneA, ex.context) >= b.score(*ex.sceneB, ex.context) ? 0 : 1;
        if (predA == ex.chosen) ++correctA;
        if (predB == ex.chosen) ++correctB;
        if (predA == predB) ++agree;
    }
    if (r.pairs) {
        r.accuracyA = static_cast<double>(correctA) / r.pairs;
        r.accuracyB = static_cast<double>(correctB) / r.pairs;
        r.agreement = static_cast<double>(agree) / r.pairs;
    }
    return r;
}
std::string ABExperiment::toJson() const {
    Value o(Value::Object{});
    o.set("id", Value(id_)); o.set("profile_id", Value(profileId_));
    o.set("version_a", Value(versionA_)); o.set("version_b", Value(versionB_));
    o.set("traffic_to_b", Value(trafficToB_));
    o.set("min_choices", Value(static_cast<double>(minChoices_)));
    o.set("results", json::parse(results().toJson()).value);
    return o.dump(true);
}

}  // namespace lumen::teach

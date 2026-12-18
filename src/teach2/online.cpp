#include "lumen/teach2/online.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::teach2 {
namespace {

// Gradient of score(scene, ctx) w.r.t. flat params (temperature excluded).
std::array<double, kParamDim> scoreGrad(const SceneFeatures& s,
                                        const ShowContext& c) {
    std::array<double, kParamDim> g{};
    std::size_t k = 0;
    g[k++] = 1.0;  // bias
    const double e = c.energy() - 0.5;
    for (int i = 0; i < teach::kSceneDim; ++i)
        g[k++] = s.v[static_cast<std::size_t>(i)] - 0.5;
    for (int i = 0; i < teach::kContextDim; ++i)
        g[k++] = c.v[static_cast<std::size_t>(i)] - 0.5;
    for (int i = 0; i < teach::kSceneDim; ++i)
        g[k++] = (s.v[static_cast<std::size_t>(i)] - 0.5) * e;
    g[k++] = 0.0;  // temperature is never learned online
    return g;
}

double bce(double p, double y) {
    p = clampd(p, 1e-12, 1.0 - 1e-12);
    return -(y * std::log(p) + (1.0 - y) * std::log(1.0 - p));
}

}  // namespace

bool OnlineConfig::valid(std::string* error) const {
    auto fail = [&](const char* m) {
        if (error) *error = m;
        return false;
    };
    if (!(initialLr > 0) || !std::isfinite(initialLr)) return fail("initialLr");
    if (lrDecay < 0 || minLr < 0 || minLr > initialLr) return fail("lr schedule");
    if (pullToPrior < 0 || gradClip <= 0 || maxWeightNorm <= 0)
        return fail("regularisation");
    if (driftDelta < 0 || driftLambda <= 0 || rollingWindow == 0)
        return fail("drift detector");
    return true;
}

OnlineLearner::OnlineLearner(AdapterWeights prior, OnlineConfig config)
    : prior_(prior), w_(prior), cfg_(config) {}

double OnlineLearner::learningRate() const {
    const double lr =
        cfg_.initialLr / (1.0 + cfg_.lrDecay * static_cast<double>(updates_));
    return std::max(cfg_.minLr, lr);
}

void OnlineLearner::resetDriftDetector() {
    phMean_ = phCum_ = phMin_ = 0.0;
    phN_ = 0;
}

void OnlineLearner::resetToPrior() {
    w_ = prior_;
    updates_ = correct_ = driftAlarms_ = 0;
    lossSum_ = 0.0;
    rolling_.clear();
    driftLatched_ = false;
    resetDriftDetector();
}

UpdateReport OnlineLearner::update(const PreferenceExample& ex) {
    UpdateReport rep;
    if (frozen_) {
        rep.error = "learner is frozen";
        return rep;
    }
    std::string err;
    if (!ex.valid(&err)) {
        rep.error = err;
        return rep;
    }
    const double temp = std::max(w_.temperature, 1e-6);
    // Build (coefficient, gradient-direction) for the observed outcome.
    // dLoss/dParams = coeff * dir, where dir = d(score)/dParams of the
    // relevant scene (or scene difference for pairwise).
    std::array<double, kParamDim> dir{};
    double coeff = 0.0;
    if (ex.isPairwise()) {
        const SceneFeatures& win = ex.chosen == 0 ? ex.sceneA : *ex.sceneB;
        const SceneFeatures& lose = ex.chosen == 0 ? *ex.sceneB : ex.sceneA;
        const double p = w_.preferenceProbability(win, lose, ex.context);
        rep.probBefore = p;
        rep.lossBefore = bce(p, 1.0);
        rep.correctBefore = p >= 0.5;
        const auto gw = scoreGrad(win, ex.context);
        const auto gl = scoreGrad(lose, ex.context);
        for (std::size_t i = 0; i < dir.size(); ++i) dir[i] = gw[i] - gl[i];
        coeff = (p - 1.0) / temp;
    } else {
        const double y = ex.labelA >= 0 ? static_cast<double>(ex.labelA)
                                        : clamp01(ex.rating);
        const double p = w_.probability(ex.sceneA, ex.context);
        rep.probBefore = y >= 0.5 ? p : 1.0 - p;
        rep.lossBefore = bce(p, y);
        rep.correctBefore = (p >= 0.5) == (y >= 0.5);
        dir = scoreGrad(ex.sceneA, ex.context);
        coeff = (p - y) / temp;
    }
    const double sampleW = clampd(ex.weight, 0.0, 10.0);
    auto params = flatten(w_);
    const auto priorParams = flatten(prior_);
    std::array<double, kParamDim> grad{};
    double norm2 = 0.0;
    for (std::size_t i = 0; i < grad.size(); ++i) {
        grad[i] = sampleW * coeff * dir[i];
        if (i + 1 < grad.size())  // no prior pull on temperature
            grad[i] += cfg_.pullToPrior * (params[i] - priorParams[i]);
        norm2 += grad[i] * grad[i];
    }
    double gradNorm = std::sqrt(norm2);
    if (gradNorm > cfg_.gradClip) {
        const double scale = cfg_.gradClip / gradNorm;
        for (double& g : grad) g *= scale;
        gradNorm = cfg_.gradClip;
        rep.clipped = true;
    }
    rep.gradNorm = gradNorm;
    rep.lrUsed = learningRate();
    for (std::size_t i = 0; i < params.size(); ++i)
        params[i] -= rep.lrUsed * grad[i];
    // Project onto the norm ball (temperature excluded from the norm).
    double wNorm2 = 0.0;
    for (std::size_t i = 0; i + 1 < params.size(); ++i)
        wNorm2 += params[i] * params[i];
    if (const double wNorm = std::sqrt(wNorm2);
        wNorm > cfg_.maxWeightNorm && wNorm > 0) {
        const double scale = cfg_.maxWeightNorm / wNorm;
        for (std::size_t i = 0; i + 1 < params.size(); ++i) params[i] *= scale;
    }
    if (auto next = unflatten(params)) w_ = *next;

    ++updates_;
    lossSum_ += rep.lossBefore;
    if (rep.correctBefore) ++correct_;
    rolling_.push_back(rep.correctBefore ? 1 : 0);
    while (rolling_.size() > cfg_.rollingWindow) rolling_.pop_front();

    // Page-Hinkley on the error stream: alarm when cumulative excess
    // error above the running mean grows past lambda.
    const double x = rep.correctBefore ? 0.0 : 1.0;
    ++phN_;
    phMean_ += (x - phMean_) / static_cast<double>(phN_);
    phCum_ += x - phMean_ - cfg_.driftDelta;
    phMin_ = std::min(phMin_, phCum_);
    if (phN_ >= 20 && phCum_ - phMin_ > cfg_.driftLambda) {
        rep.driftAlarm = true;
        driftLatched_ = true;
        ++driftAlarms_;
        resetDriftDetector();  // re-arm for the next regime
    }
    rep.applied = true;
    return rep;
}

OnlineLearner::BatchReport OnlineLearner::updateBatch(
    const std::vector<PreferenceExample>& examples) {
    BatchReport out;
    double loss = 0.0;
    for (const auto& ex : examples) {
        const auto rep = update(ex);
        if (rep.applied) {
            ++out.applied;
            loss += rep.lossBefore;
            out.driftAlarm = out.driftAlarm || rep.driftAlarm;
        } else {
            ++out.rejected;
        }
    }
    if (out.applied) out.meanLossBefore = loss / static_cast<double>(out.applied);
    return out;
}

OnlineStats OnlineLearner::stats() const {
    OnlineStats s;
    s.updates = updates_;
    s.correct = correct_;
    s.driftAlarms = driftAlarms_;
    if (updates_) {
        s.meanLoss = lossSum_ / static_cast<double>(updates_);
        s.accuracy = static_cast<double>(correct_) /
                     static_cast<double>(updates_);
    }
    if (!rolling_.empty()) {
        double sum = 0.0;
        for (int v : rolling_) sum += v;
        s.rollingAccuracy = sum / static_cast<double>(rolling_.size());
    }
    s.weightNorm = w_.norm();
    const auto a = flatten(w_), b = flatten(prior_);
    double d = 0.0;
    for (std::size_t i = 0; i + 1 < a.size(); ++i) {
        const double diff = a[i] - b[i];
        d += diff * diff;
    }
    s.distanceFromPrior = std::sqrt(d);
    return s;
}

std::string OnlineStats::toJson() const {
    std::ostringstream o;
    o << "{\"updates\":" << updates << ",\"accuracy\":" << num(accuracy)
      << ",\"rollingAccuracy\":" << num(rollingAccuracy)
      << ",\"meanLoss\":" << num(meanLoss)
      << ",\"driftAlarms\":" << driftAlarms
      << ",\"weightNorm\":" << num(weightNorm)
      << ",\"distanceFromPrior\":" << num(distanceFromPrior) << "}";
    return o.str();
}

OnlineLearner::Snapshot OnlineLearner::snapshot() const {
    return {w_, updates_, correct_, driftAlarms_, lossSum_};
}

bool OnlineLearner::restore(const Snapshot& snap, std::string* error) {
    if (!unflatten(flatten(snap.weights))) {
        if (error) *error = "snapshot weights are not finite";
        return false;
    }
    w_ = snap.weights;
    updates_ = snap.updates;
    correct_ = snap.correct;
    driftAlarms_ = snap.driftAlarms;
    lossSum_ = snap.lossSum;
    rolling_.clear();
    driftLatched_ = false;
    resetDriftDetector();
    return true;
}

std::string OnlineLearner::Snapshot::toJson() const {
    std::ostringstream o;
    o << "{\"kind\":\"teach2-online-snapshot\",\"params\":"
      << jsonEscape(paramsToString(weights)) << ",\"updates\":" << updates
      << ",\"correct\":" << correct << ",\"driftAlarms\":" << driftAlarms
      << ",\"lossSum\":" << num(lossSum) << "}";
    return o.str();
}

std::optional<OnlineLearner::Snapshot> OnlineLearner::Snapshot::fromJson(
    const std::string& json, std::string* error) {
    auto fail = [&](const char* m) -> std::optional<Snapshot> {
        if (error) *error = m;
        return std::nullopt;
    };
    if (json.find("teach2-online-snapshot") == std::string::npos)
        return fail("not a teach2 online snapshot");
    const auto p0 = json.find("\"params\":\"");
    if (p0 == std::string::npos) return fail("snapshot params missing");
    const auto begin = p0 + 10;
    const auto end = json.find('"', begin);
    if (end == std::string::npos) return fail("snapshot params unterminated");
    auto weights = paramsFromString(json.substr(begin, end - begin));
    if (!weights) return fail("snapshot params corrupt");
    auto field = [&](const char* key) -> double {
        const auto pos = json.find(key);
        if (pos == std::string::npos) return 0.0;
        try {
            return std::stod(json.substr(pos + std::string(key).size()));
        } catch (...) {
            return 0.0;
        }
    };
    Snapshot snap;
    snap.weights = *weights;
    snap.updates = static_cast<std::uint64_t>(field("\"updates\":"));
    snap.correct = static_cast<std::uint64_t>(field("\"correct\":"));
    snap.driftAlarms = static_cast<std::uint64_t>(field("\"driftAlarms\":"));
    snap.lossSum = field("\"lossSum\":");
    return snap;
}

}  // namespace lumen::teach2

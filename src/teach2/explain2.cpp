#include "lumen/teach2/explain2.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::teach2 {

Counterfactual counterfactual(const AdapterWeights& weights,
                              const SceneFeatures& scene,
                              const ShowContext& context, double targetProb,
                              const StyleProfile* profile) {
    Counterfactual out;
    out.scene = scene.clamped();
    const double temp = std::max(weights.temperature, 1e-6);
    const double currentProb = weights.probability(scene, context);
    out.achievedProb = currentProb;
    targetProb = clampd(targetProb, 0.01, 0.99);
    const double needed =
        temp * logit(targetProb) - weights.score(scene, context);
    if (std::abs(needed) < 1e-12) {
        out.feasible = true;
        out.explanation = "already at the target probability";
        return out;
    }
    const auto g = effectiveCoefficients(weights, context);
    // Per-feature box: [0,1] tightened by profile constraints.
    std::array<double, teach::kSceneDim> lo{}, hi{};
    lo.fill(0.0);
    hi.fill(1.0);
    if (profile) {
        auto cap = [&](const char* name, double maxV) {
            const int i = teach::sceneFeatureIndex(name);
            if (i >= 0) hi[static_cast<std::size_t>(i)] =
                std::min(hi[static_cast<std::size_t>(i)], clamp01(maxV));
        };
        auto floor_ = [&](const char* name, double minV) {
            const int i = teach::sceneFeatureIndex(name);
            if (i >= 0) lo[static_cast<std::size_t>(i)] =
                std::max(lo[static_cast<std::size_t>(i)], clamp01(minV));
        };
        cap("strobe", profile->constraints.maxStrobe);
        cap("intensity", profile->constraints.maxIntensity);
        floor_("intensity", profile->constraints.minIntensity);
        cap("movement_speed", profile->constraints.maxMovementSpeed);
    }
    // Active-set least-norm solve: delta = lambda * g on free coords,
    // coords that would leave the box are pinned and the rest re-solved.
    std::array<double, teach::kSceneDim> x = out.scene.v;
    std::array<bool, teach::kSceneDim> pinned{};
    double remaining = needed;
    for (int pass = 0; pass < teach::kSceneDim; ++pass) {
        double gg = 0.0;
        for (int i = 0; i < teach::kSceneDim; ++i)
            if (!pinned[static_cast<std::size_t>(i)])
                gg += g[static_cast<std::size_t>(i)] *
                      g[static_cast<std::size_t>(i)];
        if (gg < 1e-15) break;
        const double lambda = remaining / gg;
        bool anyPinned = false;
        for (int i = 0; i < teach::kSceneDim; ++i) {
            const auto j = static_cast<std::size_t>(i);
            if (pinned[j]) continue;
            const double proposed = scene.clamped().v[j] + lambda * g[j];
            if (proposed < lo[j] || proposed > hi[j]) {
                const double clamped = clampd(proposed, lo[j], hi[j]);
                remaining -= g[j] * (clamped - scene.clamped().v[j]);
                x[j] = clamped;
                pinned[j] = true;
                anyPinned = true;
            }
        }
        if (!anyPinned) {
            for (int i = 0; i < teach::kSceneDim; ++i) {
                const auto j = static_cast<std::size_t>(i);
                if (!pinned[j]) x[j] = scene.clamped().v[j] + lambda * g[j];
            }
            remaining = 0.0;
            break;
        }
    }
    out.scene.v = x;
    out.achievedProb = weights.probability(out.scene, context);
    out.feasible =
        needed > 0 ? out.achievedProb >= targetProb - 1e-9
                   : out.achievedProb <= targetProb + 1e-9;
    double dist2 = 0.0;
    for (int i = 0; i < teach::kSceneDim; ++i) {
        const auto j = static_cast<std::size_t>(i);
        const double delta = x[j] - scene.clamped().v[j];
        dist2 += delta * delta;
        if (std::abs(delta) > 1e-9)
            out.changes.push_back(
                {teach::sceneFeatureNames()[j], scene.clamped().v[j], x[j],
                 delta});
    }
    out.distance = std::sqrt(dist2);
    std::sort(out.changes.begin(), out.changes.end(),
              [](const FeatureChange& a, const FeatureChange& b) {
                  return std::abs(a.delta) > std::abs(b.delta);
              });
    std::ostringstream o;
    if (out.feasible) {
        o << "smallest edit reaching P=" << num(targetProb) << " (from "
          << num(currentProb) << "): ";
    } else {
        o << "target P=" << num(targetProb)
          << " unreachable inside feature/profile bounds; best effort "
             "reaches P="
          << num(out.achievedProb) << ": ";
    }
    if (out.changes.empty()) {
        o << "no change";
    } else {
        bool first = true;
        for (const auto& c : out.changes) {
            if (!first) o << ", ";
            first = false;
            o << c.feature << ' ' << num(c.from) << "->" << num(c.to);
        }
    }
    out.explanation = o.str();
    return out;
}

std::vector<Sensitivity> sensitivity(const AdapterWeights& weights,
                                     const ShowContext& context) {
    const auto g = effectiveCoefficients(weights, context);
    std::vector<Sensitivity> out;
    for (int i = 0; i < teach::kSceneDim; ++i) {
        const auto j = static_cast<std::size_t>(i);
        out.push_back({teach::sceneFeatureNames()[j], g[j],
                       g[j] >= 0 ? "more raises approval"
                                 : "more lowers approval"});
    }
    std::sort(out.begin(), out.end(), [](const Sensitivity& a,
                                         const Sensitivity& b) {
        return std::abs(a.coefficient) > std::abs(b.coefficient);
    });
    return out;
}

std::vector<WhatIfPoint> whatIf(const AdapterWeights& weights,
                                const SceneFeatures& scene,
                                const ShowContext& context,
                                const std::string& feature,
                                const std::vector<double>& values) {
    const int idx = teach::sceneFeatureIndex(feature);
    if (idx < 0) return {};
    std::vector<WhatIfPoint> out;
    for (double v : values) {
        SceneFeatures s = scene;
        s.v[static_cast<std::size_t>(idx)] = clamp01(v);
        out.push_back({clamp01(v), weights.probability(s, context)});
    }
    return out;
}

AdapterDelta adapterDelta(const AdapterWeights& before,
                          const AdapterWeights& after, std::size_t topK) {
    AdapterDelta out;
    std::vector<FeatureChange> changes;
    double dist2 = 0.0;
    auto consider = [&](const std::string& name, double from, double to) {
        const double d = to - from;
        dist2 += d * d;
        if (std::abs(d) > 1e-12) changes.push_back({name, from, to, d});
    };
    consider("bias", before.bias, after.bias);
    for (int i = 0; i < teach::kSceneDim; ++i) {
        const auto j = static_cast<std::size_t>(i);
        consider(teach::sceneFeatureNames()[j], before.scene[j],
                 after.scene[j]);
        consider(std::string(teach::sceneFeatureNames()[j]) + "×energy",
                 before.energyInteraction[j], after.energyInteraction[j]);
    }
    for (int i = 0; i < teach::kContextDim; ++i) {
        const auto j = static_cast<std::size_t>(i);
        consider(std::string("ctx:") + teach::contextFeatureNames()[j],
                 before.context[j], after.context[j]);
    }
    out.distance = std::sqrt(dist2);
    std::sort(changes.begin(), changes.end(),
              [](const FeatureChange& a, const FeatureChange& b) {
                  return std::abs(a.delta) > std::abs(b.delta);
              });
    if (changes.size() > topK) changes.resize(topK);
    out.topChanges = changes;
    std::ostringstream o;
    o << "adapter moved " << num(out.distance) << " ("
      << (out.distance < 0.1    ? "minor"
          : out.distance < 0.5  ? "moderate"
                                : "major")
      << " taste change)";
    if (!changes.empty())
        o << "; strongest: " << changes.front().feature << ' '
          << num(changes.front().from) << "->" << num(changes.front().to);
    out.summary = o.str();
    return out;
}

}  // namespace lumen::teach2

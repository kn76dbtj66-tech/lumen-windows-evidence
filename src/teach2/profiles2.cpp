#include "lumen/teach2/profiles2.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace lumen::teach2 {
namespace {

std::vector<double> profileVector(const StyleProfile& p) {
    std::vector<double> v(p.weights.begin(), p.weights.end());
    v.insert(v.end(), p.targets.begin(), p.targets.end());
    return v;
}

double vecDistance(const std::vector<double>& a,
                   const std::vector<double>& b) {
    double s = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const double d = a[i] - b[i];
        s += d * d;
    }
    return std::sqrt(s);
}

// Strictest-of-two constraints: merging/interpolating never loosens.
teach::StyleConstraints strictest(const teach::StyleConstraints& a,
                                  const teach::StyleConstraints& b) {
    teach::StyleConstraints c;
    c.maxStrobe = std::min(a.maxStrobe, b.maxStrobe);
    c.minIntensity = std::max(a.minIntensity, b.minIntensity);
    c.maxIntensity = std::min(a.maxIntensity, b.maxIntensity);
    if (c.minIntensity > c.maxIntensity) c.minIntensity = c.maxIntensity;
    c.maxMovementSpeed = std::min(a.maxMovementSpeed, b.maxMovementSpeed);
    c.allowBlackoutLooks = a.allowBlackoutLooks && b.allowBlackoutLooks;
    return c;
}

}  // namespace

std::optional<StyleProfile> inferProfile(
    const std::string& id, const std::string& name,
    const std::vector<PreferenceExample>& examples, std::int64_t now) {
    std::array<double, teach::kSceneDim> liked{}, disliked{};
    double likedW = 0.0, dislikedW = 0.0, maxApprovedStrobe = 0.0;
    std::size_t used = 0;
    const int strobeIdx = teach::sceneFeatureIndex("strobe");
    auto add = [&](const SceneFeatures& s, double w, bool isLiked) {
        if (w <= 0) return;
        auto& acc = isLiked ? liked : disliked;
        for (int i = 0; i < teach::kSceneDim; ++i)
            acc[static_cast<std::size_t>(i)] +=
                w * s.v[static_cast<std::size_t>(i)];
        (isLiked ? likedW : dislikedW) += w;
        if (isLiked && strobeIdx >= 0)
            maxApprovedStrobe = std::max(
                maxApprovedStrobe, s.v[static_cast<std::size_t>(strobeIdx)]);
    };
    for (const auto& ex : examples) {
        if (!ex.valid()) continue;
        ++used;
        if (ex.isPairwise()) {
            add(ex.chosen == 0 ? ex.sceneA : *ex.sceneB, ex.weight, true);
            add(ex.chosen == 0 ? *ex.sceneB : ex.sceneA, ex.weight, false);
        } else if (ex.labelA >= 0) {
            add(ex.sceneA, ex.weight, ex.labelA == 1);
        } else if (ex.rating >= 0) {
            add(ex.sceneA, ex.weight * ex.rating, true);
            add(ex.sceneA, ex.weight * (1.0 - ex.rating), false);
        }
    }
    if (used == 0 || likedW <= 0) return std::nullopt;
    StyleProfile p;
    p.id = id;
    p.name = name;
    p.description = "Inferred from " + std::to_string(used) +
                    " feedback examples (teach2)";
    p.tags = {"inferred"};
    p.createdAt = p.updatedAt = now;
    p.feedbackCount = static_cast<int>(used);
    for (int i = 0; i < teach::kSceneDim; ++i) {
        const auto j = static_cast<std::size_t>(i);
        const double likeMean = liked[j] / likedW;
        p.targets[j] = clamp01(likeMean);
        const double dislikeMean =
            dislikedW > 0 ? disliked[j] / dislikedW : 0.5;
        p.weights[j] = clampd(2.0 * (likeMean - dislikeMean), -2.0, 2.0);
    }
    // Cap strobe at what was actually approved (+margin), never above
    // the teach default: inference must not invent permission.
    p.constraints.maxStrobe =
        std::min(0.8, maxApprovedStrobe + 0.05);
    const double balance =
        dislikedW > 0
            ? 1.0 - std::abs(likedW - dislikedW) / (likedW + dislikedW)
            : 0.5;
    p.confidence =
        clamp01((static_cast<double>(used) / (used + 20.0)) *
                (0.5 + 0.5 * balance));
    if (!p.valid()) return std::nullopt;
    return p;
}

double profileSimilarity(const StyleProfile& a, const StyleProfile& b) {
    const std::vector<double> wa(a.weights.begin(), a.weights.end());
    const std::vector<double> wb(b.weights.begin(), b.weights.end());
    const double cos = cosine(wa, wb);  // -1..1
    double targetDist = 0.0;
    for (int i = 0; i < teach::kSceneDim; ++i) {
        const double d = a.targets[static_cast<std::size_t>(i)] -
                         b.targets[static_cast<std::size_t>(i)];
        targetDist += d * d;
    }
    targetDist = std::sqrt(targetDist / teach::kSceneDim);  // RMS, 0..1
    return clamp01(0.6 * (cos + 1.0) / 2.0 + 0.4 * (1.0 - targetDist));
}

std::vector<ProfileMatch> nearestProfiles(
    const StyleProfile& profile, const std::vector<StyleProfile>& library,
    std::size_t k) {
    std::vector<ProfileMatch> matches;
    for (const auto& other : library) {
        if (other.id == profile.id) continue;
        matches.push_back({other.id, profileSimilarity(profile, other)});
    }
    std::sort(matches.begin(), matches.end(),
              [](const ProfileMatch& a, const ProfileMatch& b) {
                  if (a.similarity != b.similarity)
                      return a.similarity > b.similarity;
                  return a.id < b.id;
              });
    if (matches.size() > k) matches.resize(k);
    return matches;
}

ProfileRecommendation recommendProfile(
    const SceneFeatures& scene, const ShowContext& context,
    const std::vector<StyleProfile>& library) {
    ProfileRecommendation best;
    double bestFit = -std::numeric_limits<double>::infinity();
    for (const auto& p : library) {
        if (!p.violations(scene).empty()) continue;
        const auto adapter = AdapterWeights::fromProfile(p);
        double targetDist = 0.0;
        for (int i = 0; i < teach::kSceneDim; ++i) {
            const double d = scene.v[static_cast<std::size_t>(i)] -
                             p.targets[static_cast<std::size_t>(i)];
            targetDist += d * d;
        }
        targetDist = std::sqrt(targetDist / teach::kSceneDim);
        const double fit = adapter.score(scene, context) - targetDist +
                           0.25 * p.confidence;
        if (fit > bestFit) {
            bestFit = fit;
            best.id = p.id;
            best.fit = fit;
            best.reason = "best taste fit among eligible profiles";
        }
    }
    if (best.id.empty())
        best.reason = "no profile is eligible for this look";
    return best;
}

ClusterResult clusterProfiles(const std::vector<StyleProfile>& profiles,
                              std::size_t k, int maxIterations) {
    ClusterResult result;
    if (profiles.empty() || k == 0) return result;
    k = std::min(k, profiles.size());
    std::vector<std::vector<double>> points;
    for (const auto& p : profiles) points.push_back(profileVector(p));
    // Farthest-point init (deterministic): first profile, then the
    // point farthest from all chosen centroids.
    std::vector<std::vector<double>> centroids{points.front()};
    while (centroids.size() < k) {
        std::size_t bestIdx = 0;
        double bestDist = -1.0;
        for (std::size_t i = 0; i < points.size(); ++i) {
            double nearest = std::numeric_limits<double>::infinity();
            for (const auto& c : centroids)
                nearest = std::min(nearest, vecDistance(points[i], c));
            if (nearest > bestDist) {
                bestDist = nearest;
                bestIdx = i;
            }
        }
        centroids.push_back(points[bestIdx]);
    }
    std::vector<std::size_t> assignment(points.size(), 0);
    for (int iter = 0; iter < maxIterations; ++iter) {
        result.iterations = iter + 1;
        bool changed = false;
        for (std::size_t i = 0; i < points.size(); ++i) {
            std::size_t best = 0;
            double bestDist = std::numeric_limits<double>::infinity();
            for (std::size_t c = 0; c < k; ++c) {
                const double d = vecDistance(points[i], centroids[c]);
                if (d < bestDist) {
                    bestDist = d;
                    best = c;
                }
            }
            if (assignment[i] != best) changed = true;
            assignment[i] = best;
        }
        std::vector<std::vector<double>> sums(
            k, std::vector<double>(points.front().size(), 0.0));
        std::vector<std::size_t> counts(k, 0);
        for (std::size_t i = 0; i < points.size(); ++i) {
            ++counts[assignment[i]];
            for (std::size_t j = 0; j < points[i].size(); ++j)
                sums[assignment[i]][j] += points[i][j];
        }
        for (std::size_t c = 0; c < k; ++c)
            if (counts[c] > 0)
                for (double& x : sums[c]) x /= counts[c];
        centroids = sums;
        if (!changed && iter > 0) break;
    }
    result.clusters.assign(k, {});
    for (std::size_t i = 0; i < profiles.size(); ++i) {
        result.clusters[assignment[i]].push_back(profiles[i].id);
        const double d = vecDistance(points[i], centroids[assignment[i]]);
        result.inertia += d * d;
    }
    return result;
}

std::optional<ConsensusResult> consensusMerge(
    const std::vector<StyleProfile>& profiles,
    const std::vector<double>& weights, const std::string& newId,
    const std::string& newName, std::int64_t now) {
    if (profiles.empty() || weights.size() != profiles.size())
        return std::nullopt;
    double totalW = 0.0;
    for (double w : weights) {
        if (!(w > 0) || !std::isfinite(w)) return std::nullopt;
        totalW += w;
    }
    ConsensusResult out;
    StyleProfile& p = out.profile;
    p.id = newId;
    p.name = newName;
    p.description = "Consensus of " + std::to_string(profiles.size()) +
                    " operator profiles (teach2)";
    p.tags = {"consensus"};
    p.createdAt = p.updatedAt = now;
    p.constraints = profiles.front().constraints;
    double agreementSum = 0.0;
    for (int i = 0; i < teach::kSceneDim; ++i) {
        const auto j = static_cast<std::size_t>(i);
        double wSum = 0.0, tSum = 0.0, posW = 0.0, negW = 0.0;
        for (std::size_t m = 0; m < profiles.size(); ++m) {
            const double share = weights[m] / totalW;
            wSum += share * profiles[m].weights[j];
            tSum += share * profiles[m].targets[j];
            if (profiles[m].weights[j] > 0.15) posW += share;
            if (profiles[m].weights[j] < -0.15) negW += share;
        }
        const bool conflict = posW >= 0.25 && negW >= 0.25;
        if (conflict) {
            out.conflicts.push_back(teach::sceneFeatureNames()[j]);
            wSum *= 0.25;  // contested taste: damp toward neutral
        }
        agreementSum += 1.0 - std::min(posW, negW) * 2.0 * 0.5;
        p.weights[j] = clampd(wSum, -2.0, 2.0);
        p.targets[j] = clamp01(tSum);
    }
    out.agreement = clamp01(agreementSum / teach::kSceneDim);
    for (std::size_t m = 1; m < profiles.size(); ++m)
        p.constraints = strictest(p.constraints, profiles[m].constraints);
    double conf = 0.0;
    for (std::size_t m = 0; m < profiles.size(); ++m) {
        conf += (weights[m] / totalW) * profiles[m].confidence;
        p.feedbackCount += profiles[m].feedbackCount;
    }
    p.confidence = clamp01(conf * out.agreement);
    if (!p.valid()) return std::nullopt;
    return out;
}

std::vector<StyleProfile> interpolationPath(const StyleProfile& a,
                                            const StyleProfile& b, int steps,
                                            std::int64_t now) {
    std::vector<StyleProfile> path;
    if (steps < 1) return path;
    const auto constraints = strictest(a.constraints, b.constraints);
    for (int s = 0; s <= steps; ++s) {
        const double t = static_cast<double>(s) / steps;
        StyleProfile p;
        p.id = a.id + "->" + b.id + "@" + num(t);
        p.name = a.name + " -> " + b.name + " (" + num(t) + ")";
        p.tags = {"interpolation"};
        p.parentId = a.id;
        p.createdAt = p.updatedAt = now;
        for (int i = 0; i < teach::kSceneDim; ++i) {
            const auto j = static_cast<std::size_t>(i);
            p.weights[j] = (1.0 - t) * a.weights[j] + t * b.weights[j];
            p.targets[j] =
                clamp01((1.0 - t) * a.targets[j] + t * b.targets[j]);
        }
        p.constraints = constraints;  // never loosens along the path
        p.confidence = (1.0 - t) * a.confidence + t * b.confidence;
        path.push_back(p);
    }
    return path;
}

std::optional<StyleProfile> profileFromOnboarding(
    const std::string& id, const std::string& name,
    const std::vector<OnboardingAnswer>& answers, std::int64_t now) {
    if (answers.empty()) return std::nullopt;
    std::vector<PreferenceExample> examples;
    for (std::size_t i = 0; i < answers.size(); ++i) {
        if (answers[i].chosen < 0 || answers[i].chosen > 1) return std::nullopt;
        PreferenceExample ex;
        ex.id = "onboarding-" + std::to_string(i);
        ex.profileId = id;
        ex.sessionId = "onboarding";
        ex.source = teach::FeedbackSource::PairwiseChoice;
        ex.sceneA = answers[i].sceneA;
        ex.sceneB = answers[i].sceneB;
        ex.chosen = answers[i].chosen;
        ex.provenanceId = "onboarding-questionnaire";
        examples.push_back(ex);
    }
    auto profile = inferProfile(id, name, examples, now);
    if (profile) {
        profile->tags = {"onboarding", "cold-start"};
        profile->description = "Cold-start profile from " +
                               std::to_string(answers.size()) +
                               " onboarding A/B answers (teach2)";
    }
    return profile;
}

DriftReport profileDrift(const StyleProfile& before,
                         const StyleProfile& after) {
    DriftReport rep;
    rep.similarity = profileSimilarity(before, after);
    const auto diff = teach::ProfileStore::diff(before, after);
    rep.weightDistance = diff.weightDistance;
    rep.changedFeatures = diff.changedWeights;
    rep.verdict = rep.weightDistance < 0.25   ? "stable"
                  : rep.weightDistance < 1.0  ? "evolving"
                                              : "major shift";
    return rep;
}

}  // namespace lumen::teach2

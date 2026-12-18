#include "lumen/director5/candidates.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::director5 {
namespace {
bool fin(double v) { return std::isfinite(v); }
bool unitOrUnknown(double v) { return fin(v) && (v == -1 || (v >= 0 && v <= 1)); }
double hueWrap(double h) { h = std::fmod(h, 1.0); return h < 0 ? h + 1 : h; }
// Saturated red lives near hue 0; rotation must not land there while
// the look is bright/saturated (mirrors director4's arc rule).
bool saturatedRed(double hue, double sat) {
    return sat > 0.6 && (hue < 0.04 || hue > 0.96);
}
bool isBlackout(const d2::Intent& in) {
    if (in.intensity > 0) return false;
    for (auto& [z, w] : in.zoneWeights) if (w > 0) return false;
    return true;
}
} // namespace

const char* toString(VariantKind v) {
    switch (v) {
    case VariantKind::AsGranted: return "as_granted";
    case VariantKind::Calmer: return "calmer";
    case VariantKind::NoStrobe: return "no_strobe";
    case VariantKind::PaletteRotate: return "palette_rotate";
    case VariantKind::Desaturated: return "desaturated";
    case VariantKind::AudienceSafe: return "audience_safe";
    case VariantKind::Focused: return "focused";
    case VariantKind::WideWash: return "wide_wash";
    }
    return "as_granted";
}
std::optional<VariantKind> parseVariantKind(const std::string& id) {
    for (auto v : {VariantKind::AsGranted, VariantKind::Calmer,
                   VariantKind::NoStrobe, VariantKind::PaletteRotate,
                   VariantKind::Desaturated, VariantKind::AudienceSafe,
                   VariantKind::Focused, VariantKind::WideWash})
        if (id == toString(v)) return v;
    return std::nullopt;
}

bool CandidateConfig::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (maxCandidates < 1 || maxCandidates > 32) return bad("max_candidates_range");
    if (!fin(rotateHue) || rotateHue < 0.02 || rotateHue > 0.5)
        return bad("rotate_hue_range");
    if (!fin(calmerFactor) || calmerFactor <= 0 || calmerFactor > 1)
        return bad("calmer_factor_range");
    return true;
}
bool ScoreContext::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (!unitOrUnknown(energy) || !unitOrUnknown(novelty) ||
        !unitOrUnknown(crowdEnergy)) return bad("context_unit_or_unknown");
    if (!d2::finite01(fatigue) || !d2::finite01(exposureHeadroom))
        return bad("context_unit");
    return true;
}
bool ScoreWeights::valid(std::string* err) const {
    double sum = energyMatch + novelty + lowCost + taste + calm;
    for (double w : {energyMatch, novelty, lowCost, taste, calm})
        if (!fin(w) || w < 0) { if (err) *err = "weights_nonnegative"; return false; }
    if (sum <= 0) { if (err) *err = "weights_positive_sum"; return false; }
    return true;
}

std::vector<Candidate> generateCandidates(const d2::Intent& granted,
                                          d3::Situation19 kind,
                                          const CandidateConfig& cfgIn,
                                          std::vector<std::string>* dropped) {
    CandidateConfig cfg = cfgIn.valid() ? cfgIn : CandidateConfig{};
    std::vector<Candidate> out;
    auto drop = [&](const char* code) { if (dropped) dropped->push_back(code); };
    auto push = [&](VariantKind k, d2::Intent in, const char* code) {
        in.normalize();
        // Hard tighten-only clamp vs the granted base, whatever the
        // variant arithmetic did (defence in depth).
        in.intensity = std::min(in.intensity, granted.intensity);
        in.strobeHz = std::min(in.strobeHz, granted.strobeHz);
        in.movementSpeed = std::min(in.movementSpeed, granted.movementSpeed);
        in.movementAmplitude =
            std::min(in.movementAmplitude, granted.movementAmplitude);
        for (const char* z : {d2::kZoneAudience, d2::kZoneHouse}) {
            auto it = in.zoneWeights.find(z);
            if (it != in.zoneWeights.end())
                it->second = std::min(it->second, granted.zoneWeight(z, 0));
        }
        in.provenance =
            "director5 rule-based candidate search (not a trained model)";
        Candidate c; c.kind = k; c.intent = in; c.codes = {code};
        out.push_back(std::move(c));
    };

    push(VariantKind::AsGranted, granted, "candidate:as_granted");
    const bool emergency = kind == d3::Situation19::Emergency;
    if (emergency || isBlackout(granted)) {
        drop(emergency ? "candidate:emergency_single" : "candidate:blackout_single");
        return out;
    }
    const bool calmKind = d3::isCalm19(kind);

    {   // Calmer
        d2::Intent in = granted;
        in.intensity *= cfg.calmerFactor;
        in.movementSpeed *= 0.6; in.movementAmplitude *= 0.7;
        in.strobeHz *= 0.5;
        push(VariantKind::Calmer, in, "candidate:calmer");
    }
    if (granted.strobeHz > 0) {
        d2::Intent in = granted; in.strobeHz = 0;
        if (in.movement == d2::Movement::StrobeBurst)
            in.movement = d2::Movement::BeatPulse;
        push(VariantKind::NoStrobe, in, "candidate:no_strobe");
    } else drop("candidate:no_strobe_redundant");

    if (granted.strobeHz > 0) drop("candidate:rotate_while_strobing");
    else if (calmKind) drop("candidate:rotate_calm_kind");
    else {
        d2::Intent in = granted;
        for (double& h : in.paletteHues) {
            h = hueWrap(h + cfg.rotateHue);
            if (saturatedRed(h, in.saturation)) h = hueWrap(h + 0.08);
        }
        push(VariantKind::PaletteRotate, in, "candidate:palette_rotate");
    }
    if (granted.saturation > 0.15) {
        d2::Intent in = granted;
        in.saturation *= 0.6; in.contrast *= 0.75;
        push(VariantKind::Desaturated, in, "candidate:desaturated");
    } else drop("candidate:desaturated_redundant");

    double aud = granted.zoneWeight(d2::kZoneAudience, 0);
    if (aud > 0.05) {
        d2::Intent in = granted;
        in.zoneWeights[d2::kZoneAudience] = aud * 0.35;
        in.strobeHz = 0;
        push(VariantKind::AudienceSafe, in, "candidate:audience_safe");
    } else drop("candidate:audience_safe_redundant");

    if (!calmKind) {
        d2::Intent in = granted;
        in.beamSpread = std::min(in.beamSpread, 0.3);
        double cap = 0;
        for (auto& [z, w] : granted.zoneWeights)
            if (z != d2::kZoneAudience && z != d2::kZoneHouse)
                cap = std::max(cap, w);
        if (cap == 0) cap = granted.intensity;
        in.zoneWeights[d2::kZoneCenter] =
            std::min(cap, std::max(in.zoneWeight(d2::kZoneCenter, 0), cap));
        in.zoneWeights[d2::kZoneLeft] = in.zoneWeight(d2::kZoneLeft, 0) * 0.6;
        in.zoneWeights[d2::kZoneRight] = in.zoneWeight(d2::kZoneRight, 0) * 0.6;
        in.spatial = d2::Spatial::CenterFocus;
        push(VariantKind::Focused, in, "candidate:focused");

        d2::Intent w = granted;
        w.beamSpread = std::max(w.beamSpread, 0.85);
        w.contrast *= 0.7; w.movementSpeed *= 0.8;
        w.spatial = d2::Spatial::FullStage;
        push(VariantKind::WideWash, w, "candidate:wide_wash");
    } else {
        drop("candidate:focused_calm_kind");
        drop("candidate:wide_wash_calm_kind");
    }
    if (out.size() > cfg.maxCandidates) {
        out.resize(cfg.maxCandidates);
        drop("candidate:truncated_to_max");
    }
    return out;
}

void scoreCandidates(std::vector<Candidate>& cands, const ScoreContext& ctxIn,
                     const d2::TasteProfile& taste,
                     const ScoreWeights& weightsIn) {
    ScoreContext ctx = ctxIn.valid() ? ctxIn : ScoreContext{};
    ScoreWeights w = weightsIn.valid() ? weightsIn : ScoreWeights{};
    const double wsum = w.energyMatch + w.novelty + w.lowCost + w.taste + w.calm;
    // Novelty of variants is measured against AsGranted: identical =
    // ctx.novelty, different look = novelty recovered toward 1.
    const d2::Intent* base = cands.empty() ? nullptr : &cands.front().intent;
    for (auto& c : cands) {
        const d2::Intent& in = c.intent;
        double target = ctx.energy >= 0 ? ctx.energy
                        : (ctx.crowdEnergy >= 0 ? ctx.crowdEnergy : -1);
        c.energyMatch = target >= 0
            ? 1.0 - std::abs(d2::clamp01(in.intensity) - target) : 0.5;
        double dist = base ? d2::intentDistance(*base, in) : 0;
        c.noveltyTerm = ctx.novelty >= 0
            ? d2::clamp01(ctx.novelty + (1 - ctx.novelty) * dist) : 0.5;
        double dose = in.intensity * in.intensity *
                      (1.0 + std::min(in.strobeHz, 3.0) / 3.0);
        double aud = in.zoneWeight(d2::kZoneAudience, 0);
        c.cost = d2::clamp01(0.55 * dose + 0.25 * aud +
                             0.20 * in.movementSpeed * in.movementAmplitude);
        // Cost hurts more when the room is already fatigued / budget low.
        double pressure = 0.5 * ctx.fatigue + 0.5 * (1 - ctx.exposureHeadroom);
        double lowCostTerm = d2::clamp01(1.0 - c.cost * (0.6 + 0.8 * pressure));
        double tasteIntensity = d2::clamp01(
            (base ? base->intensity : in.intensity) *
            d2::clampd(taste.intensityScale, 0.2, 1.5) /
            std::max(0.2, d2::clampd(taste.intensityScale, 0.2, 1.5)));
        c.tasteTerm = d2::clamp01(
            1.0 - std::abs(in.intensity - tasteIntensity) -
            (taste.strobeAllowed ? 0.0 : (in.strobeHz > 0 ? 0.5 : 0.0)));
        c.calmTerm = d2::clamp01(1.0 - 0.6 * in.intensity -
                                 0.4 * in.movementSpeed);
        c.score = d2::clamp01((w.energyMatch * c.energyMatch +
                               w.novelty * c.noveltyTerm +
                               w.lowCost * lowCostTerm +
                               w.taste * c.tasteTerm +
                               w.calm * c.calmTerm) / wsum);
        c.pareto = true;
    }
    for (std::size_t i = 0; i < cands.size(); ++i)
        for (std::size_t j = 0; j < cands.size(); ++j) {
            if (i == j) continue;
            const auto& a = cands[j]; const auto& b = cands[i];
            bool ge = a.energyMatch >= b.energyMatch &&
                      a.noveltyTerm >= b.noveltyTerm &&
                      a.tasteTerm >= b.tasteTerm &&
                      a.calmTerm >= b.calmTerm && a.cost <= b.cost;
            bool gt = a.energyMatch > b.energyMatch ||
                      a.noveltyTerm > b.noveltyTerm ||
                      a.tasteTerm > b.tasteTerm ||
                      a.calmTerm > b.calmTerm || a.cost < b.cost;
            if (ge && gt) { cands[i].pareto = false; break; }
        }
}

int selectBest(const std::vector<Candidate>& cands) {
    int best = -1;
    for (int i = 0; i < static_cast<int>(cands.size()); ++i)
        if (best < 0 || cands[i].score > cands[best].score + 1e-12) best = i;
    return best;
}

std::string explainCandidates(const std::vector<Candidate>& cands) {
    std::vector<int> order(cands.size());
    for (int i = 0; i < static_cast<int>(cands.size()); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        return cands[a].score > cands[b].score;
    });
    std::ostringstream os;
    for (int i : order) {
        const auto& c = cands[i];
        os << toString(c.kind) << " score=" << c.score
           << (c.pareto ? " pareto" : " dominated")
           << " energy=" << c.energyMatch << " novelty=" << c.noveltyTerm
           << " cost=" << c.cost << " codes=" << d2::join(c.codes, ",")
           << "\n";
    }
    return os.str();
}

} // namespace lumen::director5

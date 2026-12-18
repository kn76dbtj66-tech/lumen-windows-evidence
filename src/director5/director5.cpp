#include "lumen/director5/director5.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::director5 {

bool Director5Config::valid(std::string* err) const {
    if (!director4.valid(err)) return false;
    if (!candidates.valid(err)) return false;
    if (!weights.valid(err)) return false;
    if (!spatial.valid(err)) return false;
    if (!transition.valid(err)) return false;
    return true;
}

Director5::Director5(Director5Config cfg)
    : cfg_(cfg.valid() ? cfg : Director5Config{}), dir4_(cfg_.director4) {}

void Director5::reset() { dir4_.reset(); lastGranted_.reset(); }

Preview5 Director5::preview(const d2::Situation& s, const d3::Signals3& sig,
                            const d2::TasteProfile& taste,
                            const d2::OperatorState& op, std::int64_t nowMs,
                            double songProgress, double showProgress,
                            const SpatialInput& spatialIn) {
    Preview5 out;
    out.base = dir4_.preview(s, sig, taste, op, nowMs, songProgress,
                             showProgress);
    const d3::Situation19 kind = out.base.base.kind;
    const d2::Intent& granted4 = out.base.finalIntent;

    std::vector<std::string> dropped;
    out.candidates = generateCandidates(granted4, kind, cfg_.candidates,
                                        &dropped);
    for (auto& d : dropped) out.codes.push_back(d);

    ScoreContext ctx;
    ctx.energy = s.silence ? -1 : d2::clamp01(s.energy);
    ctx.crowdEnergy = s.crowdEnergy;
    ctx.fatigue = dir4_.arc().fatigue(nowMs);
    ctx.exposureHeadroom = out.base.exposureHeadroom;
    ctx.novelty = out.base.novelty;
    d2::TasteProfile adapted = dir4_.session().adaptedTaste(taste);
    scoreCandidates(out.candidates, ctx, adapted, cfg_.weights);
    out.chosen = selectBest(out.candidates);
    d2::Intent chosen = granted4;
    if (out.chosen >= 0) {
        out.chosenKind = out.candidates[out.chosen].kind;
        chosen = out.candidates[out.chosen].intent;
        out.codes.push_back(std::string("candidate:chosen_") +
                            toString(out.chosenKind));
    }

    SpatialInput spatial = spatialIn;
    if (spatial.pattern == ChoreoPattern::None && cfg_.autoPattern)
        spatial.pattern = suggestedPattern(kind, spatial.performerTracked);
    if (spatial.phase == 0 && s.bpm > 0) spatial.phase = d2::clamp01(s.barPhase);
    if (spatial.phase >= 1) spatial.phase = 0.999;
    out.spatial = applySpatial(chosen, kind, spatial, cfg_.spatial);
    for (auto& c : out.spatial.codes) out.codes.push_back(c);
    out.finalIntent = out.spatial.intent;

    // Final tighten-only clamp vs director4 (defence in depth).
    out.finalIntent.intensity =
        std::min(out.finalIntent.intensity, granted4.intensity);
    out.finalIntent.strobeHz =
        std::min(out.finalIntent.strobeHz, granted4.strobeHz);
    out.finalIntent.movementSpeed =
        std::min(out.finalIntent.movementSpeed, granted4.movementSpeed);
    out.finalIntent.movementAmplitude = std::min(
        out.finalIntent.movementAmplitude, granted4.movementAmplitude);
    for (const char* z : {d2::kZoneAudience, d2::kZoneHouse}) {
        auto it = out.finalIntent.zoneWeights.find(z);
        if (it != out.finalIntent.zoneWeights.end())
            it->second = std::min(it->second, granted4.zoneWeight(z, 0));
    }
    out.finalIntent.normalize();

    const d2::Intent from = lastGranted_.value_or(out.finalIntent);
    out.transition = planTransition(from, out.finalIntent, kind,
                                    out.finalIntent.transitionSec,
                                    cfg_.transition);
    for (auto& c : out.transition.codes) out.codes.push_back(c);
    if (out.grantedVirtual()) lastGranted_ = out.finalIntent;

    std::ostringstream os;
    os << "director5 chose " << toString(out.chosenKind) << " of "
       << out.candidates.size() << " candidates for "
       << d3::toString(kind) << "; spatial "
       << toString(spatial.pattern) << ", fade " << out.transition.fadeSec
       << "s over " << out.transition.frames.size()
       << " frames (virtual only, rule-based).";
    out.explanation = os.str();
    return out;
}

bool RehearsalCue::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (!situation.valid(err)) return false;
    if (!signals.valid(err)) return false;
    if (!std::isfinite(holdSec) || holdSec <= 0 || holdSec > 3600)
        return bad("hold_sec_range");
    for (double p : {songProgress, showProgress})
        if (!std::isfinite(p) || !(p == -1 || (p >= 0 && p <= 1)))
            return bad("progress_range");
    return true;
}

RehearsalReport runRehearsal(const std::vector<RehearsalCue>& cues,
                             const Director5Config& cfg,
                             const d2::TasteProfile& taste,
                             const d2::OperatorState& op) {
    RehearsalReport rep;
    Director5 dir(cfg);
    std::int64_t nowMs = 0;
    double intensitySum = 0, scoreSum = 0;
    int scored = 0;
    for (std::size_t i = 0; i < cues.size(); ++i) {
        const auto& cue = cues[i];
        std::string err;
        if (!cue.valid(&err)) {
            rep.issues.push_back("cue_" + std::to_string(i) + ":" + err);
            continue;
        }
        d2::Situation s = cue.situation;
        s.atMs = nowMs;
        Preview5 pv = dir.preview(s, cue.signals, taste, op, nowMs,
                                  cue.songProgress, cue.showProgress);
        ++rep.cues;
        rep.kindCounts[d3::toString(pv.base.base.kind)]++;
        rep.variantCounts[toString(pv.chosenKind)]++;
        switch (pv.base.decision.outcome) {
        case d4::DecisionOutcome::GrantedVirtual: ++rep.grantedVirtual; break;
        case d4::DecisionOutcome::EmergencyGranted:
            ++rep.grantedVirtual; ++rep.emergency; break;
        case d4::DecisionOutcome::Proposed: ++rep.proposed; break;
        case d4::DecisionOutcome::NeedsConfirm: ++rep.needsConfirm; break;
        case d4::DecisionOutcome::HeldBlackout: ++rep.blackoutHeld; break;
        default: ++rep.blocked; break;
        }
        intensitySum += pv.finalIntent.intensity;
        rep.peakIntensity =
            std::max(rep.peakIntensity, pv.finalIntent.intensity);
        if (pv.grantedVirtual() && pv.finalIntent.strobeHz > 0)
            rep.strobeSec += cue.holdSec;
        if (pv.chosen >= 0) {
            scoreSum += pv.candidates[pv.chosen].score; ++scored;
        }
        nowMs += static_cast<std::int64_t>(cue.holdSec * 1000);
    }
    if (rep.cues > 0) rep.meanIntensity = intensitySum / rep.cues;
    if (scored > 0) rep.meanScore = scoreSum / scored;
    return rep;
}

std::string RehearsalReport::summary() const {
    std::ostringstream os;
    os << "cues=" << cues << " granted=" << grantedVirtual
       << " proposed=" << proposed << " needs_confirm=" << needsConfirm
       << " blocked=" << blocked << " emergency=" << emergency
       << " blackout=" << blackoutHeld << "\n";
    os << "mean_intensity=" << meanIntensity
       << " peak_intensity=" << peakIntensity
       << " strobe_sec=" << strobeSec << " mean_score=" << meanScore << "\n";
    os << "kinds:";
    for (auto& [k, v] : kindCounts) os << " " << k << "=" << v;
    os << "\nvariants:";
    for (auto& [k, v] : variantCounts) os << " " << k << "=" << v;
    os << "\nissues=" << issues.size();
    for (auto& i : issues) os << " " << i;
    os << "\n";
    return os.str();
}

std::string diffReports(const RehearsalReport& a, const RehearsalReport& b) {
    std::ostringstream os;
    auto line = [&](const char* k, double x, double y) {
        os << k << ": " << x << " -> " << y << " (" << (y - x >= 0 ? "+" : "")
           << (y - x) << ")\n";
    };
    line("cues", a.cues, b.cues);
    line("granted", a.grantedVirtual, b.grantedVirtual);
    line("proposed", a.proposed, b.proposed);
    line("mean_intensity", a.meanIntensity, b.meanIntensity);
    line("peak_intensity", a.peakIntensity, b.peakIntensity);
    line("strobe_sec", a.strobeSec, b.strobeSec);
    line("mean_score", a.meanScore, b.meanScore);
    return os.str();
}

std::string coverageReport5() {
    return
        "candidates: 8 variant kinds, tighten-only vs director4, "
        "multi-objective score + Pareto frontier, deterministic ties\n"
        "spatial: 7 choreo patterns, performer focus, symmetry, "
        "alternating/chase phase, audience spill cap, house never rises\n"
        "transition5: sampled crossfade path, endpoint overshoot clamp, "
        "snap refusal, blackout dip, strobe-leaves-first, emergency "
        "immediate\n"
        "rehearsal: scripted timeline replay, what-if diff, invalid cues "
        "reported not repaired\n"
        "pipeline: director4 -> candidates -> spatial -> transition5; "
        "emergency/blackout passthrough; virtual only, no output path\n";
}

} // namespace lumen::director5

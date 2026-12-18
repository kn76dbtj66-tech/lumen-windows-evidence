#include "lumen/director8/director8.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::director8 {

bool Director8Config::valid(std::string* err) const {
    if (!director7.valid(err)) return false;
    if (!access.valid(err)) return false;
    if (!palette.valid(err)) return false;
    if (!plan.valid(err)) return false;
    if (!fatigue.valid(err)) return false;
    return true;
}

Director8::Director8(Director8Config cfg)
    : cfg_(cfg.valid() ? cfg : Director8Config{}),
      dir7_(cfg_.director7),
      plan_(cfg_.plan),
      fatigue_(cfg_.fatigue),
      palette_(cfg_.palette) {}

void Director8::reset() {
    dir7_.reset();
    palette_.reset();
    fatigue_.reset();
    lastNowMs_ = -1;
    // Plan (tonight's running order) and teach calibration survive.
}

Preview8 Director8::preview(const d2::Situation& s,
                            const d3::Signals3& sig,
                            const d2::TasteProfile& taste,
                            const d2::OperatorState& op,
                            std::int64_t nowMs, double songProgress,
                            double showProgress,
                            const d5::SpatialInput& spatial,
                            const Input8& input) {
    Preview8 out;
    out.base = dir7_.preview(s, sig, taste, op, nowMs, songProgress,
                             showProgress, spatial, input.input7);
    const d3::Situation19 kind = out.base.base.base.base.base.kind;
    const d2::Intent& granted7 = out.base.finalIntent;
    d2::Intent cur = granted7;

    // Fatigue dt mirrors director7's budget dt derivation.
    double dtSec = 0;
    const double hold = input.input7.holdSec;
    if (std::isfinite(hold) && hold >= 0) {
        dtSec = hold;
    } else {
        if (hold >= 0)  // NaN hold: labelled, falls back to elapsed
            out.codes.push_back("director8:invalid_hold_elapsed_used");
        if (lastNowMs_ >= 0 && nowMs > lastNowMs_)
            dtSec = static_cast<double>(nowMs - lastNowMs_) / 1000.0;
    }
    lastNowMs_ = std::max(lastNowMs_, nowMs);

    const AccessNeeds needs =
        input.accessOverride ? input.access : cfg_.accessNeeds;
    if (cfg_.enableAccess) {
        out.access = applyAccess(cur, kind, needs, cfg_.access);
        cur = out.access.intent;
        for (auto& c : out.access.codes) out.codes.push_back(c);
    } else {
        out.access.intent = cur;
        out.access.assessment = assessAccess(needs, cfg_.access);
        out.codes.push_back("access:disabled");
    }

    if (cfg_.enablePalette) {
        GuardedPalette g =
            applyPalette(cur, kind, cfg_.palette, &palette_);
        cur = g.intent;
        out.palette = g.report;
        out.monotony = g.monotony;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.palette = analyzePalette(cur, cfg_.palette);
        out.monotony = palette_.monotony();
        out.codes.push_back("palette:disabled");
    }

    out.plan = plan_.verdict(nowMs, kind);
    if (cfg_.enablePlan) {
        GuardedPlan g = applyPlan(cur, kind, out.plan, cfg_.plan);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("plan:disabled");
    }

    if (cfg_.enableFatigue) {
        VisualFatigue::Guarded g = fatigue_.gate(cur, kind);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("fatigue:disabled");
    }

    // Final tighten-only clamp vs director7 (defence in depth; a
    // no-op for emergency/house, which every stage passed through).
    // transitionSec is exempt: a slower fade is the tightening, and
    // applyAccess already refuses it for emergency/house/blackout.
    cur.intensity = std::min(cur.intensity, granted7.intensity);
    cur.strobeHz = std::min(cur.strobeHz, granted7.strobeHz);
    cur.movementSpeed = std::min(cur.movementSpeed, granted7.movementSpeed);
    cur.movementAmplitude =
        std::min(cur.movementAmplitude, granted7.movementAmplitude);
    cur.saturation = std::min(cur.saturation, granted7.saturation);
    cur.contrast = std::min(cur.contrast, granted7.contrast);
    for (const char* z : {d2::kZoneAudience, d2::kZoneHouse}) {
        auto it = cur.zoneWeights.find(z);
        if (it != cur.zoneWeights.end())
            it->second = std::min(it->second, granted7.zoneWeight(z, 0));
    }
    const double transitionCap =
        std::max(granted7.transitionSec,
                 cfg_.enableAccess
                     ? out.access.assessment.minTransitionSec
                     : 0.0);
    if (cur.transitionSec > transitionCap)
        cur.transitionSec = transitionCap;
    cur.normalize();
    out.finalIntent = cur;

    // Observe only looks actually granted to the virtual output;
    // a proposal the operator never saw builds no streak/monotony.
    if (out.grantedVirtual()) {
        if (cfg_.enablePalette) palette_.observe(out.finalIntent, kind);
        if (cfg_.enableFatigue) {
            out.fatigue = fatigue_.observe(out.finalIntent, kind, dtSec);
            for (auto& c : out.fatigue.codes) out.codes.push_back(c);
        } else {
            out.fatigue = fatigue_.state();
        }
    } else {
        out.fatigue = fatigue_.state();
        out.codes.push_back("director8:not_observed_ungranted");
    }

    std::ostringstream os;
    os << "director8 access " << toString(needs) << ", palette "
       << "legibility " << out.palette.legibility << ", plan "
       << (out.plan.deviation ? "deviation" : "on-plan") << ", fatigue "
       << (out.fatigue.resting ? "resting" : "not resting") << " for "
       << d3::toString(kind) << " (virtual only, rule-based).";
    out.explanation = os.str();
    return out;
}

std::string coverageReport8() {
    return
        "access: composable relaxed / photosensitive-strict / "
        "low-vision needs, caps + minimum fade (snap becomes fade, "
        "blackout never delayed), low-vision shortfall recorded as "
        "unmet demand never raised, relaxed/low-vision conflict "
        "labelled; house policy, not medical certification\n"
        "palette: hue-only legibility heuristics (muddy/duplicate "
        "hues, complementary vibration, red-green pair, saturated "
        "red), clash saturation/contrast caps, granted-look monotony "
        "memory with desaturation, serialize/parse; not a "
        "colour-vision simulation\n"
        "plan: validated running order (emergency never plannable, "
        "unique ids, sorted cues), advisory warnings, current/next "
        "cue verdict with Solo/Applause folding, cue caps + "
        "deviation tightening, serialize/parse\n"
        "fatigue: parametric visual load, unbroken high-load streak "
        "with soft derate ramp, hysteretic rest latch cleared only "
        "by accumulated calm time, house/speech rest credit, "
        "serialize/parse; planning aid, not comfort certification\n"
        "pipeline: director7 -> access -> palette -> plan -> "
        "fatigue gate/observe; emergency/blackout passthrough, "
        "house never dimmed, transition only ever lengthened for "
        "lit non-house looks; virtual only, no output path\n";
}

} // namespace lumen::director8

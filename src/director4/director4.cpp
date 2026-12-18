#include "lumen/director4/director4.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::director4 {
namespace {
void mergeCodes(std::vector<std::string>& dst,
                const std::vector<std::string>& src) {
    dst.insert(dst.end(), src.begin(), src.end());
}
bool isBlackout(const d2::Intent& in) {
    if (in.intensity != 0 || in.strobeHz != 0) return false;
    for (const auto& [zone, w] : in.zoneWeights) if (w != 0) return false;
    return true;
}
} // namespace

bool Director4Config::valid(std::string* err) const {
    return safety.valid(err) && arc.valid(err) && exposure.valid(err) &&
           autonomy.valid(err) && phrase.valid(err);
}

Director4::Director4(Director4Config cfg)
    : cfg_(cfg), arc_(cfg.arc), exposure_(cfg.exposure),
      session_(cfg.autonomy) {
    session_.setLevel(cfg.initialLevel);
}

Preview4 Director4::preview(const d2::Situation& s, const d3::Signals3& sig,
                            const d2::TasteProfile& taste,
                            const d2::OperatorState& op, std::int64_t nowMs,
                            double songProgress, double showProgress) {
    Preview4 out;
    // Integrate the previous granted look over the elapsed time: the
    // exposure ledger measures what the room actually (virtually) got.
    if (lastGranted_ && lastTickMs_ >= 0 && nowMs > lastTickMs_) {
        const double heldSec =
            std::min(120.0, (nowMs - lastTickMs_) / 1000.0);
        exposure_.noteGranted(*lastGranted_, lastGrantedKind_, heldSec, nowMs);
    }
    lastTickMs_ = std::max(nowMs, lastTickMs_);

    // Musical clock: situation tempo wins, tracker fills gaps.
    if (std::isfinite(s.bpm) && s.bpm >= 30 && s.bpm <= 300)
        tempo_.update(s.bpm, nowMs);
    lastClock_.bpm = (std::isfinite(s.bpm) && s.bpm >= 30 && s.bpm <= 300)
                         ? s.bpm
                         : tempo_.bpm();
    lastClock_.beatPhase = d2::clampd(s.beatPhase, 0, 0.999999);
    lastClock_.barPhase = d2::clampd(s.barPhase, 0, 0.999999);

    // Teach-adapted taste feeds director3; adaptation is bounded and
    // can only remove strobe permission, never widen a safety cap.
    const d2::TasteProfile adapted = session_.adaptedTaste(taste);
    out.base = d3::preview19(s, sig, adapted, op, envelope_, cfg_.safety,
                             nowMs, &tracker_);
    const d3::Situation19 kind = out.base.kind;
    d2::Intent intent = out.base.guarded.intent;
    const bool emergency = kind == d3::Situation19::Emergency;
    const bool blackout = op.blackout && !emergency;

    // Degradation ladder (performance kinds only: house/people looks
    // are already the conservative director3 profiles).
    const std::int64_t staleness = std::max<std::int64_t>(0, nowMs - s.atMs);
    if (emergency) {
        out.degradation = Degradation::Emergency;
    } else if (d3::isHouse19(kind) || kind == d3::Situation19::Speech ||
               kind == d3::Situation19::Applause) {
        out.degradation = Degradation::Full;
    } else {
        out.degradation = degradationFor(staleness, out.base.confidence,
                                         false, s.silence);
    }
    if (out.degradation == Degradation::Conservative ||
        out.degradation == Degradation::HouseHold) {
        recovery_.noteLoss(nowMs);
        wasDegraded_ = true;
    } else if (wasDegraded_ && !emergency) {
        recovery_.noteSignal(nowMs);
        wasDegraded_ = false;
    }
    GuardedDegradation deg = applyDegradation(intent, out.degradation, blackout);
    intent = deg.intent;
    mergeCodes(out.codes, deg.codes);

    // Recovery ramp: ceiling climbs back after signal loss, no jump.
    const double ramp = recovery_.factor(nowMs);
    if (!emergency && !blackout && ramp < 1.0 && intent.intensity > 0 &&
        out.degradation == Degradation::Full) {
        intent.intensity = d2::clamp01(intent.intensity * ramp);
        out.codes.push_back("degradation:recovery_ramp");
    }

    // Show arc, then cumulative exposure: both only tighten.
    GuardedArc arc = arc_.applyArc(intent, kind, nowMs, songProgress,
                                   showProgress);
    intent = arc.intent;
    out.arcFactor = arc.ceilingFactor;
    out.novelty = arc.novelty;
    mergeCodes(out.codes, arc.codes);

    GuardedExposure exp = exposure_.applyExposure(intent, kind, nowMs);
    intent = exp.intent;
    out.exposureHeadroom = exp.headroom;
    mergeCodes(out.codes, exp.codes);
    if (exposure_.restRecommended(nowMs) && !emergency)
        out.codes.push_back("exposure:rest_recommended");

    // Phrase-quantised timing (safety kinds fire immediately inside).
    out.timing = planQuantized(lastClock_, cfg_.quantize, kind, nowMs,
                               cfg_.phrase);
    mergeCodes(out.codes, out.timing.codes);

    // Autonomy gate + journal. Granted = granted to virtual output.
    out.calibratedConfidence =
        session_.calibratedConfidence(out.base.confidence);
    out.finalIntent = intent;
    out.decision = session_.propose(intent, kind, out.calibratedConfidence,
                                    nowMs, blackout);
    mergeCodes(out.codes, out.decision.codes);

    if (out.decision.granted() && !isBlackout(intent)) {
        arc_.noteLook(kind, intent, nowMs);
        lastGranted_ = intent;
        lastGrantedKind_ = kind;
    } else if (blackout) {
        lastGranted_.reset();
    }

    std::sort(out.codes.begin(), out.codes.end());
    out.codes.erase(std::unique(out.codes.begin(), out.codes.end()),
                    out.codes.end());
    out.explanation =
        out.base.explanation + " Director4: " +
        std::string(toString(out.degradation)) + " degradation, arc x" +
        std::to_string(out.arcFactor) + ", exposure headroom " +
        std::to_string(out.exposureHeadroom) + ", fires " +
        toString(out.timing.effective) + ", decision " +
        toString(out.decision.outcome) + " (" + d2::join(out.codes, ", ") +
        "). Virtual output only — nothing is output to hardware.";
    return out;
}

AnticipationPlan Director4::anticipate(const Prediction& pred, double fadeSec,
                                       std::int64_t nowMs) const {
    return planAnticipation(lastClock_, pred, fadeSec, nowMs, cfg_.phrase);
}

void Director4::reset() {
    envelope_.reset();
    tracker_.reset();
    arc_.reset();
    exposure_.reset();
    const AutonomyLevel lvl = session_.level();
    session_.reset();
    session_.setLevel(lvl);
    tempo_.reset();
    recovery_.reset();
    lastClock_ = MusicalClock{};
    lastGranted_.reset();
    lastGrantedKind_ = d3::Situation19::Unknown;
    lastTickMs_ = -1;
    wasDegraded_ = false;
}

std::string coverageReport4() {
    const Director4Config cfg;
    char buf[512];
    std::string out = "director4 stages (all tighten-only, virtual):\n";
    std::snprintf(buf, sizeof buf,
                  "arc: peak_reserve=%.2f novelty_window=%zu "
                  "repetition_penalty=%.2f fatigue_tau=%.0fs\n",
                  cfg.arc.peakReserve, cfg.arc.noveltyWindow,
                  cfg.arc.repetitionPenalty, cfg.arc.fatigueTauSec);
    out += buf;
    std::snprintf(buf, sizeof buf,
                  "phrase: quantize=%s max_wait=%.1fs prearm_lead=%.1fs "
                  "min_prediction_confidence=%.2f\n",
                  toString(cfg.quantize), cfg.phrase.maxWaitSec,
                  cfg.phrase.preArmLeadSec,
                  cfg.phrase.minPredictionConfidence);
    out += buf;
    std::snprintf(buf, sizeof buf,
                  "exposure: window=%lldms strobe_budget=%.0fs "
                  "high_intensity_budget=%.0fs audience_budget=%.0fs "
                  "dose_budget=%.0f\n",
                  static_cast<long long>(cfg.exposure.windowMs),
                  cfg.exposure.strobeBudgetSec,
                  cfg.exposure.highIntensityBudgetSec,
                  cfg.exposure.audienceBudgetSec, cfg.exposure.doseBudget);
    out += buf;
    std::snprintf(buf, sizeof buf,
                  "autonomy: initial=%s assisted_confirm_distance=%.2f "
                  "auto_min_confidence=%.2f veto_window=%lldms\n",
                  toString(cfg.initialLevel),
                  cfg.autonomy.assistedConfirmDistance,
                  cfg.autonomy.autoMinConfidence,
                  static_cast<long long>(cfg.autonomy.vetoWindowMs));
    out += buf;
    out += "degradation: full>degraded>conservative>house_hold, "
           "emergency bypasses all stages\n";
    out += d3::coverageReport19();
    return out;
}

} // namespace lumen::director4

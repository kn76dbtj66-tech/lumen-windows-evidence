#include "lumen/director4/phrase.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::director4 {
namespace {
bool firesImmediately(d3::Situation19 to) {
    return to == d3::Situation19::Emergency || d3::isHouse19(to) ||
           to == d3::Situation19::Speech;
}
Quantize downgrade(Quantize q) {
    switch (q) {
        case Quantize::NextDoublePhrase: return Quantize::NextPhrase;
        case Quantize::NextPhrase: return Quantize::NextBar;
        case Quantize::NextBar: return Quantize::NextBeat;
        case Quantize::NextBeat: return Quantize::Immediate;
        case Quantize::Immediate: return Quantize::Immediate;
    }
    return Quantize::Immediate;
}
double phaseFrac(double p) {  // [0,1) even for sloppy inputs
    if (!std::isfinite(p)) return 0;
    double f = p - std::floor(p);
    return f >= 1.0 ? 0.0 : f;
}
} // namespace

const char* toString(Quantize q) {
    switch (q) {
        case Quantize::Immediate: return "immediate";
        case Quantize::NextBeat: return "next_beat";
        case Quantize::NextBar: return "next_bar";
        case Quantize::NextPhrase: return "next_phrase";
        case Quantize::NextDoublePhrase: return "next_double_phrase";
    }
    return "immediate";
}
std::optional<Quantize> parseQuantize(const std::string& id) {
    for (Quantize q : {Quantize::Immediate, Quantize::NextBeat, Quantize::NextBar,
                       Quantize::NextPhrase, Quantize::NextDoublePhrase})
        if (id == toString(q)) return q;
    return std::nullopt;
}

bool MusicalClock::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (!std::isfinite(bpm) || bpm < 0 || (bpm > 0 && (bpm < 30 || bpm > 300)))
        return bad("bpm must be 0 (unknown) or [30,300]");
    if (!std::isfinite(beatPhase) || beatPhase < 0 || beatPhase >= 1)
        return bad("beatPhase must be [0,1)");
    if (!std::isfinite(barPhase) || barPhase < 0 || barPhase >= 1)
        return bad("barPhase must be [0,1)");
    if (beatsPerBar < 1 || beatsPerBar > 12) return bad("beatsPerBar [1,12]");
    if (barsPerPhrase < 1 || barsPerPhrase > 16) return bad("barsPerPhrase [1,16]");
    if (barInPhrase < 0 || barInPhrase >= barsPerPhrase)
        return bad("barInPhrase out of phrase");
    return true;
}
bool MusicalClock::hasTempo() const {
    return std::isfinite(bpm) && bpm >= 30 && bpm <= 300;
}
double MusicalClock::secPerBeat() const { return hasTempo() ? 60.0 / bpm : 0; }
double MusicalClock::secPerBar() const {
    return secPerBeat() * std::max(1, beatsPerBar);
}
double MusicalClock::secPerPhrase() const {
    return secPerBar() * std::max(1, barsPerPhrase);
}
double MusicalClock::secToNextBeat() const {
    if (!hasTempo()) return -1;
    const double p = phaseFrac(beatPhase);
    return p == 0 ? 0 : (1.0 - p) * secPerBeat();
}
double MusicalClock::secToNextBar() const {
    if (!hasTempo()) return -1;
    const double p = phaseFrac(barPhase);
    return p == 0 ? 0 : (1.0 - p) * secPerBar();
}
double MusicalClock::secToNextPhrase() const {
    if (!hasTempo()) return -1;
    const int barsLeft = std::max(1, barsPerPhrase) -
                         std::clamp(barInPhrase, 0, std::max(1, barsPerPhrase) - 1);
    const double toBar = secToNextBar();
    if (toBar == 0 && barsLeft == std::max(1, barsPerPhrase)) return 0;
    return toBar + std::max(0, barsLeft - 1) * secPerBar();
}
double MusicalClock::secToNextDoublePhrase() const {
    if (!hasTempo()) return -1;
    const double toPhrase = secToNextPhrase();
    return toPhrase == 0 ? 0 : toPhrase + secPerPhrase();
}
double MusicalClock::secTo(Quantize q) const {
    switch (q) {
        case Quantize::Immediate: return 0;
        case Quantize::NextBeat: return secToNextBeat();
        case Quantize::NextBar: return secToNextBar();
        case Quantize::NextPhrase: return secToNextPhrase();
        case Quantize::NextDoublePhrase: return secToNextDoublePhrase();
    }
    return 0;
}

bool PhraseConfig::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (!std::isfinite(maxWaitSec) || maxWaitSec < 0 || maxWaitSec > 60)
        return bad("maxWaitSec must be [0,60]");
    if (!std::isfinite(preArmLeadSec) || preArmLeadSec < 0 || preArmLeadSec > 30)
        return bad("preArmLeadSec must be [0,30]");
    if (!d2::finite01(minPredictionConfidence))
        return bad("minPredictionConfidence out of [0,1]");
    return true;
}

QuantizedTransition planQuantized(const MusicalClock& clock, Quantize q,
                                  d3::Situation19 to, std::int64_t nowMs,
                                  const PhraseConfig& cfg) {
    QuantizedTransition out;
    out.requested = q;
    out.fireAtMs = nowMs;
    if (q == Quantize::Immediate) {
        out.codes.push_back("phrase:immediate_requested");
        return out;
    }
    if (firesImmediately(to)) {
        out.codes.push_back(std::string("phrase:safety_immediate:") +
                            d3::toString(to));
        return out;
    }
    if (!clock.hasTempo()) {
        out.codes.push_back("phrase:no_tempo_fallback");
        return out;
    }
    Quantize effective = q;
    double wait = clock.secTo(effective);
    while (wait > cfg.maxWaitSec && effective != Quantize::Immediate) {
        effective = downgrade(effective);
        wait = clock.secTo(effective);
        out.codes.push_back("phrase:max_wait_downgrade");
    }
    if (wait < 0) wait = 0;
    out.effective = effective;
    out.waitSec = wait;
    out.fireAtMs = nowMs + static_cast<std::int64_t>(std::llround(wait * 1000));
    out.onBoundary = wait < 0.001;
    out.codes.push_back(std::string("phrase:quantized_") + toString(effective));
    std::sort(out.codes.begin(), out.codes.end());
    out.codes.erase(std::unique(out.codes.begin(), out.codes.end()),
                    out.codes.end());
    return out;
}

Countdown countdownTo(const MusicalClock& clock, std::int64_t nowMs,
                      std::int64_t fireAtMs) {
    Countdown c;
    c.sec = std::max<std::int64_t>(0, fireAtMs - nowMs) / 1000.0;
    if (clock.hasTempo()) {
        c.beats = c.sec / clock.secPerBeat();
        c.bars = c.sec / clock.secPerBar();
    }
    return c;
}

bool Prediction::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (!std::isfinite(etaSec) || etaSec < -1 || etaSec > 3600)
        return bad("etaSec must be -1 (unknown) or [0,3600]");
    if (!d2::finite01(confidence)) return bad("confidence out of [0,1]");
    return true;
}

AnticipationPlan planAnticipation(const MusicalClock& clock,
                                  const Prediction& pred, double fadeSec,
                                  std::int64_t nowMs,
                                  const PhraseConfig& cfg) {
    AnticipationPlan out;
    out.preArmAtMs = nowMs;
    out.transitionAtMs = nowMs;
    if (pred.next == d3::Situation19::Emergency) {
        out.codes.push_back("phrase:emergency_never_predicted");
        return out;
    }
    if (pred.confidence < cfg.minPredictionConfidence) {
        out.codes.push_back("phrase:prediction_low_confidence");
        return out;
    }
    if (pred.etaSec < 0 || !std::isfinite(pred.etaSec)) {
        out.codes.push_back("phrase:prediction_no_eta");
        return out;
    }
    if (!clock.hasTempo()) {
        out.codes.push_back("phrase:no_tempo_fallback");
        return out;
    }
    const double fade = d2::clampd(fadeSec, 0.05, 30.0);
    const bool bigMoment = pred.next == d3::Situation19::Drop ||
                           pred.next == d3::Situation19::Encore ||
                           pred.next == d3::Situation19::Chorus;
    const Quantize q = bigMoment ? Quantize::NextPhrase : Quantize::NextBar;
    const double gridSec = bigMoment ? clock.secPerPhrase() : clock.secPerBar();
    double landing = clock.secTo(q);
    if (landing < 0) landing = 0;
    // First grid boundary at or after the ETA (landing = when the new
    // look is fully in; the fade starts fadeSec before it).
    while (landing < pred.etaSec) landing += gridSec;
    double fadeStart = landing - fade;
    if (fadeStart < 0) {
        // Not enough time to fade into the boundary: start now and let
        // the landing slip — recorded, never hidden.
        fadeStart = 0;
        out.codes.push_back("phrase:anticipation_late");
    }
    out.quantize = q;
    out.transitionAtMs = nowMs + static_cast<std::int64_t>(std::llround(fadeStart * 1000));
    const double preArm = std::max(0.0, fadeStart - cfg.preArmLeadSec);
    out.preArmAtMs = nowMs + static_cast<std::int64_t>(std::llround(preArm * 1000));
    out.preArm = true;
    out.codes.push_back(std::string("phrase:prearm_") + toString(q));
    return out;
}

// --- TempoTracker -------------------------------------------------------
bool TempoTracker::update(double bpm, std::int64_t nowMs) {
    if (!std::isfinite(bpm) || bpm < 30 || bpm > 300) {
        ++rejected_;
        return false;
    }
    lastMs_ = std::max(nowMs, lastMs_);
    if (bpm_ == 0) {
        bpm_ = bpm;
        ++accepted_;
        return true;
    }
    const double rel = std::abs(bpm - bpm_) / bpm_;
    if (rel > 0.25) {
        // Possible half/double-time error or a real tempo change: only
        // believe it when it repeats consistently.
        if (pendingCount_ > 0 &&
            std::abs(bpm - pendingJump_) / pendingJump_ <= 0.06) {
            ++pendingCount_;
        } else {
            pendingJump_ = bpm;
            pendingCount_ = 1;
        }
        if (pendingCount_ >= 3) {
            bpm_ = pendingJump_;
            pendingCount_ = 0;
            jitterEma_ = 0.05;
            ++accepted_;
            return true;
        }
        ++rejected_;
        return false;
    }
    pendingCount_ = 0;
    jitterEma_ = 0.8 * jitterEma_ + 0.2 * rel;
    bpm_ = 0.7 * bpm_ + 0.3 * bpm;  // EMA toward the reading
    ++accepted_;
    return true;
}
double TempoTracker::stability() const {
    if (accepted_ == 0) return 0;
    return d2::clamp01(1.0 - jitterEma_ / 0.1);
}
bool TempoTracker::stale(std::int64_t nowMs, std::int64_t staleAfterMs) const {
    return lastMs_ < 0 || nowMs - lastMs_ > staleAfterMs;
}
void TempoTracker::reset() { *this = TempoTracker(); }

} // namespace lumen::director4

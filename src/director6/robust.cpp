#include "lumen/director6/robust.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::director6 {
namespace {

bool fin(double v) { return std::isfinite(v); }

void finalize(SignalHealth& h, const RobustConfig& cfg) {
    h.score = d2::clamp01(h.score);
    if (h.score >= cfg.healthyAbove) {
        h.tightenFactor = 1;
    } else {
        double t = cfg.healthyAbove > 0 ? h.score / cfg.healthyAbove : 0;
        h.tightenFactor = cfg.minFactor + (1 - cfg.minFactor) * t;
    }
    h.holdRecommended = h.score < cfg.holdBelow;
    h.strobeAllowed = h.score >= cfg.strobeKillBelow;
    if (h.holdRecommended &&
        !d2::containsCode(h.codes, "robust:hold_recommended"))
        h.codes.push_back("robust:hold_recommended");
}

void penalize(SignalHealth& h, double amount, const char* code) {
    h.score -= amount;
    if (!d2::containsCode(h.codes, code)) h.codes.push_back(code);
}

} // namespace

bool RobustConfig::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (staleMs < 0 || staleMs > 60000) return bad("stale_ms_range");
    if (!fin(minFactor) || minFactor <= 0 || minFactor > 1)
        return bad("min_factor_range");
    if (!fin(healthyAbove) || healthyAbove <= 0 || healthyAbove > 1)
        return bad("healthy_above_range");
    if (!fin(strobeKillBelow) || strobeKillBelow < 0 || strobeKillBelow > 1)
        return bad("strobe_kill_below_range");
    if (!fin(holdBelow) || holdBelow < 0 || holdBelow > strobeKillBelow)
        return bad("hold_below_range");
    if (!fin(speechFactorFloor) || speechFactorFloor < minFactor ||
        speechFactorFloor > 1)
        return bad("speech_factor_floor_range");
    return true;
}

SignalHealth assessSignals(const d2::Situation& s, const d3::Signals3& sig,
                           std::int64_t nowMs, const RobustConfig& cfgIn) {
    const RobustConfig cfg = cfgIn.valid() ? cfgIn : RobustConfig{};
    SignalHealth h;
    if (s.emergency) {  // operator-declared fact: never second-guessed
        h.codes.push_back("robust:emergency_passthrough");
        finalize(h, cfg);
        h.score = 1; h.tightenFactor = 1;
        h.holdRecommended = false; h.strobeAllowed = true;
        return h;
    }
    if (!s.valid() || !sig.valid()) {
        penalize(h, 0.9, "robust:invalid_input");
        finalize(h, cfg);
        return h;
    }
    const std::int64_t age = nowMs - s.atMs;
    if (age < 0) {
        penalize(h, 0.2, "robust:future_timestamp");
    } else if (age > cfg.staleMs) {
        double over = static_cast<double>(age - cfg.staleMs) /
                      static_cast<double>(std::max<std::int64_t>(cfg.staleMs, 1));
        penalize(h, std::min(0.7, 0.25 + 0.45 * over), "robust:stale_input");
    }
    const bool performance =
        s.phase == d2::ShowPhase::Performance ||
        s.phase == d2::ShowPhase::Encore;
    if (performance && !s.silence && s.sectionConfidence < 0.5)
        penalize(h, (0.5 - s.sectionConfidence) * 0.6,
                 "robust:low_section_confidence");
    if (s.silence && s.energy > 0.5)
        penalize(h, 0.35, "robust:conflict_silence_energy");
    if (s.speech && s.energy > 0.85 &&
        (s.section == d2::Section::Drop || s.section == d2::Section::Chorus))
        penalize(h, 0.25, "robust:conflict_speech_drop");
    if (sig.applauseLevel > 0.7 && s.energy > 0.7 &&
        (s.section == d2::Section::Chorus || s.section == d2::Section::Drop))
        penalize(h, 0.2, "robust:conflict_applause_over_music");
    if (sig.soloActive && sig.soloConfidence < 0.3)
        penalize(h, 0.15, "robust:solo_low_confidence");
    if (sig.speechConfidence >= 0.7 && !s.speech)
        penalize(h, 0.05, "robust:speech_flag_mismatch");
    if (performance && !s.silence && s.bpm == 0)
        penalize(h, 0.1, "robust:bpm_unknown");
    if (!performance && s.phase != d2::ShowPhase::Encore)
        h.score = std::max(h.score, cfg.healthyAbove);  // house floor
    finalize(h, cfg);
    if (h.codes.empty()) h.codes.push_back("robust:healthy");
    return h;
}

SignalHealth SignalMonitor::observe(const d2::Situation& s,
                                    const d3::Signals3& sig,
                                    std::int64_t nowMs) {
    ++observations_;
    SignalHealth h = assessSignals(s, sig, nowMs, cfg_);
    if (started_ && !s.emergency) {
        const std::int64_t dt = nowMs - lastNowMs_;
        if (dt < 0) penalize(h, 0.3, "robust:non_monotonic_clock");
        if (dt > 0 && dt <= 500 && !s.silence && !lastSilence_ &&
            std::abs(s.energy - lastEnergy_) > 0.6)
            penalize(h, 0.2, "robust:energy_jump");
        if (s.section != lastSection_ && dt >= 0 && dt < 2000) {
            flipTimesMs_.push_back(nowMs);
            while (!flipTimesMs_.empty() &&
                   nowMs - flipTimesMs_.front() > 5000)
                flipTimesMs_.pop_front();
            if (flipTimesMs_.size() >= 3)
                penalize(h, 0.25, "robust:section_flip_flop");
        }
        if (s.atMs == lastAtMs_ && dt > 0) {
            if (++frozenCount_ >= 3)
                penalize(h, 0.2, "robust:frozen_timestamp");
        } else {
            frozenCount_ = 0;
        }
        finalize(h, cfg_);
        // A penalty added after assessSignals may leave "healthy" behind.
        if (h.codes.size() > 1)
            h.codes.erase(std::remove(h.codes.begin(), h.codes.end(),
                                      std::string("robust:healthy")),
                          h.codes.end());
    }
    started_ = true;
    lastNowMs_ = nowMs;
    lastAtMs_ = s.atMs;
    lastEnergy_ = s.energy;
    lastSilence_ = s.silence;
    lastSection_ = s.section;
    return h;
}

void SignalMonitor::reset() { *this = SignalMonitor(cfg_); }

GuardedRobust applyRobustness(const d2::Intent& granted, d3::Situation19 kind,
                              const SignalHealth& health,
                              const RobustConfig& cfgIn) {
    const RobustConfig cfg = cfgIn.valid() ? cfgIn : RobustConfig{};
    GuardedRobust out;
    out.intent = granted;
    if (kind == d3::Situation19::Emergency || granted.intensity <= 0) {
        out.codes.push_back("robust:passthrough");
        return out;
    }
    if (d3::isHouse19(kind)) {  // egress light is never dimmed by distrust
        if (out.intent.strobeHz > 0) {
            out.intent.strobeHz = 0;
            out.codes.push_back("robust:house_strobe_removed");
        } else {
            out.codes.push_back("robust:house_passthrough");
        }
        out.intent.normalize();
        return out;
    }
    double factor = d2::clamp01(health.tightenFactor);
    if (kind == d3::Situation19::Speech)
        factor = std::max(factor, cfg.speechFactorFloor);
    out.appliedFactor = factor;
    if (factor < 1) {
        out.intent.intensity *= factor;
        out.intent.movementSpeed *= factor;
        out.intent.movementAmplitude *= (1 + factor) / 2;
        auto it = out.intent.zoneWeights.find(d2::kZoneAudience);
        if (it != out.intent.zoneWeights.end()) it->second *= factor;
        out.codes.push_back("robust:tightened");
    }
    if (!health.strobeAllowed && out.intent.strobeHz > 0) {
        out.intent.strobeHz = 0;
        if (out.intent.movement == d2::Movement::StrobeBurst)
            out.intent.movement = d2::Movement::BeatPulse;
        out.codes.push_back("robust:strobe_removed");
    }
    out.intent.confidence =
        std::min(out.intent.confidence, d2::clamp01(health.score));
    if (health.holdRecommended) out.codes.push_back("robust:hold_recommended");
    if (out.codes.empty()) out.codes.push_back("robust:healthy");
    out.intent.normalize();
    return out;
}

} // namespace lumen::director6

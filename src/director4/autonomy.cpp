#include "lumen/director4/autonomy.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::director4 {

const char* toString(AutonomyLevel l) {
    switch (l) {
        case AutonomyLevel::Off: return "off";
        case AutonomyLevel::Advisory: return "advisory";
        case AutonomyLevel::Assisted: return "assisted";
        case AutonomyLevel::Auto: return "auto";
    }
    return "advisory";
}
std::optional<AutonomyLevel> parseAutonomyLevel(const std::string& id) {
    for (AutonomyLevel l : {AutonomyLevel::Off, AutonomyLevel::Advisory,
                            AutonomyLevel::Assisted, AutonomyLevel::Auto})
        if (id == toString(l)) return l;
    return std::nullopt;
}
const char* toString(DecisionOutcome o) {
    switch (o) {
        case DecisionOutcome::Proposed: return "proposed";
        case DecisionOutcome::NeedsConfirm: return "needs_confirm";
        case DecisionOutcome::GrantedVirtual: return "granted_virtual";
        case DecisionOutcome::Vetoed: return "vetoed";
        case DecisionOutcome::BlockedOff: return "blocked_off";
        case DecisionOutcome::EmergencyGranted: return "emergency_granted";
        case DecisionOutcome::HeldBlackout: return "held_blackout";
    }
    return "proposed";
}

bool AutonomyConfig::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (!d2::finite01(assistedConfirmDistance))
        return bad("assistedConfirmDistance out of [0,1]");
    if (!d2::finite01(autoMinConfidence))
        return bad("autoMinConfidence out of [0,1]");
    if (vetoWindowMs < 0 || vetoWindowMs > 60000)
        return bad("vetoWindowMs must be [0,60000]");
    return true;
}

Decision* DirectorSession::findMutable(std::int64_t id) {
    for (auto& d : journal_) if (d.id == id) return &d;
    return nullptr;
}
void DirectorSession::grantLook(const d2::Intent& intent) {
    undoStack_.push_back(intent);
    redoStack_.clear();
    if (undoStack_.size() > 128) undoStack_.erase(undoStack_.begin());
}
std::optional<d2::Intent> DirectorSession::currentLook() const {
    if (undoStack_.empty()) return std::nullopt;
    return undoStack_.back();
}

std::vector<std::string> DirectorSession::whyNot(const d2::Intent& intent,
                                                 d3::Situation19 kind,
                                                 double confidence,
                                                 bool blackout) const {
    std::vector<std::string> codes;
    if (kind == d3::Situation19::Emergency) return codes;  // always grants
    if (blackout) codes.push_back("autonomy:blackout_held");
    const AutonomyLevel eff = effectiveLevel();
    if (eff == AutonomyLevel::Off) codes.push_back("autonomy:off");
    if (eff == AutonomyLevel::Advisory)
        codes.push_back(takeover_ ? "autonomy:takeover_advisory"
                                  : "autonomy:advisory_only");
    if (eff == AutonomyLevel::Assisted) {
        if (intent.strobeHz > 0) codes.push_back("autonomy:assisted_strobe_confirm");
        auto cur = currentLook();
        if (cur && d2::intentDistance(*cur, intent) > cfg_.assistedConfirmDistance)
            codes.push_back("autonomy:assisted_big_change_confirm");
        if (!cur) codes.push_back("autonomy:assisted_first_look_confirm");
    }
    if (eff == AutonomyLevel::Auto &&
        d2::clamp01(confidence) < cfg_.autoMinConfidence)
        codes.push_back("autonomy:auto_low_confidence");
    return codes;
}

Decision DirectorSession::propose(const d2::Intent& intent,
                                  d3::Situation19 kind, double confidence,
                                  std::int64_t nowMs, bool blackout) {
    Decision d;
    d.id = nextId_++;
    d.kind = kind;
    d.intent = intent;
    d.confidence = d2::clamp01(confidence);
    d.atMs = nowMs;
    if (kind == d3::Situation19::Emergency) {
        d.outcome = DecisionOutcome::EmergencyGranted;
        d.codes.push_back("autonomy:emergency_granted");
        grantLook(intent);
    } else if (blackout) {
        d.outcome = DecisionOutcome::HeldBlackout;
        d.codes.push_back("autonomy:blackout_held");
    } else {
        const AutonomyLevel eff = effectiveLevel();
        d.codes = whyNot(intent, kind, confidence, false);
        switch (eff) {
            case AutonomyLevel::Off:
                d.outcome = DecisionOutcome::BlockedOff;
                break;
            case AutonomyLevel::Advisory:
                d.outcome = DecisionOutcome::Proposed;
                break;
            case AutonomyLevel::Assisted:
                if (d.codes.empty()) {
                    d.outcome = DecisionOutcome::GrantedVirtual;
                    d.codes.push_back("autonomy:assisted_granted");
                    grantLook(intent);
                } else {
                    d.outcome = DecisionOutcome::NeedsConfirm;
                }
                break;
            case AutonomyLevel::Auto:
                if (d.codes.empty()) {
                    d.outcome = DecisionOutcome::GrantedVirtual;
                    d.codes.push_back("autonomy:auto_granted");
                    grantLook(intent);
                } else {
                    d.outcome = DecisionOutcome::NeedsConfirm;
                }
                break;
        }
    }
    journal_.push_back(d);
    while (journal_.size() > kMaxJournal) journal_.pop_front();
    return d;
}

bool DirectorSession::confirm(std::int64_t id, std::int64_t nowMs) {
    Decision* d = findMutable(id);
    if (!d || d->outcome != DecisionOutcome::NeedsConfirm) return false;
    if (nowMs - d->atMs > cfg_.vetoWindowMs) {
        d->codes.push_back("autonomy:confirm_expired");
        return false;
    }
    d->outcome = DecisionOutcome::GrantedVirtual;
    d->codes.push_back("autonomy:operator_confirmed");
    ++confirms_;
    grantLook(d->intent);
    return true;
}

bool DirectorSession::veto(std::int64_t id, std::int64_t nowMs) {
    Decision* d = findMutable(id);
    if (!d) return false;
    if (d->outcome == DecisionOutcome::EmergencyGranted) return false;
    if (d->outcome == DecisionOutcome::Vetoed ||
        d->outcome == DecisionOutcome::BlockedOff ||
        d->outcome == DecisionOutcome::HeldBlackout)
        return false;
    if (nowMs - d->atMs > cfg_.vetoWindowMs) {
        d->codes.push_back("autonomy:veto_expired");
        return false;
    }
    const bool hadGranted = d->granted();
    d->outcome = DecisionOutcome::Vetoed;
    d->codes.push_back("autonomy:operator_vetoed");
    ++vetoes_;
    if (hadGranted && undoStack_.size() > 1) {
        // Revert the virtual look to the previous granted intent.
        redoStack_.push_back(undoStack_.back());
        undoStack_.pop_back();
    } else if (hadGranted && undoStack_.size() == 1) {
        redoStack_.push_back(undoStack_.back());
        undoStack_.clear();
    }
    return true;
}

std::optional<d2::Intent> DirectorSession::undo() {
    if (undoStack_.size() <= 1) return std::nullopt;
    redoStack_.push_back(undoStack_.back());
    undoStack_.pop_back();
    return undoStack_.back();
}
std::optional<d2::Intent> DirectorSession::redo() {
    if (redoStack_.empty()) return std::nullopt;
    undoStack_.push_back(redoStack_.back());
    redoStack_.pop_back();
    return undoStack_.back();
}

void DirectorSession::teach(int feedback, d3::Situation19 kind,
                            const d2::Intent& look) {
    if (feedback == 0 || kind == d3::Situation19::Emergency) return;
    const double dir = feedback > 0 ? 1.0 : -1.0;
    // Decaying step: first feedback moves ~8%, the 50th ~1.5%.
    const double step = 0.08 / (1.0 + adapt_.feedbackCount / 12.0);
    // Learn toward/away from the look's character, not just "more".
    adapt_.intensityScale = d2::clampd(
        adapt_.intensityScale + dir * step * (look.intensity - 0.5) * 2.0,
        0.5, 1.25);
    adapt_.movementScale = d2::clampd(
        adapt_.movementScale + dir * step * (look.movementSpeed - 0.5) * 2.0,
        0.25, 1.5);
    adapt_.saturationScale = d2::clampd(
        adapt_.saturationScale + dir * step * (look.saturation - 0.5) * 2.0,
        0.5, 1.25);
    if (look.strobeHz > 0)
        adapt_.strobeAffinity =
            d2::clampd(adapt_.strobeAffinity + dir * step * 2.0, -1.0, 1.0);
    ++adapt_.feedbackCount;
}

d2::TasteProfile DirectorSession::adaptedTaste(const d2::TasteProfile& base) const {
    d2::TasteProfile t = base;
    t.intensityScale = d2::clampd(base.intensityScale * adapt_.intensityScale,
                                  0.2, 1.5);
    t.movementEnergy = d2::clampd(base.movementEnergy * adapt_.movementScale,
                                  0.0, 2.0);
    t.saturationScale = d2::clampd(base.saturationScale * adapt_.saturationScale,
                                   0.0, 2.0);
    // Teach can remove strobe permission, never restore it over the base.
    if (adapt_.strobeAffinity <= -0.6) t.strobeAllowed = false;
    return t;
}

double DirectorSession::acceptanceRate() const {
    // Beta(2,2) prior: no evidence = 0.5, evidence pulls smoothly.
    return (confirms_ + 2.0) / (confirms_ + vetoes_ + 4.0);
}
double DirectorSession::calibratedConfidence(double raw) const {
    const double r = d2::clamp01(raw);
    const double evidence = std::min(1.0, (confirms_ + vetoes_) / 20.0);
    // With evidence, pull raw confidence toward the acceptance rate;
    // without evidence, report raw unchanged (no invented calibration).
    return d2::clamp01(r * (1.0 - 0.4 * evidence) +
                       acceptanceRate() * 0.4 * evidence);
}

std::optional<Decision> DirectorSession::decision(std::int64_t id) const {
    for (const auto& d : journal_) if (d.id == id) return d;
    return std::nullopt;
}
std::string DirectorSession::explainDecision(std::int64_t id) const {
    auto d = decision(id);
    if (!d) return "Director4: unknown decision id.";
    return std::string("Director4 decision #") + std::to_string(d->id) + " " +
           d3::toString(d->kind) + " -> " + toString(d->outcome) + " (" +
           d2::join(d->codes, ", ") + "). Virtual output only.";
}
void DirectorSession::reset() {
    journal_.clear();
    undoStack_.clear();
    redoStack_.clear();
    adapt_ = TeachAdaptation{};
    confirms_ = vetoes_ = 0;
    takeover_ = false;
    nextId_ = 1;
}

} // namespace lumen::director4

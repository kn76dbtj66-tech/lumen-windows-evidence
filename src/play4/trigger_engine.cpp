// LUMEN play4 trigger engine + editor model. See trigger_engine.hpp.
#include "lumen/play4/trigger_engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::play4 {
namespace {
bool fin(double v) { return std::isfinite(v); }
std::string num(double v) {
    char b[64];
    std::snprintf(b, sizeof b, "%g", v);
    return b;
}
}  // namespace

std::string_view triggerKindName(TriggerKind k) noexcept {
    switch (k) {
        case TriggerKind::Manual: return "manual";
        case TriggerKind::Follow: return "follow";
        case TriggerKind::Timecode: return "timecode";
        case TriggerKind::Audio: return "audio";
    }
    return "manual";
}
bool triggerKindFromName(std::string_view n, TriggerKind& out) {
    for (auto k : {TriggerKind::Manual, TriggerKind::Follow,
                   TriggerKind::Timecode, TriggerKind::Audio})
        if (triggerKindName(k) == n) { out = k; return true; }
    return false;
}
std::string_view tcSourceName(TcSource s) noexcept {
    switch (s) {
        case TcSource::Mtc: return "mtc";
        case TcSource::Ltc: return "ltc";
        case TcSource::Internal: return "internal";
    }
    return "mtc";
}
bool tcSourceFromName(std::string_view n, TcSource& out) {
    for (auto s : {TcSource::Mtc, TcSource::Ltc, TcSource::Internal})
        if (tcSourceName(s) == n) { out = s; return true; }
    return false;
}

std::string CueTrigger::describe() const {
    std::string s = "cue " + num(cueNumber) + " " +
                    std::string(triggerKindName(kind));
    if (!enabled) s += " (disabled)";
    switch (kind) {
        case TriggerKind::Follow: s += " +" + num(followTime) + "s"; break;
        case TriggerKind::Timecode:
            s += " @" + num(timecodeSec) + "s " +
                 std::string(tcSourceName(tcSource));
            break;
        case TriggerKind::Audio:
            s += " band" + std::to_string(audioBand) + " thr " +
                 num(audioThreshold);
            break;
        case TriggerKind::Manual:
            if (!manualKey.empty()) s += " [" + manualKey + "]";
            break;
    }
    return s;
}

// ------------------------------------------------------------------ editor
void TriggerEngine::setCues(std::vector<CueInfo> cues) {
    cues_ = std::move(cues);
    std::sort(cues_.begin(), cues_.end(),
              [](const CueInfo& a, const CueInfo& b) { return a.number < b.number; });
    scheduleFollow();
}
const CueTrigger* TriggerEngine::triggerForCue(double cue) const {
    for (const auto& t : triggers_)
        if (std::abs(t.cueNumber - cue) < 1e-9) return &t;
    return nullptr;
}
const CueTrigger* TriggerEngine::triggerById(int id) const {
    for (const auto& t : triggers_)
        if (t.id == id) return &t;
    return nullptr;
}
TriggerStatus TriggerEngine::checkTrigger(const CueTrigger& t, int ignoreId) const {
    if (!fin(t.cueNumber) || t.cueNumber <= 0) return TriggerStatus::fail("bad cue number");
    bool known = cues_.empty();
    for (const auto& c : cues_) known = known || std::abs(c.number - t.cueNumber) < 1e-9;
    if (!known) return TriggerStatus::fail("cue " + num(t.cueNumber) + " not in sequence");
    for (const auto& o : triggers_)
        if (o.id != ignoreId && std::abs(o.cueNumber - t.cueNumber) < 1e-9)
            return TriggerStatus::fail("cue " + num(t.cueNumber) + " already has a trigger");
    if (!fin(t.followTime) || t.followTime < 0 || t.followTime > 3600)
        return TriggerStatus::fail("followTime out of range 0..3600");
    if (!fin(t.timecodeSec) || t.timecodeSec < 0 || t.timecodeSec >= 86400)
        return TriggerStatus::fail("timecodeSec out of range 0..86400");
    if (!fin(t.audioThreshold) || t.audioThreshold <= 0 || t.audioThreshold > 1)
        return TriggerStatus::fail("audioThreshold out of range (0,1]");
    if (t.audioBand < 0 || t.audioBand > 3) return TriggerStatus::fail("audioBand 0..3");
    if (!fin(t.audioRefractory) || t.audioRefractory < 0 || t.audioRefractory > 60)
        return TriggerStatus::fail("audioRefractory out of range 0..60");
    return TriggerStatus::success();
}
void TriggerEngine::pushUndo() {
    undo_.push_back(triggers_);
    if (undo_.size() > 100) undo_.erase(undo_.begin());
    redo_.clear();
}
TriggerStatus TriggerEngine::addTrigger(CueTrigger t) {
    if (auto s = checkTrigger(t, -1); !s) return s;
    pushUndo();
    t.id = nextId_++;
    triggers_.push_back(t);
    std::sort(triggers_.begin(), triggers_.end(),
              [](const CueTrigger& a, const CueTrigger& b) { return a.cueNumber < b.cueNumber; });
    scheduleFollow();
    return TriggerStatus::success();
}
TriggerStatus TriggerEngine::updateTrigger(const CueTrigger& t) {
    if (!triggerById(t.id)) return TriggerStatus::fail("unknown trigger id");
    if (auto s = checkTrigger(t, t.id); !s) return s;
    pushUndo();
    for (auto& o : triggers_) if (o.id == t.id) o = t;
    std::sort(triggers_.begin(), triggers_.end(),
              [](const CueTrigger& a, const CueTrigger& b) { return a.cueNumber < b.cueNumber; });
    scheduleFollow();
    return TriggerStatus::success();
}
TriggerStatus TriggerEngine::removeTrigger(int id) {
    if (!triggerById(id)) return TriggerStatus::fail("unknown trigger id");
    pushUndo();
    std::erase_if(triggers_, [&](const CueTrigger& t) { return t.id == id; });
    scheduleFollow();
    return TriggerStatus::success();
}
TriggerStatus TriggerEngine::setEnabled(int id, bool on) {
    const auto* t = triggerById(id);
    if (!t) return TriggerStatus::fail("unknown trigger id");
    CueTrigger copy = *t;
    copy.enabled = on;
    return updateTrigger(copy);
}
TriggerStatus TriggerEngine::cycleKind(int id) {
    const auto* t = triggerById(id);
    if (!t) return TriggerStatus::fail("unknown trigger id");
    CueTrigger copy = *t;
    copy.kind = static_cast<TriggerKind>((static_cast<int>(copy.kind) + 1) % 4);
    return updateTrigger(copy);
}
TriggerStatus TriggerEngine::adjustValue(int id, double delta) {
    const auto* t = triggerById(id);
    if (!t) return TriggerStatus::fail("unknown trigger id");
    if (!fin(delta)) return TriggerStatus::fail("bad delta");
    CueTrigger copy = *t;
    switch (copy.kind) {
        case TriggerKind::Follow:
            copy.followTime = std::clamp(copy.followTime + delta, 0.0, 3600.0); break;
        case TriggerKind::Timecode:
            copy.timecodeSec = std::clamp(copy.timecodeSec + delta, 0.0, 86399.0); break;
        case TriggerKind::Audio:
            copy.audioThreshold = std::clamp(copy.audioThreshold + delta, 0.05, 1.0); break;
        case TriggerKind::Manual: return TriggerStatus::fail("manual has no value");
    }
    return updateTrigger(copy);
}
bool TriggerEngine::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(triggers_);
    triggers_ = undo_.back();
    undo_.pop_back();
    scheduleFollow();
    return true;
}
bool TriggerEngine::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(triggers_);
    triggers_ = redo_.back();
    redo_.pop_back();
    scheduleFollow();
    return true;
}
std::string TriggerEngine::validate() const {
    for (const auto& t : triggers_)
        if (auto s = checkTrigger(t, t.id); !s) return s.error;
    return {};
}

// ----------------------------------------------------------------- runtime
double TriggerEngine::nextCue() const {
    for (const auto& c : cues_)
        if (c.number > currentCue_ + 1e-9) return c.number;
    return -1.0;
}
void TriggerEngine::scheduleFollow() {
    followDeadline_ = -1.0;
    if (!armed_) return;
    const double nxt = nextCue();
    if (nxt < 0) return;
    const CueTrigger* t = triggerForCue(nxt);
    if (!t || !t->enabled || t->kind != TriggerKind::Follow) return;
    double base = currentFiredAt_;
    for (const auto& c : cues_)
        if (std::abs(c.number - currentCue_) < 1e-9) base += c.fadeIn;
    followDeadline_ = base + t->followTime;
}
void TriggerEngine::arm(double now) {
    armed_ = true;
    now_ = now;
    if (currentCue_ < 0 && !cues_.empty()) {
        // Arming with nothing fired: follow base is the arm instant, and the
        // first cue is "next" (a follow first cue fires followTime after arm
        // only if it has a trigger; normally cue 1 is manual).
        currentFiredAt_ = now;
    }
    scheduleFollow();
}
void TriggerEngine::disarm() { armed_ = false; followDeadline_ = -1.0; }
void TriggerEngine::reset(double now, double currentCue) {
    now_ = now;
    currentCue_ = currentCue;
    currentFiredAt_ = now;
    lastTc_ = -1.0;
    tcConsistent_ = 0;
    tcLocked_ = false;
    audioAbove_ = false;
    lastOnsetAt_ = -1e18;
    history_.clear();
    scheduleFollow();
}
void TriggerEngine::notifyCueFired(double cue, double now) {
    currentCue_ = cue;
    currentFiredAt_ = now;
    now_ = now;
    scheduleFollow();
}
std::vector<TriggerEvent> TriggerEngine::fire(const CueTrigger& t, double now,
                                              bool overrideGo, std::string detail) {
    if (onFire && !onFire(t.cueNumber)) return {};  // vetoed: stay armed
    TriggerEvent ev{t.cueNumber, t.kind, now, overrideGo, std::move(detail)};
    history_.push_back(ev);
    if (history_.size() > 200) history_.erase(history_.begin());
    notifyCueFired(t.cueNumber, now);
    return {ev};
}
std::vector<TriggerEvent> TriggerEngine::tick(double now) {
    now_ = now;
    if (!armed_ || followDeadline_ < 0 || now < followDeadline_) return {};
    const CueTrigger* t = triggerForCue(nextCue());
    if (!t || !t->enabled || t->kind != TriggerKind::Follow) {
        followDeadline_ = -1.0;
        return {};
    }
    CueTrigger copy = *t;
    return fire(copy, now, false,
                "follow +" + num(copy.followTime) + "s after fade");
}
std::vector<TriggerEvent> TriggerEngine::manualGo(double now) {
    now_ = now;
    if (!armed_) return {};
    const CueTrigger* t = triggerForCue(nextCue());
    if (!t || !t->enabled || t->kind != TriggerKind::Manual) return {};
    return fire(*t, now, false, "manual GO");
}
std::vector<TriggerEvent> TriggerEngine::manualOverride(double now) {
    now_ = now;
    if (!armed_) return {};
    const double nxt = nextCue();
    if (nxt < 0) return {};
    const CueTrigger* t = triggerForCue(nxt);
    CueTrigger synth;
    synth.cueNumber = nxt;
    synth.kind = t ? t->kind : TriggerKind::Manual;
    return fire(t ? *t : synth, now, true, "manual override GO");
}
std::vector<TriggerEvent> TriggerEngine::feedTimecode(TcSource src, double tcSec,
                                                      double now) {
    now_ = now;
    if (!fin(tcSec) || tcSec < 0 || tcSec >= 86400) return {};
    // Lock estimation on the simulated stream: consistent advance (TC delta
    // ~= wall delta, same source, no long dropout) builds lock; a jump or
    // source switch drops it and this feed only re-seeds.
    const double dtWall = now - lastTcFeedAt_;
    const double dtTc = tcSec - lastTc_;
    bool consistent = lastTc_ >= 0 && src == lastTcSource_ && dtWall > 0 &&
                      dtWall <= 1.0 && dtTc >= 0 &&
                      std::abs(dtTc - dtWall) <= 0.25 + 0.1 * dtWall;
    if (consistent) ++tcConsistent_; else tcConsistent_ = 0;
    tcLocked_ = tcConsistent_ >= 1;  // 2 feeds total (seed + consistent)
    const double prevTc = lastTc_;
    lastTc_ = tcSec;
    lastTcFeedAt_ = now;
    lastTcSource_ = src;
    if (!armed_ || !tcLocked_ || prevTc < 0) return {};
    const CueTrigger* t = triggerForCue(nextCue());
    if (!t || !t->enabled || t->kind != TriggerKind::Timecode) return {};
    if (t->tcSource != src) return {};
    // Fire on crossing; seek-back (prevTc > tcSec) never fires and re-arms
    // naturally because the next crossing is evaluated against the new prev.
    if (prevTc < t->timecodeSec && tcSec >= t->timecodeSec)
        return fire(*t, now, false,
                    std::string(tcSourceName(src)) + " TC " + num(tcSec) +
                        "s crossed " + num(t->timecodeSec) + "s");
    return {};
}
std::vector<TriggerEvent> TriggerEngine::feedAudio(const double levels[4],
                                                   double now) {
    now_ = now;
    const CueTrigger* t = armed_ ? triggerForCue(nextCue()) : nullptr;
    const int band = (t && t->kind == TriggerKind::Audio) ? t->audioBand : 3;
    const double level = std::clamp(fin(levels[band]) ? levels[band] : 0.0, 0.0, 1.0);
    lastAudio_ = level;
    if (!t || !t->enabled || t->kind != TriggerKind::Audio) {
        audioAbove_ = false;
        return {};
    }
    const double thr = t->audioThreshold;
    if (level < thr - 0.1) audioAbove_ = false;  // hysteresis re-arm
    const bool onset = !audioAbove_ && level >= thr;
    if (level >= thr) audioAbove_ = true;
    if (!onset || now - lastOnsetAt_ < t->audioRefractory) return {};
    lastOnsetAt_ = now;
    return fire(*t, now, false,
                "audio onset band" + std::to_string(band) + " " + num(level) +
                    " >= " + num(thr));
}
std::string TriggerEngine::describeState(double now) const {
    std::string s = armed_ ? "armed" : "disarmed";
    s += " current=" + num(currentCue_) + " next=" + num(nextCue());
    if (followDeadline_ >= 0)
        s += " followIn=" + num(std::max(0.0, followDeadline_ - now)) + "s";
    s += tcLocked_ ? " tc=locked@" + num(lastTc_) + "s" : " tc=unlocked";
    s += " triggers=" + std::to_string(triggers_.size()) +
         " fired=" + std::to_string(history_.size());
    return s;
}
}  // namespace lumen::play4

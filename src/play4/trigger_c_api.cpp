// C ABI over lumen::play4::TriggerEngine. See trigger_c_api.h.
#include "lumen/play4/trigger_c_api.h"

#include <cstdio>
#include <cstring>
#include <string>

#include "lumen/play4/trigger_engine.hpp"

using namespace lumen::play4;

struct LumenTriggers {
    TriggerEngine eng;
    std::string error;
};

namespace {
int put(const std::string& s, char* buf, int cap) {
    if (!buf || cap <= 0) return -1;
    const int n = static_cast<int>(std::min(s.size(), static_cast<std::size_t>(cap - 1)));
    std::memcpy(buf, s.data(), n);
    buf[n] = 0;
    return n;
}
std::string num(double v) {
    char b[64];
    std::snprintf(b, sizeof b, "%g", v);
    return b;
}
std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') o += '\\';
        if (c >= 0x20) o += c;
    }
    return o;
}
int wrap(LumenTriggers* t, const TriggerStatus& s) {
    if (!t) return 0;
    t->error = s.ok ? "" : s.error;
    return s.ok ? 1 : 0;
}
double fired(const std::vector<TriggerEvent>& ev) {
    return ev.empty() ? -1.0 : ev.front().cueNumber;
}
TriggerKind kindOf(int k) {
    return (k >= 0 && k <= 3) ? static_cast<TriggerKind>(k) : TriggerKind::Manual;
}
TcSource srcOf(int s) {
    return (s >= 0 && s <= 2) ? static_cast<TcSource>(s) : TcSource::Mtc;
}
}  // namespace

extern "C" {

LumenTriggers* lumen_triggers_create_demo(void) {
    auto* t = new LumenTriggers();
    t->eng.setCues({{1, "House", 3.0}, {2, "Opening", 2.0}, {3, "Finale", 1.0}});
    CueTrigger a; a.cueNumber = 1; a.kind = TriggerKind::Manual; a.manualKey = "GO";
    CueTrigger b; b.cueNumber = 2; b.kind = TriggerKind::Follow; b.followTime = 2.0;
    CueTrigger c; c.cueNumber = 3; c.kind = TriggerKind::Timecode;
    c.timecodeSec = 10.0; c.tcSource = TcSource::Mtc;
    t->eng.addTrigger(a);
    t->eng.addTrigger(b);
    t->eng.addTrigger(c);
    return t;
}
void lumen_triggers_destroy(LumenTriggers* t) { delete t; }

int lumen_triggers_set_cues_csv(LumenTriggers* t, const char* csv) {
    if (!t || !csv) return 0;
    std::vector<CueInfo> cues;
    const char* p = csv;
    while (*p) {
        char* end = nullptr;
        const double n = std::strtod(p, &end);
        if (end == p) { t->error = "bad cues csv"; return 0; }
        double fade = 0.0;
        p = end;
        if (*p == ':') { fade = std::strtod(p + 1, &end); p = end; }
        cues.push_back({n, "", fade});
        if (*p == ',') ++p;
    }
    if (cues.empty()) { t->error = "empty cues"; return 0; }
    t->eng.setCues(std::move(cues));
    t->error.clear();
    return 1;
}
int lumen_triggers_add(LumenTriggers* t, double cue, int kind) {
    if (!t) return 0;
    CueTrigger tr;
    tr.cueNumber = cue;
    tr.kind = kindOf(kind);
    return wrap(t, t->eng.addTrigger(tr));
}
int lumen_triggers_remove(LumenTriggers* t, int id) {
    return t ? wrap(t, t->eng.removeTrigger(id)) : 0;
}
int lumen_triggers_cycle_kind(LumenTriggers* t, int id) {
    return t ? wrap(t, t->eng.cycleKind(id)) : 0;
}
int lumen_triggers_adjust(LumenTriggers* t, int id, double delta) {
    return t ? wrap(t, t->eng.adjustValue(id, delta)) : 0;
}
int lumen_triggers_set_enabled(LumenTriggers* t, int id, int on) {
    return t ? wrap(t, t->eng.setEnabled(id, on != 0)) : 0;
}
int lumen_triggers_set_tc_source(LumenTriggers* t, int id, int source) {
    if (!t) return 0;
    const auto* cur = t->eng.triggerById(id);
    if (!cur) { t->error = "unknown trigger id"; return 0; }
    CueTrigger copy = *cur;
    copy.tcSource = srcOf(source);
    return wrap(t, t->eng.updateTrigger(copy));
}
int lumen_triggers_set_audio_band(LumenTriggers* t, int id, int band) {
    if (!t) return 0;
    const auto* cur = t->eng.triggerById(id);
    if (!cur) { t->error = "unknown trigger id"; return 0; }
    CueTrigger copy = *cur;
    copy.audioBand = band;
    return wrap(t, t->eng.updateTrigger(copy));
}
int lumen_triggers_undo(LumenTriggers* t) { return t && t->eng.undo() ? 1 : 0; }
int lumen_triggers_redo(LumenTriggers* t) { return t && t->eng.redo() ? 1 : 0; }

void lumen_triggers_arm(LumenTriggers* t, double now) { if (t) t->eng.arm(now); }
void lumen_triggers_disarm(LumenTriggers* t) { if (t) t->eng.disarm(); }
void lumen_triggers_reset(LumenTriggers* t, double now, double current) {
    if (t) t->eng.reset(now, current);
}
void lumen_triggers_notify_fired(LumenTriggers* t, double cue, double now) {
    if (t) t->eng.notifyCueFired(cue, now);
}
double lumen_triggers_tick(LumenTriggers* t, double now) {
    return t ? fired(t->eng.tick(now)) : -1.0;
}
double lumen_triggers_manual_go(LumenTriggers* t, double now) {
    return t ? fired(t->eng.manualGo(now)) : -1.0;
}
double lumen_triggers_manual_override(LumenTriggers* t, double now) {
    return t ? fired(t->eng.manualOverride(now)) : -1.0;
}
double lumen_triggers_feed_tc(LumenTriggers* t, int source, double tc, double now) {
    return t ? fired(t->eng.feedTimecode(srcOf(source), tc, now)) : -1.0;
}
double lumen_triggers_feed_audio(LumenTriggers* t, double b0, double b1,
                                 double b2, double b3, double now) {
    if (!t) return -1.0;
    const double levels[4] = {b0, b1, b2, b3};
    return fired(t->eng.feedAudio(levels, now));
}
int lumen_triggers_state_json(LumenTriggers* t, double now, char* buf, int cap) {
    if (!t) return put("{}", buf, cap);
    const auto& e = t->eng;
    std::string s = "{\"armed\":" + std::string(e.armed() ? "true" : "false") +
        ",\"currentCue\":" + num(e.currentCue()) +
        ",\"nextCue\":" + num(e.nextCue()) +
        ",\"followDeadline\":" + num(e.followDeadline()) +
        ",\"followIn\":" + num(e.followDeadline() >= 0
                                   ? std::max(0.0, e.followDeadline() - now) : -1) +
        ",\"tcLocked\":" + std::string(e.tcLocked() ? "true" : "false") +
        ",\"lastTc\":" + num(e.lastTc()) +
        ",\"lastAudio\":" + num(e.lastAudioLevel()) +
        ",\"canUndo\":" + std::string(e.canUndo() ? "true" : "false") +
        ",\"canRedo\":" + std::string(e.canRedo() ? "true" : "false") +
        ",\"describe\":\"" + esc(e.describeState(now)) + "\",\"triggers\":[";
    bool first = true;
    for (const auto& tr : e.triggers()) {
        if (!first) s += ",";
        first = false;
        s += "{\"id\":" + std::to_string(tr.id) +
             ",\"cue\":" + num(tr.cueNumber) +
             ",\"kind\":\"" + std::string(triggerKindName(tr.kind)) + "\"" +
             ",\"enabled\":" + std::string(tr.enabled ? "true" : "false") +
             ",\"followTime\":" + num(tr.followTime) +
             ",\"timecodeSec\":" + num(tr.timecodeSec) +
             ",\"tcSource\":\"" + std::string(tcSourceName(tr.tcSource)) + "\"" +
             ",\"audioThreshold\":" + num(tr.audioThreshold) +
             ",\"audioBand\":" + std::to_string(tr.audioBand) +
             ",\"label\":\"" + esc(tr.describe()) + "\"}";
    }
    s += "],\"history\":[";
    const auto hist = e.history();
    first = true;
    for (std::size_t i = hist.size() > 8 ? hist.size() - 8 : 0; i < hist.size(); ++i) {
        if (!first) s += ",";
        first = false;
        s += "{\"cue\":" + num(hist[i].cueNumber) + ",\"kind\":\"" +
             std::string(triggerKindName(hist[i].kind)) + "\",\"at\":" +
             num(hist[i].at) + ",\"override\":" +
             std::string(hist[i].overrideGo ? "true" : "false") +
             ",\"detail\":\"" + esc(hist[i].detail) + "\"}";
    }
    s += "]}";
    return put(s, buf, cap);
}
int lumen_triggers_last_error(LumenTriggers* t, char* buf, int cap) {
    return put(t ? t->error : "null", buf, cap);
}
}  // extern "C"

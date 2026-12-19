// Stateful blind-programmer session over lumen::blinddiff (see
// blinddiff_c.h). TX OFF: edits land in the blind buffer only; the
// merged state is a value the UI may apply via the engine programmer
// API, this module never touches output.
#include "lumen/blinddiff/blinddiff_c.h"
#include "lumen/blinddiff/blinddiff.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace lumen::blinddiff;

struct LumenBlinddiff {
    struct Snapshot {
        ProgrammerState live, blind;
        MergePolicy policy;
        bool captured = false;
    };
    ProgrammerState live, blind;
    MergePolicy policy;
    bool captured = false;
    std::vector<Snapshot> undoStack, redoStack;
    void pushUndo() {
        undoStack.push_back({live, blind, policy, captured});
        if (undoStack.size() > 64) undoStack.erase(undoStack.begin());
        redoStack.clear();
    }
    Snapshot snap() const { return {live, blind, policy, captured}; }
    void restore(Snapshot&& s) {
        live = std::move(s.live); blind = std::move(s.blind);
        policy = std::move(s.policy); captured = s.captured;
    }
};

namespace {
int writeOut(const std::string& text, char* buf, int cap) {
    const int need = static_cast<int>(text.size()) + 1;
    if (!buf || cap < need) return -need;
    std::memcpy(buf, text.c_str(), need);
    return static_cast<int>(text.size());
}
void setErr(char* err, int cap, const std::string& msg) {
    if (err && cap > 0) std::snprintf(err, cap, "%s", msg.c_str());
}
bool validName(const char* s) {
    if (!s || !*s) return false;
    const std::size_t n = std::strlen(s);
    if (n > 64) return false;
    for (std::size_t i = 0; i < n; ++i) {
        const char c = s[i];
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                        (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!ok) return false;
    }
    return true;
}
bool validValue(double v) { return std::isfinite(v) && v >= 0.0 && v <= 1.0; }
std::string num(double v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.6g", v);
    return b;
}
const char* kindName(ChangeKind k) {
    return k == ChangeKind::Added ? "added"
           : k == ChangeKind::Removed ? "removed" : "changed";
}
const char* stratName(MergeStrategy s) {
    return s == MergeStrategy::KeepLive ? "keep-live"
           : s == MergeStrategy::KeepBlind ? "keep-blind" : "per-attribute";
}
struct Computed {
    Diff diff;
    MergePlan plan;
    VirtualApplyResult applied;
};
Computed compute(const LumenBlinddiff& s) {
    Computed c;
    c.diff = compute_diff(s.live, s.blind);
    c.plan = make_merge_plan(c.diff, s.policy);
    c.applied = apply_to_virtual(s.live, c.plan);
    return c;
}
}  // namespace

extern "C" {

int lumen_blinddiff_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    ProgrammerState live{{{"wash1", "dimmer"}, 80}, {{"wash1", "red"}, 255}};
    ProgrammerState blind{{{"wash1", "dimmer"}, 50}, {{"spot2", "pan"}, 120}};
    Diff d = compute_diff(live, blind);
    MergePolicy pol; pol.strategy = MergeStrategy::PerAttribute;
    pol.per_attribute[{"wash1", "dimmer"}] = Side::Blind;
    auto plan = make_merge_plan(d, pol);
    auto applied = apply_to_virtual(live, plan);
    auto dec = decode_diff(encode_diff(d));
    out[0] = static_cast<double>(d.entries.size());
    out[1] = applied.state[{"wash1", "dimmer"}] == 50 ? 1 : 0;
    out[2] = static_cast<double>(applied.unresolved_conflicts.size());
    out[3] = dec && dec.diff == d ? 1 : 0;
    MergePolicy keep; keep.strategy = MergeStrategy::KeepBlind;
    auto full = apply_to_virtual(live, make_merge_plan(d, keep));
    out[4] = full.state.count({"spot2", "pan"}) ? 1 : 0;
    out[5] = full.state.count({"wash1", "red"}) ? 0 : 1;
    out[6] = compute_diff(live, live).entries.empty() ? 1 : 0;
    return 7;
}

LumenBlinddiff* lumen_blinddiff_create(void) { return new LumenBlinddiff(); }
void lumen_blinddiff_destroy(LumenBlinddiff* s) { delete s; }

int lumen_blinddiff_begin_capture(LumenBlinddiff* s) {
    if (!s) return 0;
    s->pushUndo();
    s->live.clear(); s->blind.clear();
    s->policy = MergePolicy{};
    s->policy.strategy = MergeStrategy::PerAttribute;
    s->captured = false;
    return 1;
}
int lumen_blinddiff_add_live(LumenBlinddiff* s, const char* fixture,
                             const char* attribute, double value,
                             char* err, int err_cap) {
    if (!s) return 0;
    if (!validName(fixture) || !validName(attribute)) {
        setErr(err, err_cap, "fixture/attribute name invalid"); return 0;
    }
    if (!validValue(value)) {
        setErr(err, err_cap, "value out of 0..1"); return 0;
    }
    const AttributeKey key{fixture, attribute};
    if (s->live.count(key)) {
        setErr(err, err_cap, "duplicate live entry"); return 0;
    }
    if (s->live.size() >= 16384) {
        setErr(err, err_cap, "too many programmer values (max 16384)");
        return 0;
    }
    s->live[key] = value;
    return 1;
}
int lumen_blinddiff_finish_capture(LumenBlinddiff* s) {
    if (!s) return 0;
    s->blind = s->live;
    s->captured = true;
    return 1;
}
int lumen_blinddiff_set_blind(LumenBlinddiff* s, const char* fixture,
                              const char* attribute, double value,
                              char* err, int err_cap) {
    if (!s) return 0;
    if (!s->captured) { setErr(err, err_cap, "no capture yet"); return 0; }
    if (!validName(fixture) || !validName(attribute)) {
        setErr(err, err_cap, "fixture/attribute name invalid"); return 0;
    }
    if (!validValue(value)) {
        setErr(err, err_cap, "value out of 0..1"); return 0;
    }
    const AttributeKey key{fixture, attribute};
    auto it = s->blind.find(key);
    if (it != s->blind.end() && it->second == value) return 1;
    s->pushUndo();
    s->blind[key] = value;
    return 1;
}
int lumen_blinddiff_remove_blind(LumenBlinddiff* s, const char* fixture,
                                 const char* attribute,
                                 char* err, int err_cap) {
    if (!s) return 0;
    if (!s->captured) { setErr(err, err_cap, "no capture yet"); return 0; }
    if (!validName(fixture) || !validName(attribute)) {
        setErr(err, err_cap, "fixture/attribute name invalid"); return 0;
    }
    const AttributeKey key{fixture, attribute};
    if (!s->blind.count(key)) {
        setErr(err, err_cap, "blind entry not present"); return 0;
    }
    s->pushUndo();
    s->blind.erase(key);
    return 1;
}
int lumen_blinddiff_reset_blind(LumenBlinddiff* s) {
    if (!s || !s->captured) return 0;
    s->pushUndo();
    s->blind = s->live;
    s->policy.per_attribute.clear();
    return 1;
}
int lumen_blinddiff_set_strategy(LumenBlinddiff* s, int strategy,
                                 char* err, int err_cap) {
    if (!s) return 0;
    if (strategy < 0 || strategy > 2) {
        setErr(err, err_cap, "strategy out of 0..2"); return 0;
    }
    const auto next = strategy == 0 ? MergeStrategy::KeepLive
                      : strategy == 1 ? MergeStrategy::KeepBlind
                                      : MergeStrategy::PerAttribute;
    if (s->policy.strategy == next) return 1;
    s->pushUndo();
    s->policy.strategy = next;
    return 1;
}
int lumen_blinddiff_resolve(LumenBlinddiff* s, const char* fixture,
                            const char* attribute, int side,
                            char* err, int err_cap) {
    if (!s) return 0;
    if (side != 0 && side != 1) {
        setErr(err, err_cap, "side must be 0 live / 1 blind"); return 0;
    }
    if (!validName(fixture) || !validName(attribute)) {
        setErr(err, err_cap, "fixture/attribute name invalid"); return 0;
    }
    const AttributeKey key{fixture, attribute};
    bool differs = false;
    for (const auto& e : compute_diff(s->live, s->blind).entries)
        if (e.key == key) differs = true;
    if (!differs) {
        setErr(err, err_cap, "entry does not differ live vs blind");
        return 0;
    }
    s->pushUndo();
    s->policy.strategy = MergeStrategy::PerAttribute;
    s->policy.per_attribute[key] = side == 0 ? Side::Live : Side::Blind;
    return 1;
}
int lumen_blinddiff_resolve_all(LumenBlinddiff* s, int side) {
    if (!s || (side != 0 && side != 1)) return 0;
    s->pushUndo();
    s->policy.strategy = MergeStrategy::PerAttribute;
    int n = 0;
    for (const auto& e : compute_diff(s->live, s->blind).entries) {
        s->policy.per_attribute[e.key] = side == 0 ? Side::Live : Side::Blind;
        ++n;
    }
    return n;
}
int lumen_blinddiff_undo(LumenBlinddiff* s) {
    if (!s || s->undoStack.empty()) return 0;
    s->redoStack.push_back(s->snap());
    s->restore(std::move(s->undoStack.back()));
    s->undoStack.pop_back();
    return 1;
}
int lumen_blinddiff_redo(LumenBlinddiff* s) {
    if (!s || s->redoStack.empty()) return 0;
    s->undoStack.push_back(s->snap());
    s->restore(std::move(s->redoStack.back()));
    s->redoStack.pop_back();
    return 1;
}
int lumen_blinddiff_can_undo(LumenBlinddiff* s) {
    return s && !s->undoStack.empty() ? 1 : 0;
}
int lumen_blinddiff_can_redo(LumenBlinddiff* s) {
    return s && !s->redoStack.empty() ? 1 : 0;
}

int lumen_blinddiff_state_json(LumenBlinddiff* s, char* buf, int cap) {
    if (!s) return 0;
    const Computed c = compute(*s);
    const int conflicts =
        static_cast<int>(c.applied.unresolved_conflicts.size());
    std::string o = "{\"captured\":";
    o += s->captured ? "true" : "false";
    o += ",\"strategy\":\""; o += stratName(s->policy.strategy); o += "\"";
    o += ",\"liveCount\":" + std::to_string(s->live.size());
    o += ",\"blindCount\":" + std::to_string(s->blind.size());
    o += ",\"diffCount\":" + std::to_string(c.diff.entries.size());
    o += ",\"conflicts\":" + std::to_string(conflicts);
    o += ",\"canApply\":";
    o += (s->captured && conflicts == 0) ? "true" : "false";
    o += ",\"canUndo\":";
    o += lumen_blinddiff_can_undo(s) ? "true" : "false";
    o += ",\"canRedo\":";
    o += lumen_blinddiff_can_redo(s) ? "true" : "false";
    o += ",\"diff\":[";
    bool first = true;
    for (const auto& p : c.plan.entries) {
        if (!first) o += ",";
        first = false;
        const DiffEntry& e = p.difference;
        o += "{\"fixture\":\"" + e.key.fixture + "\",\"attribute\":\"" +
             e.key.attribute + "\",\"kind\":\"" + kindName(e.kind) + "\"";
        o += ",\"live\":";
        o += e.live_value ? num(*e.live_value) : "null";
        o += ",\"blind\":";
        o += e.blind_value ? num(*e.blind_value) : "null";
        o += ",\"resolution\":";
        o += p.resolution
                 ? (*p.resolution == Side::Live ? "\"live\"" : "\"blind\"")
                 : "null";
        o += ",\"conflict\":";
        o += p.conflict ? "true" : "false";
        o += "}";
    }
    o += "],\"merged\":[";
    first = true;
    for (const auto& [key, value] : c.applied.state) {
        if (!first) o += ",";
        first = false;
        o += "{\"fixture\":\"" + key.fixture + "\",\"attribute\":\"" +
             key.attribute + "\",\"value\":" + num(value) + "}";
    }
    o += "]}";
    return writeOut(o, buf, cap);
}

int lumen_blinddiff_report(LumenBlinddiff* s, char* buf, int cap) {
    if (!s) return 0;
    const Computed c = compute(*s);
    std::string o = "Blind programmer diff (TX OFF)\nstrategy: ";
    o += stratName(s->policy.strategy);
    o += "\nlive " + std::to_string(s->live.size()) + " · blind " +
         std::to_string(s->blind.size()) + " · diff " +
         std::to_string(c.diff.entries.size()) + " · conflitti aperti " +
         std::to_string(c.applied.unresolved_conflicts.size()) + "\n";
    for (const auto& p : c.plan.entries) {
        const DiffEntry& e = p.difference;
        o += e.key.fixture + "." + e.key.attribute + " " + kindName(e.kind) +
             " live=" + (e.live_value ? num(*e.live_value) : std::string("-")) +
             " blind=" +
             (e.blind_value ? num(*e.blind_value) : std::string("-")) +
             (p.conflict ? " CONFLITTO"
                         : p.resolution
                               ? (*p.resolution == Side::Live ? " -> live"
                                                              : " -> blind")
                               : "") +
             "\n";
    }
    o += "--- LBD1 ---\n" + encode_diff(c.diff);
    return writeOut(o, buf, cap);
}

int lumen_blinddiff_summary(LumenBlinddiff* s, char* buf, int cap) {
    if (!s) return 0;
    const Computed c = compute(*s);
    std::string o;
    if (!s->captured) {
        o = "Blind programmer: nessuna cattura · TX OFF";
    } else {
        o = "Blind: live " + std::to_string(s->live.size()) + " · blind " +
            std::to_string(s->blind.size()) + " · diff " +
            std::to_string(c.diff.entries.size()) + " · conflitti " +
            std::to_string(c.applied.unresolved_conflicts.size()) +
            " · " + stratName(s->policy.strategy) + " · TX OFF";
    }
    return writeOut(o, buf, cap);
}

}  // extern "C"

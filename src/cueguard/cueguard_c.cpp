// Stateful C ABI over lumen::cueguard for the QML bridge (UI-core slice).
// Legacy mode: the guard owns one virtual CueList + SafetyProfile.
// Linked mode: CueListGuard projects the real cueedit list live and owns
// only safety attributes + profile. Every edit is a validated intent,
// findings come from the core evaluate() rules; linked undo/redo is the
// unified chronological history across list + guard edits (native
// snapshot stacks coordinated in the core). Model only, TX OFF.
#include "lumen/cueguard/cueguard_c.h"
#include "lumen/cueedit/cueedit.hpp"
#include "lumen/cueguard/cueguard.hpp"
#include "lumen/cueguard/cueguard_cueedit.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace lumen::cueguard;

struct Snapshot {
    CueList list;
    SafetyProfile profile;
};

bool copy_out(const std::string& s, char* out, int cap) {
    if (!out || cap <= 0) return false;
    const std::size_t n =
        std::min(s.size(), static_cast<std::size_t>(cap - 1));
    std::memcpy(out, s.data(), n);
    out[n] = '\0';
    return s.size() < static_cast<std::size_t>(cap);
}

std::string num(double v) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.17g", v);
    return buf;
}

bool clean_text(const std::string& s, std::size_t max_len) {
    if (s.size() > max_len) return false;
    for (const unsigned char ch : s)
        if (ch < 0x20 || ch == 0x7f) return false;
    return true;
}

bool in_range(double v, double lo, double hi) {
    return std::isfinite(v) && v >= lo && v <= hi;
}

const char* mode_name(GuardMode m) {
    return m == GuardMode::block ? "block" : "warn";
}
const char* severity_name(Severity s) {
    return s == Severity::blocked ? "blocked" : "warning";
}
} // namespace

struct lumen_cueguard_guard {
    lumen::cueguard::CueList list;
    lumen::cueguard::SafetyProfile profile;
    lumen::cueguard::CueListGuard linked;
    bool linked_mode = false;
    std::vector<Snapshot> undo_stack;
    std::vector<Snapshot> redo_stack;
    std::string error;

    lumen_cueguard_guard() {
        list.id = "guard";
        list.name = "Cue safety guard";
    }
    int fail(const char* msg) {
        error = msg;
        return 0;
    }
    // Record pre-edit state; call only after validation passed.
    void push_undo() {
        undo_stack.push_back({list, profile});
        if (undo_stack.size() > 100) undo_stack.erase(undo_stack.begin());
        redo_stack.clear();
        error.clear();
    }
    bool valid_index(int i) const {
        return i >= 0 && i < static_cast<int>(list.cues.size());
    }
    int cue_count() const {
        return linked_mode
                   ? static_cast<int>(linked.editor()->size())
                   : static_cast<int>(list.cues.size());
    }
    bool index_ok(int i) const { return i >= 0 && i < cue_count(); }
    Evaluation evaluation() const {
        return linked_mode ? linked.evaluate()
                           : evaluate(list, profile);
    }
    const SafetyProfile& active_profile() const {
        return linked_mode ? linked.profile() : profile;
    }
    int fail_linked_list() {
        return fail("lista reale cueedit: modifica la cue list dal "
                    "pannello cue list, la guardia la segue");
    }
};

extern "C" {

lumen_cueguard_guard* lumen_cueguard_create(void) {
    return new lumen_cueguard_guard();
}
void lumen_cueguard_destroy(lumen_cueguard_guard* g) { delete g; }

int lumen_cueguard_attach_editor(lumen_cueguard_guard* g,
                                 const void* editor_core) {
    if (!g) return 0;
    if (!editor_core) return g->fail("editor cueedit non disponibile");
    // Mutable: unified undo dispatches into the editor history and the
    // guard installs its history observer (see cueguard_cueedit.hpp).
    auto* editor = static_cast<lumen::cueedit::CueListEditor*>(
        const_cast<void*>(editor_core));
    if (g->linked_mode && g->linked.editor() == editor) {
        g->error.clear();
        return 1;
    }
    g->linked.attach(editor);
    g->linked_mode = true;
    // The virtual model is gone for good: no stale list to fall back to.
    g->list.cues.clear();
    g->undo_stack.clear();
    g->redo_stack.clear();
    g->error.clear();
    return 1;
}
int lumen_cueguard_detach_editor(lumen_cueguard_guard* g) {
    if (!g) return 0;
    g->linked.detach();
    g->linked_mode = false;
    g->error.clear();
    return 1;
}
int lumen_cueguard_linked(const lumen_cueguard_guard* g) {
    return g && g->linked_mode ? 1 : 0;
}

int lumen_cueguard_add_cue(lumen_cueguard_guard* g, const char* id,
                           const char* name, double fade_in_s,
                           double fade_out_s, double strobe_hz,
                           double intensity_peak, int blackout) {
    if (!g) return 0;
    if (g->linked_mode) return g->fail_linked_list();
    if (!id || !name) return g->fail("id/nome cue mancanti");
    const std::string sid = id, sname = name;
    if (sid.empty() || !clean_text(sid, 64))
        return g->fail("id cue non valido (1-64 caratteri, no controlli)");
    if (!clean_text(sname, 128))
        return g->fail("nome cue non valido (max 128, no controlli)");
    for (const auto& c : g->list.cues)
        if (c.id == sid) return g->fail("id cue gia' presente");
    if (!in_range(fade_in_s, 0, 3600) || !in_range(fade_out_s, 0, 3600))
        return g->fail("fade fuori range [0,3600]s");
    if (!in_range(strobe_hz, 0, 100))
        return g->fail("strobo fuori range [0,100]Hz");
    if (!in_range(intensity_peak, 0, 1))
        return g->fail("intensita' fuori range [0,1]");
    g->push_undo();
    Cue cue;
    cue.id = sid;
    cue.name = sname;
    cue.fade_in_s = fade_in_s;
    cue.fade_out_s = fade_out_s;
    cue.strobe_hz = strobe_hz;
    cue.intensity_peak = intensity_peak;
    cue.blackout = blackout != 0;
    g->list.cues.push_back(std::move(cue));
    return 1;
}

int lumen_cueguard_remove_cue(lumen_cueguard_guard* g, int index) {
    if (!g) return 0;
    if (g->linked_mode) return g->fail_linked_list();
    if (!g->valid_index(index)) return g->fail("indice cue fuori range");
    g->push_undo();
    g->list.cues.erase(g->list.cues.begin() + index);
    return 1;
}

int lumen_cueguard_set_strobe(lumen_cueguard_guard* g, int index,
                              double strobe_hz) {
    if (!g) return 0;
    if (!g->index_ok(index)) return g->fail("indice cue fuori range");
    if (!in_range(strobe_hz, 0, 100))
        return g->fail("strobo fuori range [0,100]Hz");
    if (g->linked_mode) {
        if (!g->linked.set_strobe(static_cast<std::size_t>(index),
                                  strobe_hz))
            return g->fail("strobo rifiutato dal core");
        g->error.clear();
        return 1;
    }
    g->push_undo();
    g->list.cues[static_cast<std::size_t>(index)].strobe_hz = strobe_hz;
    return 1;
}

int lumen_cueguard_set_intensity(lumen_cueguard_guard* g, int index,
                                 double intensity_peak) {
    if (!g) return 0;
    if (!g->index_ok(index)) return g->fail("indice cue fuori range");
    if (!in_range(intensity_peak, 0, 1))
        return g->fail("intensita' fuori range [0,1]");
    if (g->linked_mode) {
        if (!g->linked.set_intensity(static_cast<std::size_t>(index),
                                     intensity_peak))
            return g->fail("intensita' rifiutata dal core");
        g->error.clear();
        return 1;
    }
    g->push_undo();
    g->list.cues[static_cast<std::size_t>(index)].intensity_peak =
        intensity_peak;
    return 1;
}

int lumen_cueguard_set_fade(lumen_cueguard_guard* g, int index,
                            double fade_in_s, double fade_out_s) {
    if (!g) return 0;
    if (g->linked_mode) return g->fail_linked_list();
    if (!g->valid_index(index)) return g->fail("indice cue fuori range");
    if (!in_range(fade_in_s, 0, 3600) || !in_range(fade_out_s, 0, 3600))
        return g->fail("fade fuori range [0,3600]s");
    g->push_undo();
    auto& cue = g->list.cues[static_cast<std::size_t>(index)];
    cue.fade_in_s = fade_in_s;
    cue.fade_out_s = fade_out_s;
    return 1;
}

int lumen_cueguard_set_blackout(lumen_cueguard_guard* g, int index,
                                int blackout) {
    if (!g) return 0;
    if (!g->index_ok(index)) return g->fail("indice cue fuori range");
    if (g->linked_mode) {
        if (!g->linked.set_blackout(static_cast<std::size_t>(index),
                                    blackout != 0))
            return g->fail("blackout rifiutato dal core");
        g->error.clear();
        return 1;
    }
    g->push_undo();
    g->list.cues[static_cast<std::size_t>(index)].blackout = blackout != 0;
    return 1;
}

int lumen_cueguard_set_profile(lumen_cueguard_guard* g,
                               double max_flashes_per_second,
                               double intensity_jump_threshold,
                               int strobe_mode, int rapid_sequence_mode,
                               int blackout_mode, int intensity_jump_mode) {
    if (!g) return 0;
    if (!std::isfinite(max_flashes_per_second) ||
        max_flashes_per_second <= 0 || max_flashes_per_second > 60)
        return g->fail("limite flash fuori range (0,60]/s");
    if (!in_range(intensity_jump_threshold, 0, 1))
        return g->fail("soglia salto intensita' fuori range [0,1]");
    const int modes[4] = {strobe_mode, rapid_sequence_mode, blackout_mode,
                          intensity_jump_mode};
    for (const int m : modes)
        if (m != 0 && m != 1) return g->fail("modo guardia non valido");
    if (g->linked_mode) {
        SafetyProfile p = g->linked.profile();
        p.max_flashes_per_second = max_flashes_per_second;
        p.intensity_jump_threshold = intensity_jump_threshold;
        p.strobe_mode = strobe_mode ? GuardMode::block : GuardMode::warn;
        p.rapid_sequence_mode =
            rapid_sequence_mode ? GuardMode::block : GuardMode::warn;
        p.blackout_mode = blackout_mode ? GuardMode::block : GuardMode::warn;
        p.intensity_jump_mode =
            intensity_jump_mode ? GuardMode::block : GuardMode::warn;
        if (!g->linked.set_profile(p))
            return g->fail("profilo rifiutato dal core");
        g->error.clear();
        return 1;
    }
    g->push_undo();
    g->profile.max_flashes_per_second = max_flashes_per_second;
    g->profile.intensity_jump_threshold = intensity_jump_threshold;
    g->profile.strobe_mode =
        strobe_mode ? GuardMode::block : GuardMode::warn;
    g->profile.rapid_sequence_mode =
        rapid_sequence_mode ? GuardMode::block : GuardMode::warn;
    g->profile.blackout_mode =
        blackout_mode ? GuardMode::block : GuardMode::warn;
    g->profile.intensity_jump_mode =
        intensity_jump_mode ? GuardMode::block : GuardMode::warn;
    return 1;
}

int lumen_cueguard_count(const lumen_cueguard_guard* g) {
    return g ? g->cue_count() : -1;
}
int lumen_cueguard_blocked(const lumen_cueguard_guard* g) {
    return g ? (g->evaluation().blocked ? 1 : 0) : -1;
}
int lumen_cueguard_finding_count(const lumen_cueguard_guard* g) {
    return g ? static_cast<int>(g->evaluation().findings.size()) : -1;
}
int lumen_cueguard_warning_count(const lumen_cueguard_guard* g) {
    if (!g) return -1;
    int n = 0;
    for (const auto& f : g->evaluation().findings)
        if (f.severity == Severity::warning) ++n;
    return n;
}
int lumen_cueguard_can_undo(const lumen_cueguard_guard* g) {
    if (!g) return 0;
    return (g->linked_mode ? g->linked.can_undo()
                           : !g->undo_stack.empty()) ? 1 : 0;
}
int lumen_cueguard_can_redo(const lumen_cueguard_guard* g) {
    if (!g) return 0;
    return (g->linked_mode ? g->linked.can_redo()
                           : !g->redo_stack.empty()) ? 1 : 0;
}
int lumen_cueguard_undo(lumen_cueguard_guard* g) {
    if (!g) return 0;
    if (g->linked_mode) {
        if (!g->linked.undo()) return g->fail("niente da annullare");
        g->error.clear();
        return 1;
    }
    if (g->undo_stack.empty()) return g->fail("niente da annullare");
    g->redo_stack.push_back({g->list, g->profile});
    Snapshot s = std::move(g->undo_stack.back());
    g->undo_stack.pop_back();
    g->list = std::move(s.list);
    g->profile = s.profile;
    g->error.clear();
    return 1;
}
int lumen_cueguard_redo(lumen_cueguard_guard* g) {
    if (!g) return 0;
    if (g->linked_mode) {
        if (!g->linked.redo()) return g->fail("niente da ripetere");
        g->error.clear();
        return 1;
    }
    if (g->redo_stack.empty()) return g->fail("niente da ripetere");
    g->undo_stack.push_back({g->list, g->profile});
    Snapshot s = std::move(g->redo_stack.back());
    g->redo_stack.pop_back();
    g->list = std::move(s.list);
    g->profile = s.profile;
    g->error.clear();
    return 1;
}
int lumen_cueguard_undo_depth(const lumen_cueguard_guard* g) {
    if (!g) return -1;
    return g->linked_mode ? static_cast<int>(g->linked.undo_depth())
                          : static_cast<int>(g->undo_stack.size());
}
int lumen_cueguard_redo_depth(const lumen_cueguard_guard* g) {
    if (!g) return -1;
    return g->linked_mode ? static_cast<int>(g->linked.redo_depth())
                          : static_cast<int>(g->redo_stack.size());
}
int lumen_cueguard_undo_label(const lumen_cueguard_guard* g, char* out,
                              int cap) {
    if (!g) return 0;
    return copy_out(g->linked_mode ? g->linked.undo_label() : "", out, cap)
               ? 1
               : 0;
}
int lumen_cueguard_redo_label(const lumen_cueguard_guard* g, char* out,
                              int cap) {
    if (!g) return 0;
    return copy_out(g->linked_mode ? g->linked.redo_label() : "", out, cap)
               ? 1
               : 0;
}
void lumen_cueguard_clear_history(lumen_cueguard_guard* g) {
    if (!g) return;
    g->linked.clear_history();
    g->undo_stack.clear();
    g->redo_stack.clear();
}

int lumen_cueguard_cue_at(const lumen_cueguard_guard* g, int i, char* out,
                          int cap) {
    if (!g || !g->index_ok(i)) return 0;
    const CueList projected =
        g->linked_mode ? g->linked.project() : g->list;
    const Cue& c = projected.cues[static_cast<std::size_t>(i)];
    std::string number = "0", stable_id = "0";
    if (g->linked_mode) {
        const auto& src =
            g->linked.editor()->cues()[static_cast<std::size_t>(i)];
        number = num(src.number);
        stable_id = std::to_string(src.id);
    }
    const std::string line = c.id + "\t" + c.name + "\t" + num(c.fade_in_s) +
                             "\t" + num(c.fade_out_s) + "\t" +
                             num(c.strobe_hz) + "\t" +
                             num(c.intensity_peak) + "\t" +
                             (c.blackout ? "1" : "0") + "\t" + number +
                             "\t" + stable_id;
    return copy_out(line, out, cap) ? 1 : 0;
}

int lumen_cueguard_finding_at(const lumen_cueguard_guard* g, int i,
                              char* out, int cap) {
    if (!g || i < 0) return 0;
    const Evaluation ev = g->evaluation();
    if (i >= static_cast<int>(ev.findings.size())) return 0;
    const Finding& f = ev.findings[static_cast<std::size_t>(i)];
    const std::string line = f.rule + "\t" + f.cue_id + "\t" +
                             severity_name(f.severity) + "\t" + f.message;
    return copy_out(line, out, cap) ? 1 : 0;
}

int lumen_cueguard_profile(const lumen_cueguard_guard* g, char* out,
                           int cap) {
    if (!g) return 0;
    const SafetyProfile& p = g->active_profile();
    const std::string line =
        num(p.max_flashes_per_second) + "\t" +
        num(p.intensity_jump_threshold) + "\t" + mode_name(p.strobe_mode) +
        "\t" + mode_name(p.rapid_sequence_mode) + "\t" +
        mode_name(p.blackout_mode) + "\t" +
        mode_name(p.intensity_jump_mode);
    return copy_out(line, out, cap) ? 1 : 0;
}

const char* lumen_cueguard_last_error(const lumen_cueguard_guard* g) {
    return g ? g->error.c_str() : "guardia non disponibile";
}

int lumen_cueguard_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    CueList safe;
    safe.id = "safe";
    safe.name = "Safe list";
    safe.tags = {"teatro"};
    Cue a;
    a.id = "q1";
    a.name = "Apertura";
    a.fade_in_s = 3;
    a.intensity_peak = 0.8;
    Cue b;
    b.id = "q2";
    b.name = "Finale";
    b.fade_in_s = 2;
    b.intensity_peak = 1.0;
    safe.cues = {a, b};
    CueList risky;
    risky.id = "risky";
    risky.name = "Strobo";
    Cue st;
    st.id = "q9";
    st.name = "Strobo veloce";
    st.strobe_hz = 12;
    st.intensity_peak = 1.0;
    risky.cues = {st};
    Registry reg;
    reg.upsert(safe);
    reg.upsert(risky);
    const auto ev_safe = evaluate(safe);
    const auto ev_risky = evaluate(risky);
    const auto enc = encode(safe);
    const auto dec = decode(enc);
    out[0] = static_cast<double>(safe.cues.size());
    out[1] = ev_safe.blocked ? 1.0 : 0.0;
    out[2] = ev_risky.blocked ? 1.0 : 0.0;
    out[3] = static_cast<double>(ev_risky.findings.size());
    out[4] = static_cast<double>(reg.search().size());
    out[5] = physical_output_enabled ? 1.0 : 0.0;
    out[6] = (dec && encode(*dec) == enc) ? 1.0 : 0.0;
    return 7;
}

} // extern "C"

// M5.07 cueedit C ABI demo: 7 doubles, virtual model only.
#include "lumen/cueedit/cueedit.hpp"
using namespace lumen::cueedit;
extern "C" {
int lumen_cueedit_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    CueListEditor e;
    Timing def; def.fade_out = 4.0;
    Cue a; a.number = 1; a.label = "Intro"; a.timing.fade_in = 2.0;
    Cue b; b.number = 2; b.label = "Verse";
    bool ops = e.set_defaults(def) && e.append(a) && e.append(b) &&
               e.duplicate(1) && e.move(2, 1) && e.renumber(1, 1);
    auto r = e.resolve(2);
    bool inherit = r && r->fade_in.provenance == Provenance::PreviousCue &&
                   r->fade_out.provenance == Provenance::ListDefault;
    std::string before = e.encode();
    bool batch = !e.apply_batch({EditOp::erase(0), EditOp::erase(99)}) &&
                 e.encode() == before &&
                 e.apply_batch({EditOp::set_label(0, "Apertura")}, "demo");
    bool undo = e.undo() && e.at(0)->label == "Intro" && e.redo() &&
                e.at(0)->label == "Apertura";
    CueListEditor back;
    bool codec = CueListEditor::decode(e.encode(), back) &&
                 back.encode() == e.encode();
    out[0] = ops ? 1 : 0;
    out[1] = inherit ? 1 : 0;
    out[2] = batch ? 1 : 0;
    out[3] = undo ? 1 : 0;
    out[4] = codec ? 1 : 0;
    out[5] = static_cast<double>(e.size());
    out[6] = r ? r->fade_in.value : 0.0;
    return 7;
}
}

// ---- Stateful editor ABI (UI-core: validated intents, core undo/redo) ----
#include "lumen/cueedit/cueedit_c.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

struct lumen_cueedit_editor {
    lumen::cueedit::CueListEditor ed;
    std::string error;
};

namespace {
using namespace lumen::cueedit;

bool copy_out(const std::string& s, char* out, int cap) {
    if (!out || cap <= 0) return false;
    const std::size_t n = std::min(s.size(), static_cast<std::size_t>(cap - 1));
    std::memcpy(out, s.data(), n);
    out[n] = '\0';
    return s.size() < static_cast<std::size_t>(cap);
}
int fail(lumen_cueedit_editor* ed, const char* msg) {
    if (ed) ed->error = msg;
    return 0;
}
bool index_ok(lumen_cueedit_editor* ed, int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= ed->ed.size()) {
        ed->error = "indice cue fuori range";
        return false;
    }
    return true;
}
std::string num(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}
} // namespace

extern "C" {

lumen_cueedit_editor* lumen_cueedit_create(void) {
    return new lumen_cueedit_editor();
}
void lumen_cueedit_destroy(lumen_cueedit_editor* ed) { delete ed; }

int lumen_cueedit_append(lumen_cueedit_editor* ed, double number,
                         const char* label) {
    if (!ed || !label) return fail(ed, "argomenti non validi");
    if (!valid_number(number)) return fail(ed, "numero cue non valido (0, 99999]");
    if (!valid_label(label)) return fail(ed, "label non valida (max 128, no controlli)");
    if (ed->ed.find_number(number)) return fail(ed, "numero cue gia' presente");
    Cue c; c.number = number; c.label = label;
    if (!ed->ed.append(c)) return fail(ed, "append rifiutato dal core");
    ed->error.clear();
    return 1;
}
int lumen_cueedit_erase(lumen_cueedit_editor* ed, int index) {
    if (!ed || !index_ok(ed, index)) return 0;
    if (!ed->ed.erase(static_cast<std::size_t>(index)))
        return fail(ed, "erase rifiutato dal core");
    ed->error.clear();
    return 1;
}
int lumen_cueedit_move(lumen_cueedit_editor* ed, int from, int to) {
    if (!ed || !index_ok(ed, from) || !index_ok(ed, to)) return 0;
    if (from == to) return fail(ed, "cue gia' in quella posizione");
    if (!ed->ed.move(static_cast<std::size_t>(from),
                     static_cast<std::size_t>(to)))
        return fail(ed, "move rifiutato dal core");
    ed->error.clear();
    return 1;
}
int lumen_cueedit_duplicate(lumen_cueedit_editor* ed, int index,
                            double new_number) {
    if (!ed || !index_ok(ed, index)) return 0;
    if (new_number != 0.0) {
        if (!valid_number(new_number)) return fail(ed, "numero cue non valido (0, 99999]");
        if (ed->ed.find_number(new_number)) return fail(ed, "numero cue gia' presente");
    }
    if (!ed->ed.duplicate(static_cast<std::size_t>(index), new_number))
        return fail(ed, "duplicate rifiutato dal core (numero auto in conflitto?)");
    ed->error.clear();
    return 1;
}
int lumen_cueedit_renumber(lumen_cueedit_editor* ed, double start, double step) {
    if (!ed) return 0;
    if (!valid_number(start) || !std::isfinite(step) || step <= 0.0)
        return fail(ed, "renumber non valido (start in (0,99999], step > 0)");
    if (!ed->ed.renumber(start, step))
        return fail(ed, "renumber oltre il numero massimo");
    ed->error.clear();
    return 1;
}
int lumen_cueedit_set_label(lumen_cueedit_editor* ed, int index,
                            const char* label) {
    if (!ed || !label || !index_ok(ed, index)) return fail(ed, "argomenti non validi");
    if (!valid_label(label)) return fail(ed, "label non valida (max 128, no controlli)");
    if (!ed->ed.set_label(static_cast<std::size_t>(index), label))
        return fail(ed, "set_label rifiutato dal core");
    ed->error.clear();
    return 1;
}
int lumen_cueedit_set_timing(lumen_cueedit_editor* ed, int index, int field,
                             double value) {
    if (!ed || !index_ok(ed, index)) return 0;
    if (field < 0 || field > 3) return fail(ed, "campo timing non valido");
    if (!valid_timing_value(value)) return fail(ed, "timing non valido [0, 3600]s");
    if (!ed->ed.set_timing(static_cast<std::size_t>(index),
                           static_cast<TimingField>(field), value))
        return fail(ed, "set_timing rifiutato dal core");
    ed->error.clear();
    return 1;
}
int lumen_cueedit_clear_timing(lumen_cueedit_editor* ed, int index, int field) {
    if (!ed || !index_ok(ed, index)) return 0;
    if (field < 0 || field > 3) return fail(ed, "campo timing non valido");
    if (!ed->ed.clear_timing(static_cast<std::size_t>(index),
                             static_cast<TimingField>(field)))
        return fail(ed, "clear_timing rifiutato dal core");
    ed->error.clear();
    return 1;
}
int lumen_cueedit_set_default_fade_out(lumen_cueedit_editor* ed, double value) {
    if (!ed) return 0;
    Timing t = ed->ed.defaults();
    if (value < 0.0) t.fade_out.reset();
    else {
        if (!valid_timing_value(value)) return fail(ed, "timing non valido [0, 3600]s");
        t.fade_out = value;
    }
    if (!ed->ed.set_defaults(t)) return fail(ed, "set_defaults rifiutato dal core");
    ed->error.clear();
    return 1;
}
int lumen_cueedit_count(const lumen_cueedit_editor* ed) {
    return ed ? static_cast<int>(ed->ed.size()) : -1;
}
int lumen_cueedit_can_undo(const lumen_cueedit_editor* ed) {
    return ed && ed->ed.can_undo() ? 1 : 0;
}
int lumen_cueedit_can_redo(const lumen_cueedit_editor* ed) {
    return ed && ed->ed.can_redo() ? 1 : 0;
}
int lumen_cueedit_undo(lumen_cueedit_editor* ed) {
    if (!ed || !ed->ed.undo()) return fail(ed, "niente da annullare");
    ed->error.clear();
    return 1;
}
int lumen_cueedit_redo(lumen_cueedit_editor* ed) {
    if (!ed || !ed->ed.redo()) return fail(ed, "niente da ripristinare");
    ed->error.clear();
    return 1;
}
void lumen_cueedit_clear_history(lumen_cueedit_editor* ed) {
    if (ed) ed->ed.clear_history();
}
int lumen_cueedit_cue_at(const lumen_cueedit_editor* ed, int i,
                         char* out, int cap) {
    if (!ed || i < 0 || static_cast<std::size_t>(i) >= ed->ed.size())
        return 0;
    const Cue* c = ed->ed.at(static_cast<std::size_t>(i));
    auto r = ed->ed.resolve(static_cast<std::size_t>(i));
    if (!c || !r) return 0;
    std::string s = std::to_string(c->id) + "\t" + num(c->number) + "\t" +
        c->label + "\t" + num(r->fade_in.value) + "\t" +
        provenance_name(r->fade_in.provenance) + "\t" +
        num(r->fade_out.value) + "\t" +
        provenance_name(r->fade_out.provenance) + "\t" +
        num(r->delay.value) + "\t" + provenance_name(r->delay.provenance) +
        "\t" + num(r->follow.value) + "\t" +
        provenance_name(r->follow.provenance);
    return copy_out(s, out, cap) ? 1 : 0;
}
const char* lumen_cueedit_last_error(const lumen_cueedit_editor* ed) {
    return ed ? ed->error.c_str() : "editor nullo";
}
void* lumen_cueedit_editor_core(lumen_cueedit_editor* ed) {
    return ed ? static_cast<void*>(&ed->ed) : nullptr;
}

} // extern "C"

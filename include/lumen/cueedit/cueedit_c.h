#pragma once
// Stable C ABI over lumen::cueedit::CueListEditor for the QML/Python bridge.
// Virtual model only: no DMX/network/file I/O, no TX. All functions are
// null-safe; string outputs are NUL-terminated and truncated to the caller
// buffer. Return 1 on success, 0 on failure (see lumen_cueedit_last_error),
// counts return the count or -1. Undo/redo here are the list-only stack;
// when the cue safety guard is attached, chronological undo across list
// + guard edits goes through lumen_cueguard_undo/redo (the guard observes
// this editor's history, so direct list undo here is reconciled).
#ifdef __cplusplus
extern "C" {
#endif

typedef struct lumen_cueedit_editor lumen_cueedit_editor;

lumen_cueedit_editor* lumen_cueedit_create(void);
void lumen_cueedit_destroy(lumen_cueedit_editor* ed);

// Validated edit intents (core rules: unique number in (0,99999], label
// <=128 chars without control chars, timing in [0,3600]s). Each successful
// op is exactly one core undo step; failures change nothing.
int lumen_cueedit_append(lumen_cueedit_editor* ed, double number,
                         const char* label);
int lumen_cueedit_erase(lumen_cueedit_editor* ed, int index);
int lumen_cueedit_move(lumen_cueedit_editor* ed, int from, int to);
// new_number 0 = auto (midpoint to next cue, else number+1).
int lumen_cueedit_duplicate(lumen_cueedit_editor* ed, int index,
                            double new_number);
int lumen_cueedit_renumber(lumen_cueedit_editor* ed, double start, double step);
int lumen_cueedit_set_label(lumen_cueedit_editor* ed, int index,
                            const char* label);
// field: 0=fade-in 1=fade-out 2=delay 3=follow. Clear = back to inherit.
int lumen_cueedit_set_timing(lumen_cueedit_editor* ed, int index, int field,
                             double value);
int lumen_cueedit_clear_timing(lumen_cueedit_editor* ed, int index, int field);
// List default fade-out (seconds); -1 clears it (system default applies).
int lumen_cueedit_set_default_fade_out(lumen_cueedit_editor* ed, double value);

int lumen_cueedit_count(const lumen_cueedit_editor* ed);
int lumen_cueedit_can_undo(const lumen_cueedit_editor* ed);
int lumen_cueedit_can_redo(const lumen_cueedit_editor* ed);
int lumen_cueedit_undo(lumen_cueedit_editor* ed);
int lumen_cueedit_redo(lumen_cueedit_editor* ed);
void lumen_cueedit_clear_history(lumen_cueedit_editor* ed);

// Writes TSV for cue i with resolved timing + provenance per field:
// "id\tnumber\tlabel\tfade_in\tfade_in_prov\tfade_out\tfade_out_prov\t
//  delay\tdelay_prov\tfollow\tfollow_prov". Labels cannot contain tabs or
// control chars (core validation), so TSV is unambiguous. Returns 1 if ok.
int lumen_cueedit_cue_at(const lumen_cueedit_editor* ed, int i,
                         char* out, int cap);

const char* lumen_cueedit_last_error(const lumen_cueedit_editor* ed);

// Bridge-internal: opaque pointer to the inner lumen::cueedit::
// CueListEditor, for lumen_cueguard_attach_editor (guard over the real
// list). Non-owning; valid while the editor handle lives. Not a general
// extension point: the pointee type is C++-only.
void* lumen_cueedit_editor_core(lumen_cueedit_editor* ed);

// Legacy demo probe (summary line): fills 7 doubles, returns 7.
int lumen_cueedit_demo(double* out, int cap);

#ifdef __cplusplus
}
#endif

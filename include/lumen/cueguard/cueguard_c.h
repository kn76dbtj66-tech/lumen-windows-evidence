#pragma once
// Stable C ABI over lumen::cueguard (CueList + SafetyProfile + evaluate)
// for the QML/Python bridge. Stateful guard handle: validated edit intents,
// live photosensitivity evaluation (findings from the core rules), and
// snapshot undo/redo. Virtual model only: no DMX/network/file I/O, no TX.
// All functions are null-safe; string outputs are NUL-terminated TSV
// truncated to the caller buffer. Return 1 on success, 0 on failure (see
// lumen_cueguard_last_error), counts return the count or -1. A risky cue
// is a valid intent: the guard reports it as a finding, it does not
// silently refuse or fix it.
//
// Two modes. Legacy standalone: the guard owns a virtual CueList (seeded
// by the bridge) and every intent below edits it. Linked (the app mode):
// lumen_cueguard_attach_editor points the guard at the REAL cue list
// (lumen::cueedit::CueListEditor via lumen_cueedit_editor_core); cue
// identity/order/label/resolved timing come from cueedit live, the guard
// owns only per-cue safety attributes (keyed by stable cue id) + profile,
// and add/remove/fade intents are refused here because list edits belong
// to cueedit (its validated intents). Undo/redo in linked mode is the
// unified chronological history across list edits and guard edits
// (safety attributes + profile), dispatched by the core coordinator to
// whichever side owns the next step; a new edit on either side
// invalidates redo on both. Attaching clears the legacy virtual list
// and seeds the unified history from the editor's existing stack.
#ifdef __cplusplus
extern "C" {
#endif

typedef struct lumen_cueguard_guard lumen_cueguard_guard;

lumen_cueguard_guard* lumen_cueguard_create(void);
void lumen_cueguard_destroy(lumen_cueguard_guard* guard);

// Linked mode over the real cue list. editor_core is the opaque pointer
// from lumen_cueedit_editor_core(); the editor must outlive the attach
// (detach before destroying it). Re-attaching the same editor is a no-op
// success; attaching a different one resets safety attributes/profile.
int lumen_cueguard_attach_editor(lumen_cueguard_guard* guard,
                                 const void* editor_core);
int lumen_cueguard_detach_editor(lumen_cueguard_guard* guard);
int lumen_cueguard_linked(const lumen_cueguard_guard* guard);

// Validated edit intents. Core rules enforced here: id 1..64 chars and
// unique, name <=128 chars, no control chars in id/name, fades in
// [0,3600]s, strobe in [0,100]Hz, intensity peak in [0,1]. Each
// successful op is exactly one undo step; failures change nothing.
int lumen_cueguard_add_cue(lumen_cueguard_guard* guard, const char* id,
                           const char* name, double fade_in_s,
                           double fade_out_s, double strobe_hz,
                           double intensity_peak, int blackout);
int lumen_cueguard_remove_cue(lumen_cueguard_guard* guard, int index);
int lumen_cueguard_set_strobe(lumen_cueguard_guard* guard, int index,
                              double strobe_hz);
int lumen_cueguard_set_intensity(lumen_cueguard_guard* guard, int index,
                                 double intensity_peak);
int lumen_cueguard_set_fade(lumen_cueguard_guard* guard, int index,
                            double fade_in_s, double fade_out_s);
int lumen_cueguard_set_blackout(lumen_cueguard_guard* guard, int index,
                                int blackout);
// Safety profile intent: max_flashes in (0,60]/s, jump threshold in
// [0,1]; modes 0=warn 1=block for strobe / rapid-sequence / blackout /
// intensity-jump rules. Invalid profiles are refused, state untouched.
int lumen_cueguard_set_profile(lumen_cueguard_guard* guard,
                               double max_flashes_per_second,
                               double intensity_jump_threshold,
                               int strobe_mode, int rapid_sequence_mode,
                               int blackout_mode, int intensity_jump_mode);

int lumen_cueguard_count(const lumen_cueguard_guard* guard);
int lumen_cueguard_blocked(const lumen_cueguard_guard* guard);
int lumen_cueguard_finding_count(const lumen_cueguard_guard* guard);
int lumen_cueguard_warning_count(const lumen_cueguard_guard* guard);
int lumen_cueguard_can_undo(const lumen_cueguard_guard* guard);
int lumen_cueguard_can_redo(const lumen_cueguard_guard* guard);
int lumen_cueguard_undo(lumen_cueguard_guard* guard);
int lumen_cueguard_redo(lumen_cueguard_guard* guard);
// Unified history introspection (linked mode; legacy mode reports its
// own stack depth and empty labels). Depth returns -1 on null guard.
int lumen_cueguard_undo_depth(const lumen_cueguard_guard* guard);
int lumen_cueguard_redo_depth(const lumen_cueguard_guard* guard);
int lumen_cueguard_undo_label(const lumen_cueguard_guard* guard,
                              char* out, int cap);
int lumen_cueguard_redo_label(const lumen_cueguard_guard* guard,
                              char* out, int cap);
void lumen_cueguard_clear_history(lumen_cueguard_guard* guard);

// TSV rows (ids/names/messages carry no tabs or control chars by
// validation, so TSV is unambiguous):
//   cue:     "id\tname\tfade_in\tfade_out\tstrobe_hz\tintensity\tblackout
//             \tnumber\tstable_id"  (number/stable_id from cueedit in
//             linked mode, id = "Q<number>"; 0/0 in legacy mode)
//   finding: "rule\tcue_id\tseverity\tmessage"  severity: warning|blocked
//   profile: "max_flashes\tjump\tstrobe_mode\trapid_mode\tblackout_mode\tjump_mode"
//            modes as warn|block
int lumen_cueguard_cue_at(const lumen_cueguard_guard* guard, int i,
                          char* out, int cap);
int lumen_cueguard_finding_at(const lumen_cueguard_guard* guard, int i,
                              char* out, int cap);
int lumen_cueguard_profile(const lumen_cueguard_guard* guard, char* out,
                           int cap);

const char* lumen_cueguard_last_error(const lumen_cueguard_guard* guard);

// Legacy demo probe (summary line): fills 7 doubles, returns 7.
int lumen_cueguard_demo(double* out, int capacity);

#ifdef __cplusplus
}
#endif

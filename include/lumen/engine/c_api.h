/* LUMEN ShowEngine C API bridge.
 *
 * Stable C ABI over lumen::engine::ShowEngine for UI shells (Qt/QML via a
 * thin wrapper, Python ctypes, other languages). Build as a shared library:
 *   g++ -std=c++20 -O2 -fPIC -shared -Iinclude \
 *       src/engine/ + src/core/ sources src/ai/neural_director.cpp \
 *       src/audio/director.cpp src/audio/audio_intelligence.cpp \
 *       -o liblumen_engine.so
 *
 * Conventions:
 *  - Handles are opaque; NULL handle / bad arguments return 0 / -1, never crash.
 *  - String outputs use snprintf semantics: the return value is the number
 *    of bytes needed excluding the NUL; if buf != NULL and buf_len > 0 the
 *    output is written NUL-terminated, truncated to buf_len-1 bytes.
 *  - Virtual 40 Hz time only advances via tick/advance/run_frames.
 *  - Demo mode: virtual DMX only, no physical output.
 *  - Not thread-safe per handle; use one handle per thread or external lock.
 */
#ifndef LUMEN_ENGINE_C_API_H
#define LUMEN_ENGINE_C_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct LumenEngine LumenEngine;

/* Lifecycle */
LumenEngine* lumen_engine_create_demo(void);
LumenEngine* lumen_engine_create_synthetic(int fixture_count);
void lumen_engine_destroy(LumenEngine* engine);
int lumen_engine_last_error(LumenEngine* engine, char* buf, int buf_len);

/* Cue playback */
int lumen_engine_go(LumenEngine* engine);          /* 1 if advanced */
int lumen_engine_back(LumenEngine* engine);
int lumen_engine_goto_cue(LumenEngine* engine, int cue_number);
int lumen_engine_current_cue(LumenEngine* engine); /* 0 = none */

/* Virtual time / frames (40 Hz) */
int lumen_engine_tick(LumenEngine* engine, double dt_seconds);
int lumen_engine_run_frames(LumenEngine* engine, int frames);
int lumen_engine_advance(LumenEngine* engine, double seconds);
double lumen_engine_time(LumenEngine* engine);
uint64_t lumen_engine_frame_count(LumenEngine* engine);

/* Programmer + master section */
int lumen_engine_set_programmer(LumenEngine* engine, int fixture_id,
                                const char* attribute, double value01);
int lumen_engine_clear_programmer(LumenEngine* engine);
int lumen_engine_set_grand_master(LumenEngine* engine, double value01);
int lumen_engine_set_blackout(LumenEngine* engine, int on);

/* Effects: phaser over a fixture id range. waveform: SINE/TRIANGLE/SAW/
 * SQUARE/PULSE/NOISE (case-insensitive). */
int lumen_engine_add_effect(LumenEngine* engine, int effect_id,
                            const char* attribute, int first_fixture,
                            int last_fixture, const char* waveform,
                            double speed_hz, double amplitude, double offset,
                            double phase_spread);
int lumen_engine_set_effect_running(LumenEngine* engine, int effect_id, int running);
/* Explicit-selection effects (operator stack): fixture_ids_csv is the
 * ordered selection phase spreads over ("11,13,14"); every id must have
 * the attribute or the whole call is rejected (reason in last_error).
 * add rejects a taken id, update replaces in place keeping stack
 * order and rejects an unknown id. pulse_width = square/pulse duty
 * 0.01..0.99, phase_offset in cycles. Virtual output only, TX OFF. */
int lumen_engine_add_effect_explicit(LumenEngine* engine, int effect_id,
                                     const char* name, const char* attribute,
                                     const char* fixture_ids_csv,
                                     const char* waveform, double speed_hz,
                                     double amplitude, double offset,
                                     double phase_spread, double phase_offset,
                                     double pulse_width, int running);
int lumen_engine_update_effect_explicit(LumenEngine* engine, int effect_id,
                                        const char* name, const char* attribute,
                                        const char* fixture_ids_csv,
                                        const char* waveform, double speed_hz,
                                        double amplitude, double offset,
                                        double phase_spread, double phase_offset,
                                        double pulse_width, int running);
int lumen_engine_remove_effect(LumenEngine* engine, int effect_id);

/* Neural Director. section: 0 intro,1 build,2 drop,3 breakdown,4 outro,5 unknown.
 * use_neural=1 requires lumen_engine_director_load_neural first. */
int lumen_engine_director_load_neural(LumenEngine* engine, const char* model_json_path);
int lumen_engine_director_simulate(LumenEngine* engine, double bpm, double energy,
                                   double bass_ratio, int section, int use_neural);
int lumen_engine_director_set_enabled(LumenEngine* engine, int enabled);

/* DMX readback (effective = post grand-master/blackout) */
int lumen_engine_dmx_channel(LumenEngine* engine, int universe, int channel1to512);
int lumen_engine_requested_channel(LumenEngine* engine, int universe, int channel1to512);
/* Copies 512 effective bytes; returns 512, or 0 for unknown universe/bad args. */
int lumen_engine_universe_snapshot(LumenEngine* engine, int universe, uint8_t* out512);
int lumen_engine_fixture_count(LumenEngine* engine);

/* JSON listings / diagnostics (snprintf semantics, see header) */
int lumen_engine_fixture_list_json(LumenEngine* engine, char* buf, int buf_len);
int lumen_engine_cue_list_json(LumenEngine* engine, char* buf, int buf_len);
/* Real show groups / console presets (read-only, palette index; TX OFF). */
int lumen_engine_group_list_json(LumenEngine* engine, char* buf, int buf_len);
int lumen_engine_preset_list_json(LumenEngine* engine, char* buf, int buf_len);
int lumen_engine_diagnostics_json(LumenEngine* engine, char* buf, int buf_len);
/* AI-hook state snapshot for one subsystem: programmer|cues|effects|patch|
 * stage|ledwall|audio|director. Returns -1 for an unknown subsystem. */
int lumen_engine_ai_snapshot_json(LumenEngine* engine, const char* subsystem,
                                  char* buf, int buf_len);


/* ---- UI-to-core binding layer (S02.10) ----
 * Per-domain monotonic version counters + optional change callback let a
 * Qt/QML model refresh only what moved. All reads below are allocation-free
 * (caller storage), safe to call per frame. Callback runs synchronously on
 * the mutating thread and must not call back into the engine. */
enum {
    LUMEN_CHANGE_PATCH = 1, LUMEN_CHANGE_PROGRAMMER = 2,
    LUMEN_CHANGE_CUE_LIST = 4, LUMEN_CHANGE_PLAYBACK = 8,
    LUMEN_CHANGE_EFFECTS = 16, LUMEN_CHANGE_MASTER = 32,
    LUMEN_CHANGE_DIRECTOR = 64, LUMEN_CHANGE_FRAME = 128,
    LUMEN_CHANGE_PARK = 256, LUMEN_CHANGE_HIGHLIGHT = 512,
    LUMEN_CHANGE_FX_SNAPSHOT = 1024, LUMEN_CHANGE_SNEAK = 2048,
    LUMEN_CHANGE_BLIND = 4096, LUMEN_CHANGE_ALIGN_FAN = 8192,
    LUMEN_CHANGE_HOME = 16384, LUMEN_CHANGE_CLONE = 32768,
    LUMEN_CHANGE_PROGDATA = 65536,
    LUMEN_CHANGE_ATTRDATA = 131072,
    LUMEN_CHANGE_PALDATA = 262144,
    LUMEN_CHANGE_MACRODATA = 524288,
    LUMEN_CHANGE_TEACHDATA = 1048576,
    LUMEN_CHANGE_USERDATA = 2097152,
    LUMEN_CHANGE_TCDATA = 4194304,
    LUMEN_CHANGE_BEATDATA = 8388608,
    LUMEN_CHANGE_CMDDATA = 16777216
};
typedef struct {
    uint64_t patch, programmer, cue_list, playback;
    uint64_t effects, master, director, frame;
    uint64_t park;
    uint64_t highlight;
    uint64_t fx_snapshot;
    uint64_t sneak;  /* appended: old readers see a zero tail */
    uint64_t blind;  /* appended: old readers see a zero tail */
    uint64_t align_fan;  /* appended: old readers see a zero tail */
    uint64_t home;       /* appended */
    uint64_t clone;      /* appended */
    uint64_t progdata;   /* appended */
    uint64_t attrdata;   /* appended */
    uint64_t paldata;    /* appended */
    uint64_t macrodata;  /* appended */
    uint64_t teachdata;  /* appended */
    uint64_t userdata;   /* appended */
    uint64_t tcdata;     /* appended */
    uint64_t beatdata;   /* appended */
    uint64_t cmddata;    /* appended */
} LumenVersions;
typedef struct {
    int cue_number, cue_index, cue_count, next_cue_number;
    double transition_progress;   /* 0..1, 1 = settled */
    int transition_active, in_delay, follow;
    double follow_time, follow_remaining;  /* follow_remaining <0: none */
    double cue_level, grand_master;
    int blackout;
    double time_seconds;
    uint64_t frame;
} LumenPlaybackState;
typedef struct {
    int fixture_id;
    char attribute[32];
    int universe, channel, bits;  /* channel: 1-based start */
    double default_value, live_value, effective_value;
    int programmer_present;
    double programmer_value;
    int parked_present;      /* park layer pri 50 holds this slot */
    double parked_value;
    int highlight_present;   /* highlight layer pri 45 (DIMMER only) */
    double highlight_value;  /* resolved at last render, pre-park/GM */
    int highlight_role;      /* 0 none | 1 focus | 2 dimmed | 3 solo-off */
    int fx_snapshot_present; /* fx-snapshot layer pri 35 holds this slot */
    double fx_snapshot_value;
    int sneak_present;       /* sneak layer pri 38 holds this slot */
    double sneak_value;      /* sampled at last render, pre-programmer */
    double sneak_from;       /* captured programmer value */
    double sneak_base;       /* captured underlying merge (pri <= 35) */
    int blind_present;       /* identity is in the blind session */
    int blind_value_present; /* blind buffer holds a value */
    double blind_value;      /* blind buffer (never live output) */
    int blind_base_present;  /* programmer held it at capture */
    double blind_base_value; /* captured programmer value */
    int blind_conflict;      /* unresolved three-way conflict */
    int blind_merged_present;/* merge preview (live if conflict) */
    double blind_merged_value;
    int align_fan_present;   /* identity in align/fan session */
    int align_fan_index;     /* ordered selection index, -1 none */
    int align_fan_base_present;
    double align_fan_base_value;
    int align_fan_preview_present;
    double align_fan_preview_value;  /* preview, never output */
    int align_fan_changed;   /* preview != preview-time live */
    int align_fan_clamped;
    int align_fan_stale;     /* live moved since preview */
    int align_fan_phase_present;
    double align_fan_phase_deg;      /* fx-editor preview only */
    int home_present;        /* appended: identity in home session */
    int home_index;          /* ordered selection index, -1 none */
    int home_base_present;
    double home_base_value;
    int home_preview_present;
    double home_preview_value;  /* registered default, never output */
    int home_changed;
    int home_stale;          /* live moved since preview */
    int home_role;  /* 0 none|1 home|2 already|3 missing-live|4 no-home */
    int clone_present;       /* appended: identity in clone session */
    int clone_index;         /* ordered target index, -1 none */
    int clone_base_present;  /* target programmer at preview */
    double clone_base_value;
    int clone_source_base_present;  /* source programmer at preview */
    double clone_source_base_value;
    int clone_preview_present;
    double clone_preview_value;  /* copy/mirror value, never output */
    int clone_changed;
    int clone_stale;  /* target or source live moved since preview */
    int clone_role;  /* 0 none|1 clone|2 already|3 missing-target|
                        4 no-source|5 self */
    int progdata_present;  /* appended: identity in progdata session */
    int progdata_index;    /* stored fixture ordinal, -1 none */
    int progdata_stored_value;  /* profile int 0..255 */
    int progdata_base_present;
    double progdata_base_value;
    int progdata_preview_present;
    double progdata_preview_value;  /* stored/255, never output */
    int progdata_changed;
    int progdata_stale;  /* live or slot presence moved since preview */
    int progdata_role;  /* 0 none|1 apply|2 already|3 missing-live|
                           4 missing-slot */
    int attrdata_present;  /* appended: identity in attrdata session */
    int attrdata_index;    /* ordered selection index, -1 none */
    int attrdata_base_present;
    double attrdata_base_value;
    int attrdata_preview_present;  /* writable mapping exists */
    double attrdata_preview_value;  /* normalized, never output */
    int attrdata_changed;
    int attrdata_stale;  /* live or slot presence moved since preview */
    int attrdata_role;  /* 0 none|1 apply|2 already|3 missing-live|
                           4 missing-slot|5 unsupported */
    int paldata_present;  /* appended: identity in paldata session */
    int paldata_index;    /* ordered selection index, -1 none */
    double paldata_position;  /* sampled gradient t 0..1 */
    int paldata_base_present;
    double paldata_base_value;
    int paldata_preview_present;
    double paldata_preview_value;  /* sampled channel/255, no output */
    int paldata_changed;
    int paldata_stale;  /* live or slot presence moved since preview */
    int paldata_role;  /* 0 none|1 apply|2 already|3 missing-live|
                          4 missing-slot */
} LumenSlotValue;
typedef void (*LumenChangeCallback)(uint32_t domain_mask,
                                    const LumenVersions* versions,
                                    void* userdata);
int lumen_engine_versions(LumenEngine* engine, LumenVersions* out);
int lumen_engine_set_change_callback(LumenEngine* engine,
                                     LumenChangeCallback cb, void* userdata);
int lumen_engine_playback_state(LumenEngine* engine, LumenPlaybackState* out);
/* Fixture live values by flat slot index (model row) or fixture+attribute. */
int lumen_engine_slot_count(LumenEngine* engine);
int lumen_engine_slot_value(LumenEngine* engine, int index, LumenSlotValue* out);
int lumen_engine_fixture_attribute_value(LumenEngine* engine, int fixture_id,
                                         const char* attribute,
                                         LumenSlotValue* out);
/* 1 = programmer value present (*out set), 0 = absent, -1 = unknown. */
int lumen_engine_programmer_value(LumenEngine* engine, int fixture_id,
                                  const char* attribute, double* out);
int lumen_engine_release_programmer(LumenEngine* engine, int fixture_id,
                                    const char* attribute);
/* Park overlay (pri 50, above programmer/effects/executor/cue, below
 * grand master/blackout; virtual output only, TX OFF). source:
 * manual|current|import (NULL = manual). 1 = accepted, 0 = refused
 * (unknown fixture/attribute, non-finite value, bad source). Park
 * entries persist in the show file via executor state export. */
int lumen_engine_park(LumenEngine* engine, int fixture_id,
                      const char* attribute, double value01,
                      const char* source);
int lumen_engine_unpark(LumenEngine* engine, int fixture_id,
                        const char* attribute);
int lumen_engine_unpark_fixture(LumenEngine* engine, int fixture_id);
int lumen_engine_clear_park(LumenEngine* engine);
int lumen_engine_park_count(LumenEngine* engine);
/* 1 = parked (*out set), 0 = not parked, -1 = unknown fixture/attribute. */
int lumen_engine_park_value(LumenEngine* engine, int fixture_id,
                            const char* attribute, double* out);
int lumen_engine_park_state_json(LumenEngine* engine, char* buf, int buf_len);
/* Highlight/Solo overlay (pri 45, DIMMER only, above programmer/effects/
 * executor/cue/director, below park pri 50 + grand master/blackout;
 * virtual output only, TX OFF). mode: off|highlight|solo.
 * selection_csv: ordered fixture ids "2,3,21" ("" or NULL = empty;
 * ids need not be patched: inactive, counted in state JSON).
 * step: -1 = whole selection focused, else focused selection index.
 * level/others_factor: 0..1 (others ignored in Solo, others = 0).
 * Atomic: 1 = accepted (identical state = no-op success), 0 = refused
 * (reason in last_error; state unchanged). Temporary tool: not
 * persisted in the show file, cleared on show load. */
int lumen_engine_set_highlight(LumenEngine* engine, const char* mode,
                               const char* selection_csv, int step,
                               double level, double others_factor);
int lumen_engine_clear_highlight(LumenEngine* engine);
int lumen_engine_highlight_active(LumenEngine* engine); /* mode != off */
int lumen_engine_highlight_selection_count(LumenEngine* engine);
int lumen_engine_highlight_state_json(LumenEngine* engine, char* buf,
                                      int buf_len);
/* Fx snapshot layer (pri 35, LTP: above cue/executor/director/core
 * effects pri 30, below programmer 40 / highlight 45 / park 50 /
 * grand master / blackout; virtual output only, TX OFF). The frozen
 * fx2-editor snapshot is adopted explicitly and only moves on an
 * explicit re-adopt (update); draft edits/undo/redo never move it.
 * entries: "fixture:ATTR=value;fixture:ATTR=value" (track attributes
 * only, decoded from the rendered DMX bytes on the real patch).
 * source: fx2|manual|import (NULL = fx2); phase = captured editor
 * phase. Atomic: 1 = adopted (identical = no-op success), 0 = refused
 * (reason in last_error; previous snapshot retained unchanged).
 * Persisted in the show file via executor state export. */
int lumen_engine_adopt_fx_snapshot(LumenEngine* engine,
                                   const char* entries,
                                   const char* source, double phase);
int lumen_engine_clear_fx_snapshot(LumenEngine* engine);
int lumen_engine_fx_snapshot_active(LumenEngine* engine); /* entries > 0 */
int lumen_engine_fx_snapshot_count(LumenEngine* engine);
/* 1 = in snapshot (*out set, even if currently inactive/unpatched),
 * 0 = known slot not in snapshot, -1 = unknown fixture/attribute. */
int lumen_engine_fx_snapshot_value(LumenEngine* engine, int fixture_id,
                                   const char* attribute, double* out);
int lumen_engine_fx_snapshot_state_json(LumenEngine* engine, char* buf,
                                        int buf_len);
/* Sneak/release transition layer (pri 38, LTP: above fx-snapshot 35 /
 * effects / cue / executor / director, below programmer 40 so a fresh
 * tweak wins, below highlight 45 / park 50 / grand master / blackout;
 * virtual output only, TX OFF). Start captures, per ordered target
 * fixture + in-scope attribute with a programmer value, from =
 * programmer value and base = underlying merged output (pri <= 35,
 * not a programmer snapshot), releases the captured programmer
 * values and fades from -> base on the deterministic virtual clock
 * (tick/advance) with duration/curve/stagger (sneak-core semantics:
 * scope all|dimmer|position|color|beam, curve
 * linear|smooth|ease-in|ease-out, duration 0..60, stagger 0..5).
 * Completion (timed or explicit) removes the layer, revealing the
 * live underlying output; cancel freezes the current sample into the
 * programmer. Start/cancel/complete are undoable/redoable.
 * targets_csv: ordered fixture ids "1,2,11" (strict; unpatched,
 * duplicate or empty selection refused atomically, reason in
 * last_error). Preview JSON captures without mutating (returns -1
 * when start would be refused). NOT persisted: no show-file lines,
 * cleared on load/import, show save refused while running. */
int lumen_engine_sneak_preview_json(LumenEngine* engine,
                                    const char* targets_csv,
                                    const char* scope, const char* curve,
                                    double duration, double stagger,
                                    char* buf, int buf_len);
int lumen_engine_sneak_start(LumenEngine* engine, const char* targets_csv,
                             const char* scope, const char* curve,
                             double duration, double stagger);
int lumen_engine_sneak_cancel(LumenEngine* engine);
int lumen_engine_sneak_complete(LumenEngine* engine);
int lumen_engine_sneak_undo(LumenEngine* engine);
int lumen_engine_sneak_redo(LumenEngine* engine);
int lumen_engine_sneak_running(LumenEngine* engine);
int lumen_engine_sneak_count(LumenEngine* engine);
/* 1 = in sneak entries (*out = current sample, even if inactive),
 * 0 = known slot not captured, -1 = unknown fixture/attribute. */
int lumen_engine_sneak_value(LumenEngine* engine, int fixture_id,
                             const char* attribute, double* out);
int lumen_engine_sneak_state_json(LumenEngine* engine, char* buf,
                                  int buf_len);
/* Blind programmer session (no output layer; virtual only, TX OFF).
 * Capture snapshots every programmer identity (fixture+attribute,
 * presence significant) as base + blind buffer, recording the merged
 * pri<=40 output as context only (never written back). Blind edits
 * never touch live output or the programmer. Preview/state JSON
 * recomputes a three-way merge against the CURRENT programmer:
 * diff = blind vs live; per-attribute conflict only when both sides
 * moved from base differently (blind-only auto-blind, live-only
 * auto-live); strategy keep-live|keep-blind|per-attribute, explicit
 * resolve side live|blind on diff rows only. Apply recomputes at
 * apply time, refuses atomically while conflicts are unresolved,
 * and writes merged values into the programmer (pri 40, below
 * highlight 45 / park 50 / grand master / blackout) for session
 * identities only -- outside identities untouched, no clear+rewrite
 * -- then rebases the session. Capture/edit/remove/reset/strategy/
 * resolve/apply/discard are undoable/redoable (apply-undo guarded
 * against newer live edits). Unpatched entries are inactive and
 * counted; apply writes their identity so re-patch reactivates.
 * NOT persisted: no show-file lines, cleared on load/import, show
 * save refused while unapplied diffs exist. Refusals set last_error. */
int lumen_engine_blind_capture(LumenEngine* engine);
int lumen_engine_blind_set(LumenEngine* engine, int fixture_id,
                           const char* attribute, double value01);
int lumen_engine_blind_remove(LumenEngine* engine, int fixture_id,
                              const char* attribute);
int lumen_engine_blind_reset(LumenEngine* engine);
int lumen_engine_blind_set_strategy(LumenEngine* engine,
                                    const char* strategy);
int lumen_engine_blind_resolve(LumenEngine* engine, int fixture_id,
                               const char* attribute, const char* side);
int lumen_engine_blind_resolve_all(LumenEngine* engine, const char* side);
int lumen_engine_blind_apply(LumenEngine* engine);
int lumen_engine_blind_discard(LumenEngine* engine);
int lumen_engine_blind_undo(LumenEngine* engine);
int lumen_engine_blind_redo(LumenEngine* engine);
int lumen_engine_blind_captured(LumenEngine* engine);
int lumen_engine_blind_count(LumenEngine* engine);
int lumen_engine_blind_conflict_count(LumenEngine* engine);
/* 1 = blind value present (*out set), 0 = in session but blind-absent
 * or known slot not in session, -1 = unknown fixture/attribute. */
int lumen_engine_blind_value(LumenEngine* engine, int fixture_id,
                             const char* attribute, double* out);
int lumen_engine_blind_state_json(LumenEngine* engine, char* buf,
                                  int buf_len);
/* Align/fan/phase programmer session (no output layer; TX OFF).
 * Capture: ordered fixture ids_csv "1,2,11" (strict, duplicates
 * refused) for one attribute; grid_csv NULL/"" = no coordinates, or
 * "x:y,x:y" aligned 1:1 with ids, each 0..1. Every fixture must
 * have the attribute slot patched at capture; later unpatch rows
 * are inactive/counted and apply writes their identity (re-patch
 * reactivates). Op names/ranges = progtools core: align-first/last/
 * mean/min/max, fan, gradient, mirror, invert, shuffle (seed),
 * step, fan-x/fan-y, phase-x/phase-y (preview only, apply refuses:
 * phase goes to the fx editor explicit distribution). Preview is
 * computed from the LIVE programmer at op time; apply refuses
 * atomically when any row is stale (live moved since preview) and
 * otherwise writes only changed rows into the programmer (pri 40,
 * below highlight 45 / park 50 / GM / blackout), then rebases.
 * Capture/op/clear/apply/discard undoable/redoable (apply guard).
 * NOT persisted: cleared on load/import, show save refused with an
 * unapplied changed/phase preview. Refusals set last_error. */
int lumen_engine_align_fan_capture(LumenEngine* engine,
                                   const char* attribute,
                                   const char* ids_csv,
                                   const char* grid_csv);
int lumen_engine_align_fan_op(LumenEngine* engine, const char* op,
                              double a, double b, uint32_t seed);
int lumen_engine_align_fan_clear_preview(LumenEngine* engine);
int lumen_engine_align_fan_apply(LumenEngine* engine);
int lumen_engine_align_fan_discard(LumenEngine* engine);
int lumen_engine_align_fan_undo(LumenEngine* engine);
int lumen_engine_align_fan_redo(LumenEngine* engine);
int lumen_engine_align_fan_captured(LumenEngine* engine);
int lumen_engine_align_fan_count(LumenEngine* engine);
int lumen_engine_align_fan_changed_count(LumenEngine* engine);
int lumen_engine_align_fan_stale_count(LumenEngine* engine);
/* 1 = preview present (*out set), 0 = in session without preview
 * (or phase), -1 = not in session / bad args. */
int lumen_engine_align_fan_preview_value(LumenEngine* engine,
                                         int fixture_id, double* out);
int lumen_engine_align_fan_state_json(LumenEngine* engine, char* buf,
                                      int buf_len);
/* Home/default session (no output layer; TX OFF). Editable
 * per-attribute default registry (home-core desk defaults, strict
 * 0..1, cap 256; registry edits invalidate an open preview and
 * persist in the show file via executor state export -- the session
 * does not). Capture: ordered ids_csv (strict, duplicates refused,
 * fixtures patched at capture) + scope all|dimmer|position|color|
 * beam; preview rows are real slots only, computed from the live
 * programmer (roles home|already|missing-live|no-home). Preview
 * recomputes from live and may change scope. Apply refuses
 * atomically when any row is stale and otherwise writes only
 * changed rows into the programmer (pri 40, below highlight 45 /
 * park 50 / GM / blackout), then rebases. Capture/preview/clear/
 * apply/discard/registry edits undoable/redoable (apply guard).
 * Show save refused with an unapplied changed preview. */
int lumen_engine_home_set_default(LumenEngine* e, const char* attribute,
                                  double value01);
int lumen_engine_home_remove_default(LumenEngine* e,
                                     const char* attribute);
int lumen_engine_home_reset_defaults(LumenEngine* e);
/* 1 = default registered (*out set), 0 = none, -1 = bad args. */
int lumen_engine_home_default_value(LumenEngine* e, const char* attribute,
                                    double* out);
int lumen_engine_home_capture(LumenEngine* e, const char* ids_csv,
                              const char* scope);
int lumen_engine_home_preview(LumenEngine* e, const char* scope);
int lumen_engine_home_clear_preview(LumenEngine* e);
int lumen_engine_home_apply(LumenEngine* e);
int lumen_engine_home_discard(LumenEngine* e);
int lumen_engine_home_undo(LumenEngine* e);
int lumen_engine_home_redo(LumenEngine* e);
int lumen_engine_home_captured(LumenEngine* e);
int lumen_engine_home_count(LumenEngine* e);
int lumen_engine_home_changed_count(LumenEngine* e);
int lumen_engine_home_stale_count(LumenEngine* e);
/* 1 = preview present (*out set), 0 = row without default/no
 * preview, -1 = not in session / bad args. */
int lumen_engine_home_preview_value(LumenEngine* e, int fixture_id,
                                    const char* attribute, double* out);
int lumen_engine_home_state_json(LumenEngine* e, char* buf, int buf_len);
/* Clone session (no output layer; TX OFF). Capture source fixture +
 * ordered targets_csv (strict, duplicates refused, patched at
 * capture; source may be a target = self rows, never written) +
 * scope + mode copy|mirror (PAN/TILT reflected 1-v). Preview from
 * the live programmer, roles clone|already|missing-target|
 * no-source|self; stale guard covers target AND source live moves
 * on every row. Preview recomputes and may change scope/mode.
 * Apply/undo/persistence rules mirror home (nothing persisted). */
int lumen_engine_clone_capture(LumenEngine* e, int source_fixture,
                               const char* targets_csv, const char* scope,
                               const char* mode);
int lumen_engine_clone_preview(LumenEngine* e, const char* scope,
                               const char* mode);
int lumen_engine_clone_clear_preview(LumenEngine* e);
int lumen_engine_clone_apply(LumenEngine* e);
int lumen_engine_clone_discard(LumenEngine* e);
int lumen_engine_clone_undo(LumenEngine* e);
int lumen_engine_clone_redo(LumenEngine* e);
int lumen_engine_clone_captured(LumenEngine* e);
int lumen_engine_clone_count(LumenEngine* e);
int lumen_engine_clone_changed_count(LumenEngine* e);
int lumen_engine_clone_stale_count(LumenEngine* e);
int lumen_engine_clone_preview_value(LumenEngine* e, int fixture_id,
                                     const char* attribute, double* out);
int lumen_engine_clone_state_json(LumenEngine* e, char* buf, int buf_len);
/* Progdata profile + stored->live session (no output layer; TX
 * OFF). Engine-owned profile: groups/selections/templates/stored
 * programmer values (strict int 0..255, attributes normalized
 * uppercase, caps declared in show_engine.hpp), persisted in the
 * show file (SHOWEXEC marker + hex codec; old codec loads the
 * empty default). Template apply edits STORED values only
 * (CP366 semantics); capture/preview/apply is the separate
 * explicit stored->live transfer into the programmer (pri 40),
 * stale-guarded on every row incl. already/missing-slot
 * (missing-slot never written). Fixture lists are strict CSV
 * (empty allowed for group/selection registry, refused for
 * template apply); template values are "attribute=value,..."
 * (int 0..255, normalization collisions refused). Two undo
 * domains cap 32: progdata_undo/redo = profile, session_undo/
 * redo = stored->live session (apply guarded). Search params
 * are view-only. Refusals set last_error, state unchanged. */
int lumen_engine_progdata_add_group(LumenEngine* e, const char* id,
                                    const char* name,
                                    const char* fixtures_csv);
int lumen_engine_progdata_replace_group(LumenEngine* e, const char* id,
                                        const char* name,
                                        const char* fixtures_csv);
int lumen_engine_progdata_remove_group(LumenEngine* e, const char* id);
int lumen_engine_progdata_add_selection(LumenEngine* e, const char* id,
                                        const char* name,
                                        const char* fixtures_csv);
int lumen_engine_progdata_replace_selection(LumenEngine* e, const char* id,
                                            const char* name,
                                            const char* fixtures_csv);
int lumen_engine_progdata_remove_selection(LumenEngine* e, const char* id);
int lumen_engine_progdata_add_template(LumenEngine* e, const char* id,
                                       const char* name,
                                       const char* values_csv);
int lumen_engine_progdata_replace_template(LumenEngine* e, const char* id,
                                           const char* name,
                                           const char* values_csv);
int lumen_engine_progdata_remove_template(LumenEngine* e, const char* id);
int lumen_engine_progdata_apply_template_stored(
    LumenEngine* e, const char* template_id, const char* fixtures_csv);
int lumen_engine_progdata_apply_template_group_stored(
    LumenEngine* e, const char* template_id, const char* group_id);
int lumen_engine_progdata_apply_template_selection_stored(
    LumenEngine* e, const char* template_id, const char* selection_id);
int lumen_engine_progdata_set_stored_value(LumenEngine* e, int fixture_id,
                                           const char* attribute,
                                           int value);
int lumen_engine_progdata_remove_stored_value(LumenEngine* e,
                                              int fixture_id,
                                              const char* attribute);
int lumen_engine_progdata_clear_stored_values(LumenEngine* e);
int lumen_engine_progdata_set_profile_name(LumenEngine* e,
                                           const char* name);
int lumen_engine_progdata_import_profile(LumenEngine* e,
                                         const char* encoded);
int lumen_engine_progdata_export_profile(LumenEngine* e, char* buf,
                                         int buf_len);
int lumen_engine_progdata_search_groups(LumenEngine* e, const char* text,
                                        int fixture, int min_count,
                                        int max_count, int sort_idx,
                                        int descending);
int lumen_engine_progdata_search_selections(LumenEngine* e,
                                            const char* text,
                                            int fixture, int min_count,
                                            int max_count, int sort_idx,
                                            int descending);
int lumen_engine_progdata_capture_stored(LumenEngine* e);
int lumen_engine_progdata_preview(LumenEngine* e);
int lumen_engine_progdata_clear_preview(LumenEngine* e);
int lumen_engine_progdata_apply(LumenEngine* e);
int lumen_engine_progdata_discard(LumenEngine* e);
int lumen_engine_progdata_session_undo(LumenEngine* e);
int lumen_engine_progdata_session_redo(LumenEngine* e);
int lumen_engine_progdata_undo(LumenEngine* e);
int lumen_engine_progdata_redo(LumenEngine* e);
int lumen_engine_progdata_captured(LumenEngine* e);
int lumen_engine_progdata_count(LumenEngine* e);
int lumen_engine_progdata_changed_count(LumenEngine* e);
int lumen_engine_progdata_stale_count(LumenEngine* e);
/* 1 = preview present (*out set), 0 = row without preview,
 * -1 = not in session / bad args. */
int lumen_engine_progdata_preview_value(LumenEngine* e, int fixture_id,
                                        const char* attribute,
                                        double* out);
int lumen_engine_progdata_state_json(LumenEngine* e, char* buf,
                                     int buf_len);
/* Attrdata profile + stored->live session (no output layer; TX
 * OFF). Engine-owned profile: attribute registry (scalar/color/
 * beam/depth), named colors, preset/template catalogs, persisted
 * in the show file (SHOWEXEC marker + hex full snapshot; old
 * codec loads the empty default). Preset/template/color apply
 * edits the STORED registry only (CP369 semantics);
 * capture(selection_csv)/preview/apply is the separate explicit
 * stored->live transfer into the programmer (pri 40) with the
 * declared writable mapping (scalar % or 0..1, color RGBW /255,
 * beam %; depth/other units unsupported, never written),
 * stale-guarded on every row incl. already/missing-slot/
 * unsupported (missing/unsupported never written, duplicate
 * programmer identities refused). Attribute values are
 * "kind" + CSV (scalar "75", color "255,96,0,0", beam 6 values,
 * depth 3 values); preset/template save captures attribute ids
 * CSV. Import/export is the core LUMEN-ATTRDATA codec (name +
 * registry only, colors/catalogs kept on import). Two undo
 * domains cap 32: attrdata_undo/redo = profile, session_undo/
 * redo = stored->live session (apply guarded). Search params
 * are view-only. Refusals set last_error, state unchanged. */
int lumen_engine_attrdata_set_attribute(LumenEngine* e, const char* id,
                                        const char* label,
                                        const char* unit,
                                        const char* kind,
                                        const char* value_csv);
int lumen_engine_attrdata_remove_attribute(LumenEngine* e,
                                           const char* id);
int lumen_engine_attrdata_clear_attributes(LumenEngine* e);
int lumen_engine_attrdata_add_color(LumenEngine* e, const char* name,
                                    int r, int g, int b, int w);
int lumen_engine_attrdata_replace_color(LumenEngine* e, const char* name,
                                        int r, int g, int b, int w);
int lumen_engine_attrdata_remove_color(LumenEngine* e, const char* name);
int lumen_engine_attrdata_apply_color_stored(LumenEngine* e,
                                             const char* name,
                                             const char* attribute_id);
int lumen_engine_attrdata_save_preset(LumenEngine* e, const char* id,
                                      const char* name,
                                      const char* attribute_ids_csv);
int lumen_engine_attrdata_replace_preset(LumenEngine* e, const char* id,
                                         const char* name,
                                         const char* attribute_ids_csv);
int lumen_engine_attrdata_remove_preset(LumenEngine* e, const char* id);
int lumen_engine_attrdata_apply_preset_stored(LumenEngine* e,
                                              const char* id);
int lumen_engine_attrdata_save_template(LumenEngine* e, const char* id,
                                        const char* name,
                                        const char* attribute_ids_csv);
int lumen_engine_attrdata_replace_template(
    LumenEngine* e, const char* id, const char* name,
    const char* attribute_ids_csv);
int lumen_engine_attrdata_remove_template(LumenEngine* e, const char* id);
int lumen_engine_attrdata_apply_template_stored(LumenEngine* e,
                                                const char* id);
int lumen_engine_attrdata_set_profile_name(LumenEngine* e,
                                           const char* name);
int lumen_engine_attrdata_import_profile(LumenEngine* e,
                                         const char* encoded);
int lumen_engine_attrdata_export_profile(LumenEngine* e, char* buf,
                                         int buf_len);
int lumen_engine_attrdata_search_attributes(LumenEngine* e,
                                            const char* text,
                                            int kind_idx, int sort_idx,
                                            int descending);
int lumen_engine_attrdata_search_colors(LumenEngine* e, const char* text,
                                        int descending);
int lumen_engine_attrdata_search_presets(LumenEngine* e, const char* text,
                                         int descending);
int lumen_engine_attrdata_capture(LumenEngine* e,
                                  const char* selection_csv);
int lumen_engine_attrdata_preview(LumenEngine* e);
int lumen_engine_attrdata_clear_preview(LumenEngine* e);
int lumen_engine_attrdata_apply(LumenEngine* e);
int lumen_engine_attrdata_discard(LumenEngine* e);
int lumen_engine_attrdata_session_undo(LumenEngine* e);
int lumen_engine_attrdata_session_redo(LumenEngine* e);
int lumen_engine_attrdata_undo(LumenEngine* e);
int lumen_engine_attrdata_redo(LumenEngine* e);
int lumen_engine_attrdata_captured(LumenEngine* e);
int lumen_engine_attrdata_count(LumenEngine* e);
int lumen_engine_attrdata_changed_count(LumenEngine* e);
int lumen_engine_attrdata_stale_count(LumenEngine* e);
/* 1 = preview present (*out set), 0 = row without writable
 * preview, -1 = not in session / bad args. */
int lumen_engine_attrdata_preview_value(LumenEngine* e, int fixture_id,
                                        const char* attribute,
                                        double* out);
int lumen_engine_attrdata_state_json(LumenEngine* e, char* buf,
                                     int buf_len);

/* Paldata profile + palette->live session (no output layer; TX
 * OFF). Engine-owned profile: CP402 gradient palette registry
 * (locked/favorite/note/order), user templates, AI teach feedback
 * and saved searches, persisted in the show file (SHOWEXEC
 * marker + hex full snapshot; old codec loads the empty
 * default). capture(selection_csv, palette_id, offset, spread,
 * reverse)/preview/apply samples the gradient across the ordered
 * selection (t = offset + spread*i/(n-1), reverse flips, single
 * fixture t = offset; step/linear + sRGB/linear-light declared,
 * cyclic wraps t==1 to 0, alpha premultiplies RGB, no WHITE/
 * DIMMER written) into RED/GREEN/BLUE programmer values
 * (pri 40), stale-guarded on every row (missing-slot never
 * written, duplicates/unpatched refused). Palette stops are
 * "pos:#RRGGBB[AA],..." CSV; import/export is the core
 * LUMEN-PALDATA codec (registry only, templates/teach/searches
 * kept on import; policy 0 reject|1 skip|2 replace-unlocked|
 * 3 rename-incoming). Two undo domains cap 32: paldata_undo/
 * redo = profile, session_undo/redo = palette->live session
 * (apply guarded). Search/proposal/batch/import/report results
 * are transient. Refusals set last_error, state unchanged
 * (batch/import/propose results still land in state_json). */
int lumen_engine_paldata_add_palette(LumenEngine* e, const char* id,
                                     const char* name,
                                     const char* tags_csv,
                                     const char* stops_csv,
                                     int interpolation,
                                     int color_space, int cyclic);
int lumen_engine_paldata_replace_palette(LumenEngine* e, const char* id,
                                         const char* name,
                                         const char* tags_csv,
                                         const char* stops_csv,
                                         int interpolation,
                                         int color_space, int cyclic);
int lumen_engine_paldata_remove_palette(LumenEngine* e, const char* id);
int lumen_engine_paldata_instantiate_preset(LumenEngine* e,
                                            const char* key,
                                            const char* new_id);
int lumen_engine_paldata_set_locked(LumenEngine* e, const char* id,
                                    int value);
int lumen_engine_paldata_set_favorite(LumenEngine* e, const char* id,
                                      int value);
int lumen_engine_paldata_set_note(LumenEngine* e, const char* id,
                                  const char* note);
int lumen_engine_paldata_move_palette(LumenEngine* e, const char* id,
                                      int new_index);
int lumen_engine_paldata_rename_palette(LumenEngine* e, const char* id,
                                        const char* new_id);
int lumen_engine_paldata_duplicate_palette(LumenEngine* e,
                                           const char* id,
                                           const char* new_id);
int lumen_engine_paldata_add_template(LumenEngine* e, const char* name,
                                      const char* palette_id);
int lumen_engine_paldata_instantiate_template(LumenEngine* e,
                                              const char* name,
                                              const char* new_id);
int lumen_engine_paldata_remove_template(LumenEngine* e,
                                         const char* name);
int lumen_engine_paldata_rename_template(LumenEngine* e,
                                         const char* name,
                                         const char* new_name);
int lumen_engine_paldata_batch(LumenEngine* e, const char* op,
                               const char* ids_csv,
                               const char* value_text, int value_int);
int lumen_engine_paldata_report(LumenEngine* e, int format_idx);
int lumen_engine_paldata_import_data(LumenEngine* e,
                                     const char* encoded,
                                     int policy_idx);
int lumen_engine_paldata_export_data(LumenEngine* e, char* buf,
                                     int buf_len);
int lumen_engine_paldata_set_profile_name(LumenEngine* e,
                                          const char* name);
int lumen_engine_paldata_search(LumenEngine* e, const char* text,
                                const char* tags_csv, int sort_idx,
                                int descending, int favorites_only,
                                int locked_only);
int lumen_engine_paldata_save_search(LumenEngine* e, const char* name);
int lumen_engine_paldata_apply_saved_search(LumenEngine* e,
                                            const char* name);
int lumen_engine_paldata_delete_saved_search(LumenEngine* e,
                                             const char* name);
int lumen_engine_paldata_propose(LumenEngine* e, const char* mood,
                                 const char* tags_csv, int stop_count,
                                 int cyclic, int interpolation);
int lumen_engine_paldata_preview_proposal(LumenEngine* e,
                                          const char* palette_id);
int lumen_engine_paldata_apply_proposal(LumenEngine* e,
                                        const char* palette_id);
int lumen_engine_paldata_teach(LumenEngine* e, int mode);
int lumen_engine_paldata_capture(LumenEngine* e,
                                 const char* selection_csv,
                                 const char* palette_id, double offset,
                                 double spread, int reverse);
int lumen_engine_paldata_preview(LumenEngine* e);
int lumen_engine_paldata_clear_preview(LumenEngine* e);
int lumen_engine_paldata_apply(LumenEngine* e);
int lumen_engine_paldata_discard(LumenEngine* e);
int lumen_engine_paldata_session_undo(LumenEngine* e);
int lumen_engine_paldata_session_redo(LumenEngine* e);
int lumen_engine_paldata_undo(LumenEngine* e);
int lumen_engine_paldata_redo(LumenEngine* e);
int lumen_engine_paldata_captured(LumenEngine* e);
int lumen_engine_paldata_count(LumenEngine* e);
int lumen_engine_paldata_changed_count(LumenEngine* e);
int lumen_engine_paldata_stale_count(LumenEngine* e);
/* 1 = preview present (*out set), 0 = row without preview,
 * -1 = not in session / bad args. */
int lumen_engine_paldata_preview_value(LumenEngine* e, int fixture_id,
                                       const char* attribute,
                                       double* out);
int lumen_engine_paldata_state_json(LumenEngine* e, char* buf,
                                    int buf_len);

/* Macrodata profile + inert macro-library layer (declared layer,
 * pri 40 ordering, never rendered; TX OFF). Engine-owned profile:
 * CP404 macro/trigger registry (locked/favorite/note/order), user
 * templates, presets, AI teach feedback and saved searches, plus
 * the applied live library, persisted in the show file (SHOWEXEC
 * marker + hex full snapshot; old codec loads the empty default).
 * capture/preview/apply copies identity rows (macro.id, trigger
 * identity inside the record) from profile to the declared inert
 * macro-library layer, stale/locked-live guarded atomically; the
 * programmer and output layers are untouched and NO macro/trigger
 * is ever executed (enabled is a stored flag, trigger type/value
 * are opaque, no listener/scheduler/dispatcher). Add/replace take
 * one optional trigger (id "t1") when trigger_type is non-empty,
 * mirroring the core C API. Import/export is the core
 * LUMEN-MACRO-PROFILE codec (registry only, templates/presets/
 * teach/searches kept on import; policy 0 reject|1 skip|
 * 2 replace-unlocked|3 rename-incoming). Two undo domains cap 32:
 * macrodata_undo/redo = profile, session_undo/redo = profile->live
 * session (apply guarded, no-clobber). Search/proposal/batch/
 * import/report results are transient. Refusals set last_error,
 * state unchanged (batch/import/propose results still land in
 * state_json). */
int lumen_engine_macrodata_add_macro(LumenEngine* e, const char* id,
                                     const char* name,
                                     const char* description,
                                     const char* tags_csv, int enabled,
                                     const char* trigger_type,
                                     const char* trigger_value);
int lumen_engine_macrodata_replace_macro(LumenEngine* e, const char* id,
                                         const char* name,
                                         const char* description,
                                         const char* tags_csv, int enabled,
                                         const char* trigger_type,
                                         const char* trigger_value);
int lumen_engine_macrodata_remove_macro(LumenEngine* e, const char* id);
int lumen_engine_macrodata_set_enabled(LumenEngine* e, const char* id,
                                       int value);
int lumen_engine_macrodata_set_locked(LumenEngine* e, const char* id,
                                      int value);
int lumen_engine_macrodata_set_favorite(LumenEngine* e, const char* id,
                                        int value);
int lumen_engine_macrodata_set_note(LumenEngine* e, const char* id,
                                    const char* note);
int lumen_engine_macrodata_move_macro(LumenEngine* e, const char* id,
                                      int new_index);
int lumen_engine_macrodata_rename_macro(LumenEngine* e, const char* id,
                                        const char* new_id);
int lumen_engine_macrodata_duplicate_macro(LumenEngine* e,
                                           const char* id,
                                           const char* new_id);
int lumen_engine_macrodata_add_template(LumenEngine* e,
                                        const char* template_id,
                                        const char* name,
                                        const char* macro_id);
int lumen_engine_macrodata_instantiate_template(LumenEngine* e,
                                                const char* template_id,
                                                const char* new_id);
int lumen_engine_macrodata_remove_template(LumenEngine* e,
                                           const char* template_id);
int lumen_engine_macrodata_rename_template(LumenEngine* e,
                                           const char* template_id,
                                           const char* new_name);
int lumen_engine_macrodata_apply_preset(LumenEngine* e,
                                        const char* preset_id,
                                        int replace);
int lumen_engine_macrodata_batch(LumenEngine* e, const char* op,
                                 const char* ids_csv,
                                 const char* value_text, int value_int);
int lumen_engine_macrodata_report(LumenEngine* e, int format_idx);
int lumen_engine_macrodata_import_data(LumenEngine* e,
                                       const char* encoded,
                                       int policy_idx);
int lumen_engine_macrodata_export_data(LumenEngine* e, char* buf,
                                       int buf_len);
int lumen_engine_macrodata_set_profile_name(LumenEngine* e,
                                            const char* name);
int lumen_engine_macrodata_search(LumenEngine* e, const char* text,
                                  const char* tag, int enabled_filter,
                                  int sort_idx, int descending,
                                  int favorites_only, int locked_only);
int lumen_engine_macrodata_save_search(LumenEngine* e, const char* name);
int lumen_engine_macrodata_apply_saved_search(LumenEngine* e,
                                              const char* name);
int lumen_engine_macrodata_delete_saved_search(LumenEngine* e,
                                               const char* name);
int lumen_engine_macrodata_propose(LumenEngine* e, const char* purpose,
                                   const char* tags_csv,
                                   int trigger_count, int enabled);
int lumen_engine_macrodata_preview_proposal(LumenEngine* e,
                                            const char* macro_id);
int lumen_engine_macrodata_apply_proposal(LumenEngine* e,
                                          const char* macro_id);
int lumen_engine_macrodata_teach(LumenEngine* e, int mode);
int lumen_engine_macrodata_capture(LumenEngine* e);
int lumen_engine_macrodata_preview(LumenEngine* e);
int lumen_engine_macrodata_clear_preview(LumenEngine* e);
int lumen_engine_macrodata_apply(LumenEngine* e);
int lumen_engine_macrodata_discard(LumenEngine* e);
int lumen_engine_macrodata_session_undo(LumenEngine* e);
int lumen_engine_macrodata_session_redo(LumenEngine* e);
int lumen_engine_macrodata_undo(LumenEngine* e);
int lumen_engine_macrodata_redo(LumenEngine* e);
int lumen_engine_macrodata_captured(LumenEngine* e);
int lumen_engine_macrodata_count(LumenEngine* e);
int lumen_engine_macrodata_changed_count(LumenEngine* e);
int lumen_engine_macrodata_stale_count(LumenEngine* e);
int lumen_engine_macrodata_live_count(LumenEngine* e);
int lumen_engine_macrodata_state_json(LumenEngine* e, char* buf,
                                      int buf_len);

/* Teachdata profile + inert teach-library layer (declared layer,
 * pri 40 ordering, never rendered; TX OFF). Engine-owned profile:
 * CP393 Teach example registry (synthetic factory templates +
 * user examples, locked/favorite/order), AI Teach feedback
 * counters and saved searches, plus the applied live library,
 * persisted in the show file (SHOWEXEC marker + hex full
 * snapshot; old codec loads the empty default).
 * capture/preview/apply copies identity rows (example.id) from
 * profile to the declared inert teach-library layer,
 * stale/locked-live guarded atomically; the programmer and
 * output layers are untouched, palette/energy have no fixture/
 * attribute mapping in the core, no Director inference runs and
 * no teach intent is executed (apply_intent records usage only,
 * core semantics; preview_situation/example are transient).
 * set_example mirrors the core editor (identity/history fields
 * preserved, changed source refused, builtin provenance guard:
 * a builtin stays an exact factory template or its rename "-N"
 * variant). Import/export is the core LUMEN-TEACHDATA/1 codec
 * (registry only, teach counters/saved searches kept on import,
 * imported counters do not exist; policy 0 skip|1 replace|
 * 2 rename-incoming, all-or-nothing + builtin guard). Two undo
 * domains cap 32: teachdata_undo/redo = profile (counters
 * included), session_undo/redo = profile->live session (apply
 * guarded, no-clobber). Search/preview/batch/import/report
 * results are transient. Refusals set last_error, state
 * unchanged (batch/import results still land in state_json).
 * tags/palette/ids: comma-separated. situation/feedback/source:
 * core names ("" = any in search). sort_idx: 0 registry, 1 name,
 * 2 situation, 3 rating, 4 energy, 5 updated, 6 usage. teach
 * mode: 0 accepted, 1 rejected, 2 edited. batch op: favorite,
 * unfavorite, add-tag, remove-tag, move-session, rating,
 * prefix-name, delete. report format: 0 text, 1 csv, 2 markdown. */
int lumen_engine_teachdata_set_example(LumenEngine* e, const char* id,
                                       const char* name,
                                       const char* session,
                                       const char* description,
                                       const char* situation,
                                       const char* tags_csv,
                                       const char* palette_csv,
                                       double energy, double intensity,
                                       double movement,
                                       double confidence,
                                       int tempo_bpm, int rating,
                                       const char* feedback,
                                       const char* feedback_note,
                                       const char* source,
                                       int favorite, int is_template);
int lumen_engine_teachdata_remove_example(LumenEngine* e,
                                          const char* id);
int lumen_engine_teachdata_move_example(LumenEngine* e,
                                        const char* id,
                                        int new_index);
int lumen_engine_teachdata_duplicate_example(LumenEngine* e,
                                             const char* id,
                                             const char* new_id);
int lumen_engine_teachdata_set_locked(LumenEngine* e, const char* id,
                                      int value);
int lumen_engine_teachdata_set_favorite(LumenEngine* e,
                                        const char* id, int value);
int lumen_engine_teachdata_load_templates(LumenEngine* e);
int lumen_engine_teachdata_instantiate_template(LumenEngine* e,
                                                const char* template_id,
                                                const char* new_id,
                                                const char* name,
                                                int day);
int lumen_engine_teachdata_record_use(LumenEngine* e, const char* id,
                                      int day);
int lumen_engine_teachdata_teach(LumenEngine* e, const char* id,
                                 int mode);
int lumen_engine_teachdata_preview_example(LumenEngine* e,
                                           const char* id);
int lumen_engine_teachdata_apply_intent(LumenEngine* e,
                                        const char* id, int day);
int lumen_engine_teachdata_preview_situation(LumenEngine* e,
                                             const char* situation,
                                             int min_rating);
int lumen_engine_teachdata_batch(LumenEngine* e, const char* op,
                                 const char* ids_csv,
                                 const char* value_text,
                                 int value_int);
int lumen_engine_teachdata_report(LumenEngine* e, int format_idx);
int lumen_engine_teachdata_import_data(LumenEngine* e,
                                       const char* encoded,
                                       int policy_idx);
int lumen_engine_teachdata_export_data(LumenEngine* e, char* buf,
                                       int buf_len);
int lumen_engine_teachdata_set_profile_name(LumenEngine* e,
                                            const char* name);
int lumen_engine_teachdata_search(LumenEngine* e, const char* text,
                                  const char* tag,
                                  const char* session,
                                  const char* situation,
                                  const char* feedback,
                                  int favorites_only,
                                  int templates_only,
                                  int builtin_only, int min_rating,
                                  double min_energy,
                                  double max_energy, int sort_idx,
                                  int descending);
int lumen_engine_teachdata_save_search(LumenEngine* e,
                                       const char* name);
int lumen_engine_teachdata_apply_saved_search(LumenEngine* e,
                                              const char* name);
int lumen_engine_teachdata_delete_saved_search(LumenEngine* e,
                                               const char* name);
int lumen_engine_teachdata_capture(LumenEngine* e);
int lumen_engine_teachdata_preview(LumenEngine* e);
int lumen_engine_teachdata_clear_preview(LumenEngine* e);
int lumen_engine_teachdata_apply(LumenEngine* e);
int lumen_engine_teachdata_discard(LumenEngine* e);
int lumen_engine_teachdata_session_undo(LumenEngine* e);
int lumen_engine_teachdata_session_redo(LumenEngine* e);
int lumen_engine_teachdata_undo(LumenEngine* e);
int lumen_engine_teachdata_redo(LumenEngine* e);
int lumen_engine_teachdata_captured(LumenEngine* e);
int lumen_engine_teachdata_count(LumenEngine* e);
int lumen_engine_teachdata_changed_count(LumenEngine* e);
int lumen_engine_teachdata_stale_count(LumenEngine* e);
int lumen_engine_teachdata_live_count(LumenEngine* e);
int lumen_engine_teachdata_state_json(LumenEngine* e, char* buf,
                                      int buf_len);

/* Userdata profile + inert user-library layer (declared layer,
 * pri 40 ordering, never rendered; TX OFF). Engine-owned profile:
 * S27.91 Store (user profiles, profile templates, saved session
 * records; locked/favorite/note/order), AI Teach feedback
 * (counters + rejected signatures) and saved searches, plus the
 * applied live library, persisted in the show file (SHOWEXEC
 * marker + hex full snapshot, cap 1 MiB decoded; old codec loads
 * the empty default). capture/preview/apply copies identity rows
 * (kind:id) from profile to the declared inert user-library
 * layer, stale/locked-live guarded atomically; programmer/output
 * untouched, no login/auth performed, no credential stored
 * (credential-like preference keys refused by the core; snapshot
 * is an envelope, not encryption), no current operator/locale/
 * theme set, saved session records trigger nothing, AI proposal
 * apply is a validated profile-domain commit only and is never
 * applied to the live layer automatically. Import/export is the
 * core LUMEN-USERDATA-2/1 codec (Store only, Teach/saved searches
 * kept on import; import_data replaces, policy 0 reject|1 skip|
 * 2 replace-unlocked|3 rename-incoming merges atomically). Two
 * undo domains cap 32: userdata_undo/redo = profile (Teach/saved
 * searches included), session_undo/redo = profile->live session
 * (apply guarded, no-clobber). Search/proposal/batch/import/
 * report/codec-preview results are transient. Refusals set
 * last_error, state unchanged. tags: comma-separated.
 * preferences: "key=value;key2=value2". sort_idx: 0 id, 1 name,
 * 2 locale, 3 registry, 4 favorite, 5 theme. teach mode:
 * 0 accepted, 1 rejected, 2 edited. batch op: delete, add-tag,
 * remove-tag, prefix-name, favorite, lock, set-locale, set-theme.
 * report format: 0 text, 1 csv, 2 markdown. */
int lumen_engine_userdata_set_profile(LumenEngine* e,
                                      const char* id,
                                      const char* display_name,
                                      const char* locale,
                                      const char* theme,
                                      const char* tags_csv,
                                      const char* preferences);
int lumen_engine_userdata_remove_profile(LumenEngine* e,
                                         const char* id);
int lumen_engine_userdata_set_template(LumenEngine* e,
                                       const char* id,
                                       const char* name,
                                       const char* locale,
                                       const char* theme,
                                       const char* tags_csv,
                                       const char* preferences);
int lumen_engine_userdata_remove_template(LumenEngine* e,
                                          const char* id);
int lumen_engine_userdata_apply_template(LumenEngine* e,
                                         const char* profile_id,
                                         const char* template_id);
int lumen_engine_userdata_set_session(LumenEngine* e,
                                      const char* id,
                                      const char* profile_id,
                                      const char* started_at,
                                      const char* last_seen_at);
int lumen_engine_userdata_remove_session(LumenEngine* e,
                                         const char* id);
int lumen_engine_userdata_preview_profile_codec(LumenEngine* e,
                                                const char* id);
int lumen_engine_userdata_set_locked(LumenEngine* e,
                                     const char* id, int value);
int lumen_engine_userdata_set_favorite(LumenEngine* e,
                                       const char* id, int value);
int lumen_engine_userdata_set_note(LumenEngine* e, const char* id,
                                   const char* note);
int lumen_engine_userdata_move_profile(LumenEngine* e,
                                       const char* id,
                                       int new_index);
int lumen_engine_userdata_rename_profile(LumenEngine* e,
                                         const char* id,
                                         const char* new_id);
int lumen_engine_userdata_duplicate_profile(LumenEngine* e,
                                            const char* id,
                                            const char* new_id);
int lumen_engine_userdata_add_template_from_profile(
    LumenEngine* e, const char* template_id, const char* name,
    const char* profile_id);
int lumen_engine_userdata_rename_template(LumenEngine* e,
                                          const char* template_id,
                                          const char* new_name);
int lumen_engine_userdata_instantiate_template(
    LumenEngine* e, const char* template_id,
    const char* profile_id, const char* display_name);
int lumen_engine_userdata_batch(LumenEngine* e, const char* op,
                                const char* ids_csv,
                                const char* value_text,
                                int value_int);
int lumen_engine_userdata_report(LumenEngine* e, int format_idx);
int lumen_engine_userdata_import_data(LumenEngine* e,
                                      const char* encoded);
int lumen_engine_userdata_import_policy(LumenEngine* e,
                                        const char* encoded,
                                        int policy_idx);
int lumen_engine_userdata_export_data(LumenEngine* e, char* buf,
                                      int buf_len);
int lumen_engine_userdata_set_profile_name(LumenEngine* e,
                                           const char* name);
int lumen_engine_userdata_search(LumenEngine* e, const char* text,
                                 const char* locale,
                                 const char* tag, int sort_idx,
                                 int descending,
                                 int favorites_only,
                                 int locked_only,
                                 int has_sessions_only);
int lumen_engine_userdata_save_search(LumenEngine* e,
                                      const char* name);
int lumen_engine_userdata_apply_saved_search(LumenEngine* e,
                                             const char* name);
int lumen_engine_userdata_delete_saved_search(LumenEngine* e,
                                              const char* name);
int lumen_engine_userdata_propose(LumenEngine* e,
                                  const char* purpose,
                                  const char* tags_csv,
                                  int favorite,
                                  const char* locale);
int lumen_engine_userdata_preview_proposal(LumenEngine* e,
                                           const char* profile_id);
int lumen_engine_userdata_apply_proposal(LumenEngine* e,
                                         const char* profile_id);
int lumen_engine_userdata_teach(LumenEngine* e, int mode);
int lumen_engine_userdata_capture(LumenEngine* e);
int lumen_engine_userdata_preview(LumenEngine* e);
int lumen_engine_userdata_clear_preview(LumenEngine* e);
int lumen_engine_userdata_apply(LumenEngine* e);
int lumen_engine_userdata_discard(LumenEngine* e);
int lumen_engine_userdata_session_undo(LumenEngine* e);
int lumen_engine_userdata_session_redo(LumenEngine* e);
int lumen_engine_userdata_undo(LumenEngine* e);
int lumen_engine_userdata_redo(LumenEngine* e);
int lumen_engine_userdata_captured(LumenEngine* e);
int lumen_engine_userdata_count(LumenEngine* e);
int lumen_engine_userdata_changed_count(LumenEngine* e);
int lumen_engine_userdata_stale_count(LumenEngine* e);
int lumen_engine_userdata_live_count(LumenEngine* e);
int lumen_engine_userdata_state_json(LumenEngine* e, char* buf,
                                     int buf_len);

/* Tcdata profile + inert timecode-library layer (declared
 * layer, pri 40 / catalogOrder 40 ordering, never rendered;
 * TX OFF). Engine-owned profile: S23.91 CueRegistry (encode
 * profile singleton + timecode cues + user templates;
 * locked/favorite/note/tags/order), AI Teach feedback
 * (counters + rejected signatures) and saved searches, plus
 * the applied live catalog, persisted in the show file
 * (SHOWEXEC marker + hex full snapshot, cap 1 MiB decoded; old
 * codec loads the empty default). capture/preview/apply copies
 * identity rows (profile:default, cue:id, template:id) from
 * profile to the declared inert timecode-library layer,
 * stale/locked-live guarded atomically; programmer/cue/
 * playback/output untouched, no timecode device/source/clock
 * read, no current position/transport, enabled flag arms and
 * fires nothing, AI proposal apply is a validated
 * profile-domain commit only and is never applied to the live
 * catalog automatically, request_output(1) always refused.
 * Import/export is the core LUMEN-TCDATA/2/1 codec
 * (CueRegistry only, Teach/saved searches kept on import;
 * import_data replaces, policy 0 reject|1 skip|
 * 2 replace-unlocked|3 rename-incoming merges atomically).
 * Two undo domains cap 32: tcdata_undo/redo = profile (Teach/
 * saved searches included), session_undo/redo =
 * profile->live session (apply guarded, no-clobber). Search/
 * proposal/batch/import/report results are transient.
 * Refusals set last_error, state unchanged. tags/ids:
 * comma-separated. timecode_text: HH:MM:SS:FF (HH:MM:SS;FF
 * drop-frame) at the encode profile. enabled_idx: -1 any,
 * 0 disabled, 1 enabled. sort_idx: 0 id, 1 label, 2 timecode,
 * 3 registry, 4 favorite. teach mode: 0 accepted, 1 rejected,
 * 2 edited. batch op: delete, add-tag, remove-tag,
 * prefix-label, favorite, lock, enable, disable,
 * shift-seconds. report format: 0 text, 1 csv, 2 markdown. */
int lumen_engine_tcdata_set_encode_profile_preset(
    LumenEngine* e, const char* name);
int lumen_engine_tcdata_set_encode_profile(
    LumenEngine* e, int fps_num, int fps_den, int drop_frame);
int lumen_engine_tcdata_set_cue(LumenEngine* e, const char* id,
                                const char* label,
                                const char* timecode_text,
                                int enabled, const char* tags_csv);
int lumen_engine_tcdata_remove_cue(LumenEngine* e,
                                   const char* id);
int lumen_engine_tcdata_apply_template(
    LumenEngine* e, const char* template_name, const char* id);
int lumen_engine_tcdata_set_locked(LumenEngine* e,
                                   const char* id, int value);
int lumen_engine_tcdata_set_favorite(LumenEngine* e,
                                     const char* id, int value);
int lumen_engine_tcdata_set_note(LumenEngine* e, const char* id,
                                 const char* note);
int lumen_engine_tcdata_set_tags(LumenEngine* e, const char* id,
                                 const char* tags_csv);
int lumen_engine_tcdata_move_cue(LumenEngine* e, const char* id,
                                 int new_index);
int lumen_engine_tcdata_rename_cue(LumenEngine* e,
                                   const char* id,
                                   const char* new_id);
int lumen_engine_tcdata_duplicate_cue(LumenEngine* e,
                                      const char* id,
                                      const char* new_id);
int lumen_engine_tcdata_set_template(
    LumenEngine* e, const char* id, const char* name,
    const char* label, const char* timecode_text, int enabled,
    const char* tags_csv);
int lumen_engine_tcdata_remove_template(LumenEngine* e,
                                        const char* id);
int lumen_engine_tcdata_rename_template(
    LumenEngine* e, const char* template_id,
    const char* new_name);
int lumen_engine_tcdata_add_template_from_cue(
    LumenEngine* e, const char* template_id, const char* name,
    const char* cue_id);
int lumen_engine_tcdata_batch(LumenEngine* e, const char* op,
                              const char* ids_csv,
                              const char* value_text,
                              int value_int);
int lumen_engine_tcdata_report(LumenEngine* e, int format_idx);
int lumen_engine_tcdata_import_data(LumenEngine* e,
                                    const char* encoded);
int lumen_engine_tcdata_import_policy(LumenEngine* e,
                                      const char* encoded,
                                      int policy_idx);
int lumen_engine_tcdata_export_data(LumenEngine* e, char* buf,
                                    int buf_len);
int lumen_engine_tcdata_set_profile_name(LumenEngine* e,
                                         const char* name);
int lumen_engine_tcdata_request_output(LumenEngine* e,
                                       int enabled);
int lumen_engine_tcdata_search(LumenEngine* e, const char* text,
                               int enabled_idx,
                               const char* from_text,
                               const char* through_text,
                               const char* tags_csv, int sort_idx,
                               int descending, int favorites_only,
                               int locked_only);
int lumen_engine_tcdata_save_search(LumenEngine* e,
                                    const char* name);
int lumen_engine_tcdata_apply_saved_search(LumenEngine* e,
                                           const char* name);
int lumen_engine_tcdata_delete_saved_search(LumenEngine* e,
                                            const char* name);
int lumen_engine_tcdata_propose(LumenEngine* e,
                                const char* purpose,
                                const char* tags_csv,
                                int favorite);
int lumen_engine_tcdata_preview_proposal(LumenEngine* e,
                                         const char* cue_id);
int lumen_engine_tcdata_apply_proposal(LumenEngine* e,
                                       const char* cue_id);
int lumen_engine_tcdata_teach(LumenEngine* e, int mode);
int lumen_engine_tcdata_capture(LumenEngine* e);
int lumen_engine_tcdata_preview(LumenEngine* e);
int lumen_engine_tcdata_clear_preview(LumenEngine* e);
int lumen_engine_tcdata_apply(LumenEngine* e);
int lumen_engine_tcdata_discard(LumenEngine* e);
int lumen_engine_tcdata_session_undo(LumenEngine* e);
int lumen_engine_tcdata_session_redo(LumenEngine* e);
int lumen_engine_tcdata_undo(LumenEngine* e);
int lumen_engine_tcdata_redo(LumenEngine* e);
int lumen_engine_tcdata_captured(LumenEngine* e);
int lumen_engine_tcdata_count(LumenEngine* e);
int lumen_engine_tcdata_changed_count(LumenEngine* e);
int lumen_engine_tcdata_stale_count(LumenEngine* e);
int lumen_engine_tcdata_live_count(LumenEngine* e);
int lumen_engine_tcdata_state_json(LumenEngine* e, char* buf,
                                   int buf_len);

/* Beatdata profile + inert beat-library layer (declared
 * layer, pri 40 / catalogOrder 40 ordering, never rendered;
 * TX OFF). Engine-owned profile: S22.91 Catalog (track
 * profiles with beat grids + grid presets; locked/favorite/
 * note/tags/order), AI Teach feedback (counters + rejected
 * signatures) and saved searches, plus the applied live
 * catalog, persisted in the show file (SHOWEXEC marker + hex
 * full snapshot, cap 1 MiB decoded; old codec loads the empty
 * default). capture/preview/apply copies identity rows
 * (profile:id, preset:id) from profile to the declared inert
 * beat-library layer, stale/locked-live guarded atomically;
 * programmer/cue/playback/output untouched, no audio device/
 * file read or analysed, no playback/current-track/beat
 * phase, AI proposal apply is a validated profile-domain
 * commit only and is never applied to the live catalog
 * automatically, request_output(1) always refused.
 * Import/export is the core LUMEN_BEATDATA/2 catalog codec
 * (Catalog only, Teach/saved searches kept on import;
 * import_data replaces, policy 0 reject|1 skip|
 * 2 replace-unlocked|3 rename-incoming merges atomically;
 * import_profile is the LUMEN_BEATDATA/1 single-profile
 * codec). Two undo domains cap 32: beatdata_undo/redo =
 * profile (Teach/saved searches included), session_undo/redo
 * = profile->live session (apply guarded, no-clobber).
 * Search/proposal/batch/import/report results are transient.
 * Refusals set last_error, state unchanged. tags/ids/markers:
 * comma-separated. min_ms/max_ms/min_bpm/max_bpm: -1 =
 * unbounded. sort_idx: 0 id, 1 title, 2 artist, 3 duration,
 * 4 bpm, 5 registry, 6 favorite. teach mode: 0 accepted,
 * 1 rejected, 2 edited. batch op: delete, add-tag,
 * remove-tag, prefix-title, favorite, lock, shift-offset-ms.
 * report format: 0 text, 1 csv, 2 markdown. */
int lumen_engine_beatdata_set_profile(
    LumenEngine* e, const char* id, const char* title,
    const char* artist, long long duration_ms,
    const char* tags_csv, const char* notes);
int lumen_engine_beatdata_remove_profile(LumenEngine* e,
                                         const char* id);
int lumen_engine_beatdata_set_grid(
    LumenEngine* e, const char* profile_id, const char* grid_id,
    double bpm, int beats_per_bar, long long offset_ms,
    double confidence, const char* markers_csv);
int lumen_engine_beatdata_remove_grid(LumenEngine* e,
                                      const char* profile_id,
                                      const char* grid_id);
int lumen_engine_beatdata_set_preset(
    LumenEngine* e, const char* id, const char* name, double bpm,
    int beats_per_bar, long long offset_ms, double confidence,
    const char* tags_csv);
int lumen_engine_beatdata_remove_preset(LumenEngine* e,
                                        const char* id);
int lumen_engine_beatdata_apply_preset(LumenEngine* e,
                                       const char* profile_id,
                                       const char* preset_id,
                                       const char* grid_id);
int lumen_engine_beatdata_set_locked(LumenEngine* e,
                                     const char* id, int value);
int lumen_engine_beatdata_set_favorite(LumenEngine* e,
                                       const char* id, int value);
int lumen_engine_beatdata_set_note(LumenEngine* e, const char* id,
                                   const char* note);
int lumen_engine_beatdata_set_tags(LumenEngine* e, const char* id,
                                   const char* tags_csv);
int lumen_engine_beatdata_move_profile(LumenEngine* e,
                                       const char* id,
                                       int new_index);
int lumen_engine_beatdata_rename_profile(LumenEngine* e,
                                         const char* id,
                                         const char* new_id);
int lumen_engine_beatdata_duplicate_profile(LumenEngine* e,
                                            const char* id,
                                            const char* new_id);
int lumen_engine_beatdata_set_preset_locked(LumenEngine* e,
                                            const char* id,
                                            int value);
int lumen_engine_beatdata_set_preset_favorite(LumenEngine* e,
                                              const char* id,
                                              int value);
int lumen_engine_beatdata_set_preset_note(LumenEngine* e,
                                          const char* id,
                                          const char* note);
int lumen_engine_beatdata_move_preset(LumenEngine* e,
                                      const char* id,
                                      int new_index);
int lumen_engine_beatdata_rename_preset(LumenEngine* e,
                                        const char* id,
                                        const char* new_name);
int lumen_engine_beatdata_duplicate_preset(LumenEngine* e,
                                           const char* id,
                                           const char* new_id);
int lumen_engine_beatdata_add_preset_from_grid(
    LumenEngine* e, const char* preset_id, const char* name,
    const char* profile_id, const char* grid_id);
int lumen_engine_beatdata_batch(LumenEngine* e, const char* op,
                                const char* ids_csv,
                                const char* value_text,
                                int value_int);
int lumen_engine_beatdata_report(LumenEngine* e, int format_idx);
int lumen_engine_beatdata_import_profile(LumenEngine* e,
                                         const char* encoded);
int lumen_engine_beatdata_import_data(LumenEngine* e,
                                      const char* encoded);
int lumen_engine_beatdata_import_policy(LumenEngine* e,
                                        const char* encoded,
                                        int policy_idx);
int lumen_engine_beatdata_export_data(LumenEngine* e, char* buf,
                                      int buf_len);
int lumen_engine_beatdata_set_profile_name(LumenEngine* e,
                                           const char* name);
int lumen_engine_beatdata_request_output(LumenEngine* e,
                                         int enabled);
int lumen_engine_beatdata_search(
    LumenEngine* e, const char* text, const char* tag,
    long long min_ms, long long max_ms, double min_bpm,
    double max_bpm, int sort_idx, int descending,
    const char* tags_any_csv, int favorites_only,
    int locked_only);
int lumen_engine_beatdata_save_search(LumenEngine* e,
                                      const char* name);
int lumen_engine_beatdata_apply_saved_search(LumenEngine* e,
                                             const char* name);
int lumen_engine_beatdata_delete_saved_search(LumenEngine* e,
                                              const char* name);
int lumen_engine_beatdata_propose(LumenEngine* e,
                                  const char* purpose,
                                  const char* tags_csv,
                                  int favorite);
int lumen_engine_beatdata_preview_proposal(LumenEngine* e,
                                           const char* profile_id);
int lumen_engine_beatdata_apply_proposal(LumenEngine* e,
                                         const char* profile_id);
int lumen_engine_beatdata_teach(LumenEngine* e, int mode);
int lumen_engine_beatdata_capture(LumenEngine* e);
int lumen_engine_beatdata_preview(LumenEngine* e);
int lumen_engine_beatdata_clear_preview(LumenEngine* e);
int lumen_engine_beatdata_apply(LumenEngine* e);
int lumen_engine_beatdata_discard(LumenEngine* e);
int lumen_engine_beatdata_session_undo(LumenEngine* e);
int lumen_engine_beatdata_session_redo(LumenEngine* e);
int lumen_engine_beatdata_undo(LumenEngine* e);
int lumen_engine_beatdata_redo(LumenEngine* e);
int lumen_engine_beatdata_captured(LumenEngine* e);
int lumen_engine_beatdata_count(LumenEngine* e);
int lumen_engine_beatdata_changed_count(LumenEngine* e);
int lumen_engine_beatdata_stale_count(LumenEngine* e);
int lumen_engine_beatdata_live_count(LumenEngine* e);
int lumen_engine_beatdata_state_json(LumenEngine* e, char* buf,
                                     int buf_len);
/* Cmddata profile + inert command-library layer (declared
 * layer, pri 40 / catalogOrder 40 ordering, never rendered;
 * TX OFF). Engine-owned profile: S10.91 text library
 * (commands/macros/presets/templates; locked/favorite/note/
 * tags/registry order), AI Teach feedback (counters +
 * rejected signatures) and saved searches, plus the applied
 * live library, persisted in the show file (SHOWEXEC marker
 * + hex full snapshot, cap 1 MiB decoded; old codec loads
 * the empty default). capture/preview/apply copies identity
 * rows (profile:default, command:name, macro:name,
 * preset:name, template:name) from profile to the declared
 * inert command-library layer, stale/locked-live guarded
 * atomically; programmer/cue/playback/output untouched, no
 * line is ever executed (expand/render are preview text
 * only), credential-like text is refused, AI proposal apply
 * is a validated profile-domain commit only and is never
 * applied to the live library automatically,
 * request_output(1) always refused. Import/export is the
 * core LUMEN-CMD-PROFILE/2 catalog codec (library only,
 * Teach/saved searches kept on import unless x-teach/
 * x-search snapshot records replace them atomically;
 * import_data replaces, policy 0 reject|1 skip|
 * 2 replace-unlocked|3 rename-incoming merges atomically).
 * Two undo domains cap 32: cmddata_undo/redo = profile
 * (Teach/saved searches included), session_undo/redo =
 * profile->live session (apply guarded, no-clobber).
 * Search/proposal/batch/import/report/expansion/render
 * results are transient. Refusals set last_error, state
 * unchanged. kind_idx: 0 command, 1 macro, 2 preset,
 * 3 template (search: -1 any). sort_idx: 0 name asc,
 * 1 name desc, 2 kind+name, 3 registry, 4 favorite.
 * lines_text: newline-separated script lines (preview
 * text). teach mode: 0 accepted, 1 rejected, 2 edited.
 * batch op: delete, add-tag, remove-tag, favorite, lock,
 * prefix-note, append-line. report format: 0 text, 1 csv,
 * 2 markdown. */
int lumen_engine_cmddata_set_command(
    LumenEngine* e, const char* name, const char* description);
int lumen_engine_cmddata_remove_command(LumenEngine* e,
                                        const char* name);
int lumen_engine_cmddata_set_macro(
    LumenEngine* e, const char* name, const char* description,
    const char* lines_text);
int lumen_engine_cmddata_remove_macro(LumenEngine* e,
                                      const char* name);
int lumen_engine_cmddata_set_preset(
    LumenEngine* e, const char* name, const char* description,
    const char* lines_text);
int lumen_engine_cmddata_remove_preset(LumenEngine* e,
                                       const char* name);
int lumen_engine_cmddata_expand_preset(LumenEngine* e,
                                       const char* name);
int lumen_engine_cmddata_set_template(
    LumenEngine* e, const char* name, const char* description,
    const char* body);
int lumen_engine_cmddata_remove_template(LumenEngine* e,
                                         const char* name);
int lumen_engine_cmddata_expand_script(LumenEngine* e,
                                       const char* script);
int lumen_engine_cmddata_render_template(
    LumenEngine* e, const char* name, const char* values_csv);
int lumen_engine_cmddata_set_locked(LumenEngine* e, int kind_idx,
                                    const char* name, int value);
int lumen_engine_cmddata_set_favorite(LumenEngine* e,
                                      int kind_idx,
                                      const char* name, int value);
int lumen_engine_cmddata_set_note(LumenEngine* e, int kind_idx,
                                  const char* name,
                                  const char* note);
int lumen_engine_cmddata_set_tags(LumenEngine* e, int kind_idx,
                                  const char* name,
                                  const char* tags_csv);
int lumen_engine_cmddata_move_entry(LumenEngine* e, int kind_idx,
                                    const char* name,
                                    int new_index);
int lumen_engine_cmddata_rename_entry(LumenEngine* e,
                                      int kind_idx,
                                      const char* name,
                                      const char* new_name);
int lumen_engine_cmddata_duplicate_entry(LumenEngine* e,
                                         int kind_idx,
                                         const char* name,
                                         const char* new_name);
int lumen_engine_cmddata_add_preset_from_macro(
    LumenEngine* e, const char* name, const char* macro_name);
int lumen_engine_cmddata_add_template_from_preset(
    LumenEngine* e, const char* name, const char* preset_name);
int lumen_engine_cmddata_batch(LumenEngine* e, const char* op,
                               const char* ids_csv,
                               const char* value_text,
                               int value_int);
int lumen_engine_cmddata_report(LumenEngine* e, int format_idx);
int lumen_engine_cmddata_import_profile(LumenEngine* e,
                                        const char* encoded);
int lumen_engine_cmddata_import_data(LumenEngine* e,
                                     const char* encoded);
int lumen_engine_cmddata_import_policy(LumenEngine* e,
                                       const char* encoded,
                                       int policy_idx);
int lumen_engine_cmddata_export_data(LumenEngine* e, char* buf,
                                     int buf_len);
int lumen_engine_cmddata_set_profile_name(LumenEngine* e,
                                          const char* name);
int lumen_engine_cmddata_request_output(LumenEngine* e,
                                        int enabled);
int lumen_engine_cmddata_search(
    LumenEngine* e, const char* text, int kind_idx,
    int sort_idx, const char* tags_any_csv, int favorites_only,
    int locked_only);
int lumen_engine_cmddata_save_search(LumenEngine* e,
                                     const char* name);
int lumen_engine_cmddata_apply_saved_search(LumenEngine* e,
                                            const char* name);
int lumen_engine_cmddata_delete_saved_search(LumenEngine* e,
                                             const char* name);
int lumen_engine_cmddata_propose(LumenEngine* e,
                                 const char* purpose,
                                 const char* tags_csv,
                                 int favorite);
int lumen_engine_cmddata_preview_proposal(LumenEngine* e,
                                          const char* name);
int lumen_engine_cmddata_apply_proposal(LumenEngine* e,
                                        const char* name);
int lumen_engine_cmddata_teach(LumenEngine* e, int mode);
int lumen_engine_cmddata_capture(LumenEngine* e);
int lumen_engine_cmddata_preview(LumenEngine* e);
int lumen_engine_cmddata_clear_preview(LumenEngine* e);
int lumen_engine_cmddata_apply(LumenEngine* e);
int lumen_engine_cmddata_discard(LumenEngine* e);
int lumen_engine_cmddata_session_undo(LumenEngine* e);
int lumen_engine_cmddata_session_redo(LumenEngine* e);
int lumen_engine_cmddata_undo(LumenEngine* e);
int lumen_engine_cmddata_redo(LumenEngine* e);
int lumen_engine_cmddata_captured(LumenEngine* e);
int lumen_engine_cmddata_count(LumenEngine* e);
int lumen_engine_cmddata_changed_count(LumenEngine* e);
int lumen_engine_cmddata_stale_count(LumenEngine* e);
int lumen_engine_cmddata_live_count(LumenEngine* e);
int lumen_engine_cmddata_state_json(LumenEngine* e, char* buf,
                                    int buf_len);
/* Executor / playback levels. */
int lumen_engine_set_cue_level(LumenEngine* engine, double value01);
double lumen_engine_cue_level(LumenEngine* engine);
double lumen_engine_grand_master(LumenEngine* engine);
int lumen_engine_blackout(LumenEngine* engine);
int lumen_engine_release_cues(LumenEngine* engine);
int lumen_engine_store_cue(LumenEngine* engine, int cue_number,
                           const char* name, double fade_in_seconds);
/* Patch through the bridge (demo/virtual only). 1 = ok, 0 = rejected
 * (reason in lumen_engine_last_error). */
int lumen_engine_patch_fixture(LumenEngine* engine, int fixture_id,
                               const char* name, const char* profile_id,
                               const char* mode_name, int universe, int address);
int lumen_engine_unpatch_fixture(LumenEngine* engine, int fixture_id);
int lumen_engine_move_fixture(LumenEngine* engine, int fixture_id,
                              int universe, int address);
/* DMX monitor. Either snapshot buffer may be NULL. Returns 512 or 0. */
int lumen_engine_universe_count(LumenEngine* engine);
int lumen_engine_universe_id_at(LumenEngine* engine, int index);
int lumen_engine_universe_snapshot2(LumenEngine* engine, int universe,
                                    uint8_t* requested512,
                                    uint8_t* effective512);
int lumen_engine_active_channels(LumenEngine* engine);
int lumen_engine_effect_count(LumenEngine* engine);
/* One-shot JSON of all bindable live values (see liveStateJson). */
int lumen_engine_live_state_json(LumenEngine* engine, char* buf, int buf_len);

/* Executor virtuale, priorità predefinita 15; TX fisico OFF.
 * Persistenza: export/import dello stato executor (pagine, fader, cue
 * corrente, group/grand master; blackout mai salvato/ripristinato) e
 * save/load dell'intero show .lumen con stato executor incluso.
 * Le azioni restituiscono 1 se accettate e 0 se rifiutate o se e è null.
 * I getter numerici restituiscono 0 se e è null. Le funzioni JSON restituiscono
 * la lunghezza richiesta in stile snprintf; restituiscono -1 se e è null.
 */
int lumen_engine_executor_import_project(LumenEngine* e);
int lumen_engine_executor_count(LumenEngine* e);
int lumen_engine_executor_active_count(LumenEngine* e);
int lumen_engine_executor_current_page(LumenEngine* e);
int lumen_engine_executor_list_json(LumenEngine* e, char* buf, int bufLen);

int lumen_engine_executor_go(LumenEngine* e, int page, int slot);
int lumen_engine_executor_go_back(LumenEngine* e, int page, int slot);
int lumen_engine_executor_goto_cue(LumenEngine* e, int page, int slot, double cue);
int lumen_engine_executor_assert(LumenEngine* e, int page, int slot);
int lumen_engine_executor_release(LumenEngine* e, int page, int slot);
int lumen_engine_executor_release_all(LumenEngine* e);
int lumen_engine_executor_pause(LumenEngine* e, int page, int slot, int paused);
int lumen_engine_executor_button(LumenEngine* e, int page, int slot, int pressed);
int lumen_engine_executor_set_flash(LumenEngine* e, int page, int slot, int enabled);
int lumen_engine_executor_set_swap(LumenEngine* e, int page, int slot, int enabled);
int lumen_engine_executor_set_temp(LumenEngine* e, int page, int slot, int enabled);
int lumen_engine_executor_set_fader(LumenEngine* e, int page, int slot, double value);
int lumen_engine_executor_set_fader_physical(LumenEngine* e, int page, int slot, double value);
int lumen_engine_executor_kill_others(LumenEngine* e, int page, int slot);
int lumen_engine_executor_set_chase_running(LumenEngine* e, int page, int slot, int running);
int lumen_engine_executor_chase_step(LumenEngine* e, int page, int slot);
int lumen_engine_executor_tap(LumenEngine* e, int page, int slot);
int lumen_engine_executor_set_chase_bpm(LumenEngine* e, int page, int slot, double bpm);

int lumen_engine_executor_set_page(LumenEngine* e, int page, int mode);
int lumen_engine_executor_next_page(LumenEngine* e, int mode);
int lumen_engine_executor_prev_page(LumenEngine* e, int mode);
int lumen_engine_executor_add_page(LumenEngine* e, int page, const char* name);
int lumen_engine_executor_remove_page(LumenEngine* e, int page);
int lumen_engine_executor_copy_page(LumenEngine* e, int from, int to, int overwrite);

int lumen_engine_executor_assign(LumenEngine* e, int page, int slot, int seq_id,
                                 const char* name, int priority);
int lumen_engine_executor_unassign(LumenEngine* e, int page, int slot);
int lumen_engine_executor_move(LumenEngine* e, int from_page, int from_slot,
                               int to_page, int to_slot, int overwrite);
int lumen_engine_executor_swap(LumenEngine* e, int a_page, int a_slot,
                               int b_page, int b_slot);
int lumen_engine_executor_import_sequence(LumenEngine* e, int seq_id, int page,
                                          int slot, int priority);
int lumen_engine_executor_remove_sequence(LumenEngine* e, int seq_id);
int lumen_engine_executor_remove_cue(LumenEngine* e, int seq_id, double cue);
int lumen_engine_executor_store_cue(LumenEngine* e, int seq_id, double cue,
                                    const char* name, double fade_in,
                                    const char* values_csv);

int lumen_engine_executor_set_group_master(LumenEngine* e, int group_id, double value);
int lumen_engine_executor_set_group_position_master(LumenEngine* e, int group_id,
                                                     double value);
double lumen_engine_executor_group_master(LumenEngine* e, int group_id);
double lumen_engine_executor_group_position_master(LumenEngine* e, int group_id);
int lumen_engine_group_masters_json(LumenEngine* e, char* buf, int bufLen);
int lumen_engine_executor_explain(LumenEngine* e, int fixture_id,
                                  const char* attribute, char* buf, int bufLen);

/* Stato executor: export snprintf-style (lunghezza richiesta, -1 se e
 * null); import atomico (0 = rifiutato, stato invariato); dropped =
 * valori scartati all'ultimo import per fixture/attributo assenti. */
int lumen_engine_executor_state_export(LumenEngine* e, char* buf, int bufLen);
int lumen_engine_executor_state_import(LumenEngine* e, const char* text);
int lumen_engine_executor_state_last_dropped(LumenEngine* e);
/* Show .lumen completo (patch/cue/preset + stato executor), save
 * atomico; load ripristina anche executor/pagine/group master. */
int lumen_engine_show_save(LumenEngine* e, const char* path);
int lumen_engine_show_load(LumenEngine* e, const char* path);

int lumen_engine_executor_tap_global(LumenEngine* e);
double lumen_engine_executor_global_bpm(LumenEngine* e);
int lumen_engine_executor_sync_beat(LumenEngine* e, double beat);
int lumen_engine_executor_set_global_rate(LumenEngine* e, double rate);
double lumen_engine_executor_global_rate(LumenEngine* e);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* LUMEN_ENGINE_C_API_H */

/* LUMEN fx2 effect-editor C ABI (S14.01 + M6.08).
 * Stable boundary the PySide app (src/app/fx_editor_bridge.py) binds to via
 * ctypes, mirroring include/lumen/engine/c_api.h. Wraps the real C++
 * lumen::fx2::editor::EffectEditor over the fx2 phaser engine: draft /
 * applied / undo / gesture-coalesced edits, DMX snapshot rendering and
 * audio-reactive modulation from a caller-fed or simulated feature stream.
 * DEMO ONLY: snapshots are in-memory bytes, nothing transmits.
 *
 * Build the shared library the app loads (build/liblumen_fx2.so):
 *   g++ -std=c++20 -O2 -fPIC -shared -Iinclude src/fx2/phaser.cpp \
 *       src/fx2/editor.cpp src/fx2/editor_c_api.cpp -o build/liblumen_fx2.so
 */
#ifndef LUMEN_FX2_EDITOR_C_API_H
#define LUMEN_FX2_EDITOR_C_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct LumenFxEditor LumenFxEditor;

/* Demo session: `fixtures` fixtures (clamped 1..64) patched on universe 0,
 * fixture i at channel 1+i*8 (Dimmer +0, Pan +1/+2 16-bit, Tilt +3/+4),
 * with a waveform dimmer draft ready to edit. NULL on failure. */
LumenFxEditor* lumen_fx_editor_create_demo(int fixtures);
void lumen_fx_editor_destroy(LumenFxEditor* e);

/* (Re)create the draft effect: one waveform track on Dimmer 0..1.
 * wave: 0 sine 1 triangle 2 saw-up 3 saw-down 4 square 5 pulse 6 noise. */
int lumen_fx_editor_create_effect(LumenFxEditor* e, const char* name, int wave,
                                  double speed_hz, double size, double spread);

/* Validated atomic edit; 1 ok, 0 rejected (draft untouched, see last_error).
 * kind: 0 size(a) 1 speedHz(a) 2 spread(a, distribution=selection)
 *       3 phaseOffset(a) 4 trackBounds(index, a=low, b=high)
 *       5 waveKind(index=track, a=wave) 6 addTrack(a=low,b=high,index=attrId)
 *       7 removeTrack(index) 8 rename via create_effect only
 *       9 addModRoute(index=source, a=depth, b=target)
 *      10 removeModRoute(index) 11 setModDepth(index, a=depth)
 * ModSource: 0 rms 1 peak 2 bass 3 mid 4 high 5 centroid 6 onset 7 beat
 * ModTarget: 0 size 1 speed 2 phase 3 spread 4 track-high 5 track-low
 *            (track targets bind track 0 through this ABI) */
int lumen_fx_editor_edit(LumenFxEditor* e, int kind, double a, double b, int index);
/* Real patch / Programmer selection binding (CP384): stage the rig
 * patch (fixture id, 0-based universe, start channel 1..512, attribute
 * channel offsets; attribute ids per lumen/fx2/phaser.hpp attr::) plus
 * the ordered Programmer selection (id + order coords x/y), then commit
 * atomically. commit_patch_bind also adopts the selection (every
 * selected fixture must be patched); commit_patch_only replaces just
 * the mapping (selection kept, e.g. before a grid-phase send). This
 * replaces the sequential demo patch; undo restores the previous
 * selection/patch. begin/add return 1 ok; commit 1 ok, 0 refused
 * (see last_error, editor untouched). TX OFF: snapshot data only. */
int lumen_fx_editor_begin_patch_bind(LumenFxEditor* e);
int lumen_fx_editor_add_patch_entry(LumenFxEditor* e, int fixture_id,
                                    int universe0, int start_channel);
int lumen_fx_editor_add_patch_channel(LumenFxEditor* e, int fixture_id,
                                      int attribute_id, int offset,
                                      int bits16);
int lumen_fx_editor_add_selection_fixture(LumenFxEditor* e, int fixture_id,
                                          double x, double y);
int lumen_fx_editor_commit_patch_bind(LumenFxEditor* e);
int lumen_fx_editor_commit_patch_only(LumenFxEditor* e);

/* Grid phase consumption (CP379+CP384): stage the progtools phase-x/
 * phase-y rows (fixture id, phase degrees, selgrid x/y 0..1), then
 * commit atomically -- the editor adopts that ordered selection and
 * switches the draft to Explicit distribution, rendering through the
 * BOUND real patch (no sequential demo addresses are invented: with
 * no patch bound, or a grid fixture missing from it, the commit is
 * refused and the editor is untouched). Undo restores
 * selection/patch/draft. begin/add return 1 ok; commit/clear 1 ok,
 * 0 refused (see last_error). Max 64 fixtures. TX OFF. */
int lumen_fx_editor_begin_grid_phases(LumenFxEditor* e);
int lumen_fx_editor_add_grid_phase(LumenFxEditor* e, int fixture_id,
                                   double phase_deg, double grid_x,
                                   double grid_y);
int lumen_fx_editor_commit_grid_phases(LumenFxEditor* e);
int lumen_fx_editor_clear_grid_phases(LumenFxEditor* e);

void lumen_fx_editor_begin_gesture(LumenFxEditor* e);
void lumen_fx_editor_end_gesture(LumenFxEditor* e);
int lumen_fx_editor_apply(LumenFxEditor* e);   /* draft -> applied, undoable */
int lumen_fx_editor_discard(LumenFxEditor* e); /* draft := applied */
int lumen_fx_editor_undo(LumenFxEditor* e);
int lumen_fx_editor_redo(LumenFxEditor* e);

void lumen_fx_editor_advance(LumenFxEditor* e, double dt_sec);
/* Feed one audio feature frame (levels 0..1); updates modulation state. */
void lumen_fx_editor_process_audio(LumenFxEditor* e, double rms, double bass,
                                   double mid, double high, double onset,
                                   double dt_sec);
/* Feed the deterministic simulated stream at absolute time t (demo input,
 * labelled as such in the UI; live capture is a separate slice). */
void lumen_fx_editor_process_audio_sim(LumenFxEditor* e, double time_sec,
                                       double dt_sec);

/* Render universe-0 snapshot (512 bytes) + optional per-fixture Dimmer
 * values (0..1, up to max_values). which: 0 draft 1 applied 2 modulated.
 * Returns active (non-zero) channel count across ALL snapshot
 * universes, or -1 on bad args. render_universe copies universe0's
 * 512 bytes instead (zero-filled past the snapshot universes); the
 * bound real patch may span several universes (state "universes"). */
int lumen_fx_editor_render(LumenFxEditor* e, int which, uint8_t* out512,
                           double* dimmer_values, int max_values);
int lumen_fx_editor_render_universe(LumenFxEditor* e, int which,
                                    int universe0, uint8_t* out512);

/* JSON state for the UI: name/dirty/applied/canUndo/canRedo/size/speedHz/
 * spread/phase/wave/tracks/routes/modSize/routeValues/selection, plus
 * CP384 patch binding: patchBound/selectionIds/selectionPatched/
 * universes/patch[{fixture,universe(1-based),address,channels}].
 * Returns bytes written (excluding NUL) or -1. */
int lumen_fx_editor_state_json(LumenFxEditor* e, char* buf, int buf_len);
int lumen_fx_editor_last_error(LumenFxEditor* e, char* buf, int buf_len);

#ifdef __cplusplus
}
#endif
#endif

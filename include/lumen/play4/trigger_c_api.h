/* LUMEN play4 trigger engine C ABI (S12.02/S26.02) for the PySide6 app.
 * Demo only: simulated MTC/LTC + audio feeds, virtual clock supplied by the
 * caller; firing returns the cue number and the app performs the real
 * GO/goto on the ShowEngine (virtual DMX readback). Nothing transmits. */
#ifndef LUMEN_PLAY4_TRIGGER_C_API_H
#define LUMEN_PLAY4_TRIGGER_C_API_H
#ifdef __cplusplus
extern "C" {
#endif
typedef struct LumenTriggers LumenTriggers;
/* Demo sequence mirroring ShowEngine demo cues (1 House, 2 Opening,
 * 3 Finale) with triggers: 1 manual, 2 follow +2s, 3 timecode MTC 10s. */
LumenTriggers* lumen_triggers_create_demo(void);
void lumen_triggers_destroy(LumenTriggers* t);
/* Replace cue list: csv "number:fadeIn,..." e.g. "1:3,2:2,3:1". */
int lumen_triggers_set_cues_csv(LumenTriggers* t, const char* csv);
/* Editor CRUD (undoable). kind: 0 manual 1 follow 2 timecode 3 audio. */
int lumen_triggers_add(LumenTriggers* t, double cue, int kind);
int lumen_triggers_remove(LumenTriggers* t, int id);
int lumen_triggers_cycle_kind(LumenTriggers* t, int id);
int lumen_triggers_adjust(LumenTriggers* t, int id, double delta);
int lumen_triggers_set_enabled(LumenTriggers* t, int id, int on);
int lumen_triggers_set_tc_source(LumenTriggers* t, int id, int source); /*0 mtc 1 ltc 2 internal*/
int lumen_triggers_set_audio_band(LumenTriggers* t, int id, int band);
int lumen_triggers_undo(LumenTriggers* t);
int lumen_triggers_redo(LumenTriggers* t);
/* Runtime on the caller's virtual clock (seconds). Feed/tick/manual calls
 * return the fired cue number, or -1 when nothing fired. */
void lumen_triggers_arm(LumenTriggers* t, double now);
void lumen_triggers_disarm(LumenTriggers* t);
void lumen_triggers_reset(LumenTriggers* t, double now, double current_cue);
void lumen_triggers_notify_fired(LumenTriggers* t, double cue, double now);
double lumen_triggers_tick(LumenTriggers* t, double now);
double lumen_triggers_manual_go(LumenTriggers* t, double now);
double lumen_triggers_manual_override(LumenTriggers* t, double now);
double lumen_triggers_feed_tc(LumenTriggers* t, int source, double tc_sec, double now);
double lumen_triggers_feed_audio(LumenTriggers* t, double b0, double b1,
                                 double b2, double b3, double now);
/* JSON state (triggers, runtime, history tail) into buf; returns length. */
int lumen_triggers_state_json(LumenTriggers* t, double now, char* buf, int cap);
int lumen_triggers_last_error(LumenTriggers* t, char* buf, int cap);
#ifdef __cplusplus
}
#endif
#endif

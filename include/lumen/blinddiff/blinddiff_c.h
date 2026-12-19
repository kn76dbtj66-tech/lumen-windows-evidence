#pragma once
/* C API over lumen::blinddiff for the Python/QML bridge
   (BlinddiffPanel in PageProgrammer). Stateful blind-programmer
   session: capture the live programmer snapshot, edit the blind
   buffer without touching live output, diff in core, resolve
   keep-live / keep-blind / per-attribute, and read back the merged
   programmer state the UI may apply through the existing engine
   programmer API. Pure model: nothing is transmitted. TX OFF. */
#ifdef __cplusplus
extern "C" {
#endif

typedef struct LumenBlinddiff LumenBlinddiff;

/* Legacy demo probe (7 doubles), kept for existing bridges/tests. */
int lumen_blinddiff_demo(double* out, int cap);
LumenBlinddiff* lumen_blinddiff_create(void);
void lumen_blinddiff_destroy(LumenBlinddiff* s);

/* Capture: begin clears live/blind/resolutions (undoable), add_live
   validates fixture/attribute (1..64 chars [A-Za-z0-9_-]) and value
   0..1 and refuses duplicates, finish copies live into blind so the
   operator edits from the captured state. 1 ok, 0 refused (err set). */
int lumen_blinddiff_begin_capture(LumenBlinddiff* s);
int lumen_blinddiff_add_live(LumenBlinddiff* s, const char* fixture,
                             const char* attribute, double value,
                             char* err, int err_cap);
int lumen_blinddiff_finish_capture(LumenBlinddiff* s);

/* Blind-buffer edits (undoable); live state is never touched here. */
int lumen_blinddiff_set_blind(LumenBlinddiff* s, const char* fixture,
                              const char* attribute, double value,
                              char* err, int err_cap);
int lumen_blinddiff_remove_blind(LumenBlinddiff* s, const char* fixture,
                                 const char* attribute,
                                 char* err, int err_cap);
int lumen_blinddiff_reset_blind(LumenBlinddiff* s); /* blind := live */

/* Merge policy: strategy 0=keep-live 1=keep-blind 2=per-attribute;
   resolve side 0=live 1=blind (per-attribute only, key must differ). */
int lumen_blinddiff_set_strategy(LumenBlinddiff* s, int strategy,
                                 char* err, int err_cap);
int lumen_blinddiff_resolve(LumenBlinddiff* s, const char* fixture,
                            const char* attribute, int side,
                            char* err, int err_cap);
int lumen_blinddiff_resolve_all(LumenBlinddiff* s, int side);

int lumen_blinddiff_undo(LumenBlinddiff* s);
int lumen_blinddiff_redo(LumenBlinddiff* s);
int lumen_blinddiff_can_undo(LumenBlinddiff* s);
int lumen_blinddiff_can_redo(LumenBlinddiff* s);

/* State JSON: {captured, strategy, liveCount, blindCount, diffCount,
   conflicts, canApply, canUndo, canRedo, diff:[{fixture,attribute,
   kind,live,blind,resolution,conflict}], merged:[{fixture,attribute,
   value}]}. merged is the core apply_to_virtual result; canApply is
   0 while per-attribute conflicts are unresolved. Bytes written
   excl. NUL, or -needed when cap is too small. */
int lumen_blinddiff_state_json(LumenBlinddiff* s, char* buf, int cap);
/* Human report + canonical LBD1 diff codec text. Same sizing rule. */
int lumen_blinddiff_report(LumenBlinddiff* s, char* buf, int cap);
int lumen_blinddiff_summary(LumenBlinddiff* s, char* buf, int cap);

#ifdef __cplusplus
}
#endif

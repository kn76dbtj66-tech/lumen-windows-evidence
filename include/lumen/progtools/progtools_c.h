#pragma once
/* C API over lumen::progtools for the Python/QML bridge
   (ProgtoolsPanel in PageProgrammer). Stateful align/fan session:
   capture the ordered selection + current programmer values for one
   attribute, preview a distribution computed in core, read back the
   rows the UI may apply through engine setProgrammer. Nothing is
   transmitted. TX OFF. */
#ifdef __cplusplus
extern "C" {
#endif

typedef struct LumenProgtools LumenProgtools;

LumenProgtools* lumen_progtools_create(void);
void lumen_progtools_destroy(LumenProgtools* s);

/* Capture (undoable). add: has_current 0/1, current 0..1 when set. */
int lumen_progtools_begin_capture(LumenProgtools* s, const char* attribute,
                                  char* err, int err_cap);
int lumen_progtools_add_fixture(LumenProgtools* s, const char* fixture,
                                int has_current, double current,
                                char* err, int err_cap);
/* Grid variant: selgrid x/y, each 0..1, stored per fixture. */
int lumen_progtools_add_fixture_grid(LumenProgtools* s,
                                     const char* fixture,
                                     int has_current, double current,
                                     double grid_x, double grid_y,
                                     char* err, int err_cap);
int lumen_progtools_finish_capture(LumenProgtools* s, char* err, int err_cap);

/* Preview op by name: align-first align-last align-mean align-min
   align-max fan gradient mirror invert shuffle step fan-x fan-y
   phase-x phase-y.
   fan/fan-x/fan-y: a=center 0..1 b=spread 0..2 (fan-x/y over the
   captured selgrid coordinate, refused without x/y on every row);
   gradient: a=from b=to (0..1); step: a=delta -1..1; shuffle: seed;
   phase-x/phase-y: a=offset cycles 0..1 b=spread cycles -4..4,
   wrapped 0..<360 preview/report only, never an attribute. Undoable. */
int lumen_progtools_apply_op(LumenProgtools* s, const char* op, double a,
                             double b, unsigned int seed, char* err,
                             int err_cap);
int lumen_progtools_clear_preview(LumenProgtools* s, char* err, int err_cap);
int lumen_progtools_undo(LumenProgtools* s);
int lumen_progtools_redo(LumenProgtools* s);
int lumen_progtools_can_undo(LumenProgtools* s);
int lumen_progtools_can_redo(LumenProgtools* s);

/* State JSON: {captured, attribute, count, missing, gridCount,
   hasPreview, hasPhase, op, changed, clamped, canUndo, canRedo,
   rows:[{fixture,current,preview,changed,clamped,x,y,phase}]};
   current/preview/x/y/phase null when absent.
   Bytes written excl. NUL, or -needed when cap is too small. */
int lumen_progtools_state_json(LumenProgtools* s, char* buf, int cap);
int lumen_progtools_report(LumenProgtools* s, char* buf, int cap);
int lumen_progtools_summary(LumenProgtools* s, char* buf, int cap);

#ifdef __cplusplus
}
#endif

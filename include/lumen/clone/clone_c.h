#pragma once
/* C API over lumen::clone for the Python/QML bridge (ClonePanel in
   PageProgrammer). Clone preview computed in core from a captured
   live snapshot; panel applies changed rows via the existing engine
   setProgrammer. Nothing is transmitted. TX OFF. */
#ifdef __cplusplus
extern "C" {
#endif

typedef struct LumenClone LumenClone;

LumenClone* lumen_clone_create(void);
void lumen_clone_destroy(LumenClone* s);

int lumen_clone_set_source(LumenClone* s, const char* fixture,
                           char* err, int err_cap);
/* fixtures_csv: comma-separated ids, order = preview order. */
int lumen_clone_set_targets(LumenClone* s, const char* fixtures_csv,
                            char* err, int err_cap);
/* scope: all|dimmer|position|color|beam ; mode: copy|mirror */
int lumen_clone_set_scope(LumenClone* s, const char* scope,
                          char* err, int err_cap);
int lumen_clone_set_mode(LumenClone* s, const char* mode,
                         char* err, int err_cap);

int lumen_clone_begin_live(LumenClone* s, char* err, int err_cap);
int lumen_clone_add_live(LumenClone* s, const char* fixture,
                         const char* attribute, double value,
                         char* err, int err_cap);
int lumen_clone_finish_live(LumenClone* s, char* err, int err_cap);

int lumen_clone_import(LumenClone* s, const char* text,
                       char* err, int err_cap);
int lumen_clone_undo(LumenClone* s);
int lumen_clone_redo(LumenClone* s);
int lumen_clone_can_undo(LumenClone* s);
int lumen_clone_can_redo(LumenClone* s);

/* State JSON: {source, targets:[..], scope, mode, hasLive, live,
   changed, already, missing, noSource, self, canUndo, canRedo,
   rows:[{fixture,attribute,live,source,cloned,changed,role}]};
   live/source/cloned null when absent. Bytes excl. NUL, or
   -needed when cap small. */
int lumen_clone_state_json(LumenClone* s, char* buf, int cap);
int lumen_clone_report(LumenClone* s, char* buf, int cap);
int lumen_clone_summary(LumenClone* s, char* buf, int cap);

#ifdef __cplusplus
}
#endif

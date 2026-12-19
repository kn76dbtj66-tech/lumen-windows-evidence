#pragma once
/* C API over lumen::home for the Python/QML bridge (HomePanel in
   PageProgrammer). Home/default preview computed in core from a
   captured live snapshot; panel applies changed rows via the
   existing engine setProgrammer. Nothing is transmitted. TX OFF. */
#ifdef __cplusplus
extern "C" {
#endif

typedef struct LumenHome LumenHome;

LumenHome* lumen_home_create(void);
void lumen_home_destroy(LumenHome* s);

/* fixtures_csv: comma-separated ids, order = preview order. */
int lumen_home_set_selection(LumenHome* s, const char* fixtures_csv,
                             char* err, int err_cap);
/* scope: all|dimmer|position|color|beam */
int lumen_home_set_scope(LumenHome* s, const char* scope,
                         char* err, int err_cap);
int lumen_home_set_home(LumenHome* s, const char* attribute, double value,
                        char* err, int err_cap);
int lumen_home_remove_home(LumenHome* s, const char* attribute,
                           char* err, int err_cap);
int lumen_home_reset_homes(LumenHome* s, char* err, int err_cap);

int lumen_home_begin_live(LumenHome* s, char* err, int err_cap);
int lumen_home_add_live(LumenHome* s, const char* fixture,
                        const char* attribute, double value,
                        char* err, int err_cap);
int lumen_home_finish_live(LumenHome* s, char* err, int err_cap);

int lumen_home_import(LumenHome* s, const char* text,
                      char* err, int err_cap);
int lumen_home_undo(LumenHome* s);
int lumen_home_redo(LumenHome* s);
int lumen_home_can_undo(LumenHome* s);
int lumen_home_can_redo(LumenHome* s);

/* State JSON: {scope, selection:[..], homes:{ATTR:0..1}, hasLive,
   live, changed, already, missing, noHome, canUndo, canRedo,
   rows:[{fixture,attribute,live,home,changed,role}]}; live/home
   null when absent. Bytes excl. NUL, or -needed when cap small. */
int lumen_home_state_json(LumenHome* s, char* buf, int cap);
int lumen_home_report(LumenHome* s, char* buf, int cap);
int lumen_home_summary(LumenHome* s, char* buf, int cap);

#ifdef __cplusplus
}
#endif

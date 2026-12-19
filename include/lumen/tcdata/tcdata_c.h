#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo: cues, enabled, fps num, fps den, drop frame, encoded bytes, codec ok. */
int lumen_tcdata_demo(double* out, int capacity);

/* Stable C ABI over lumen::tcdata for the QML/Python Tcdata
   bridge (S23.91 UI-core). Stateful handle: the working
   CueRegistry (encode profile + timecode cues) stays in the
   core; every mutation is validated by the core (profile fps
   1..100, drop-frame only at 30000/1001 or 60000/1001,
   timecode fields in profile range incl. dropped frame
   numbers, non-empty id/label/tags, unique cue ids on
   template apply) and failed edits leave the previous state
   untouched (set_profile revalidates every cue against the
   candidate profile before swapping). Cue timecodes are
   parsed/encoded by the core (HH:MM:SS:FF, HH:MM:SS;FF for
   drop-frame). Search (text/enabled/range/tags-any/sort) is
   the core CueRegistry::query. Import/export and the
   undo/redo snapshot are the core LUMEN-TCDATA/2 codec
   (v1 decodes; safety row noDevice/txOff required in v2)
   (import_text is atomic in the core).
   Model only: cues are registry data, no timecode source is
   read, no cue is fired, nothing leaves the machine, TX OFF.
   enabled_idx: -1 any, 0 disabled, 1 enabled.
   from_text/through_text: "" = unbounded.
   sort_idx: 0 id, 1 label, 2 timecode.
   tags_csv: comma-separated.
   All int functions return 1 on success, 0 on failure (see
   lumen_tcdata_last_error). */
typedef struct lumen_tcdata lumen_tcdata;

lumen_tcdata* lumen_tcdata_create(void);
void lumen_tcdata_destroy(lumen_tcdata* handle);

int lumen_tcdata_set_profile_preset(lumen_tcdata* handle, const char* name);
int lumen_tcdata_set_profile(lumen_tcdata* handle, int fps_num, int fps_den,
                             int drop_frame);
int lumen_tcdata_set_cue(lumen_tcdata* handle, const char* id,
                         const char* label, const char* timecode_text,
                         int enabled, const char* tags_csv);
int lumen_tcdata_remove_cue(lumen_tcdata* handle, const char* id);
int lumen_tcdata_apply_template(lumen_tcdata* handle,
                                const char* template_name, const char* id);
int lumen_tcdata_import_text(lumen_tcdata* handle, const char* encoded);
int lumen_tcdata_search(lumen_tcdata* handle, const char* text,
                        int enabled_idx, const char* from_text,
                        const char* through_text, const char* tags_csv,
                        int sort_idx, int descending);
int lumen_tcdata_state_json(const lumen_tcdata* handle, char* out, int cap);
int lumen_tcdata_encode(const lumen_tcdata* handle, char* out, int cap);
int lumen_tcdata_decode(lumen_tcdata* handle, const char* data);
const char* lumen_tcdata_last_error(const lumen_tcdata* handle);

/* Depth (S23.91): locked/favorite/note/tags, registry move,
   rename/duplicate, user templates, counted batch, report,
   import merge policies, saved searches, AI cue hooks
   (propose/preview/apply validated undoable/teach/explain).
   request_output(1) is always refused by the interlock (no
   device is read, no cue is fired, TX OFF); 0 succeeds.
   sort_idx depth: 3 registry, 4 favorite.
   import policy: 0 reject, 1 skip, 2 replace-unlocked,
   3 rename-incoming. report format: 0 text, 1 csv, 2 md.
   teach mode: 0 accept, 1 reject, 2 edit. */
int lumen_tcdata_request_output(lumen_tcdata* handle, int enabled);
int lumen_tcdata_set_locked(lumen_tcdata* handle, const char* id, int value);
int lumen_tcdata_set_favorite(lumen_tcdata* handle, const char* id, int value);
int lumen_tcdata_set_note(lumen_tcdata* handle, const char* id, const char* note);
int lumen_tcdata_set_tags(lumen_tcdata* handle, const char* id, const char* tags_csv);
int lumen_tcdata_move_cue(lumen_tcdata* handle, const char* id, int new_index);
int lumen_tcdata_rename_cue(lumen_tcdata* handle, const char* id, const char* new_id);
int lumen_tcdata_duplicate_cue(lumen_tcdata* handle, const char* id, const char* new_id);
int lumen_tcdata_set_template(lumen_tcdata* handle, const char* id,
                              const char* name, const char* label,
                              const char* timecode_text, int enabled,
                              const char* tags_csv);
int lumen_tcdata_remove_template(lumen_tcdata* handle, const char* id);
int lumen_tcdata_rename_template(lumen_tcdata* handle, const char* id,
                                 const char* new_name);
int lumen_tcdata_add_template_from_cue(lumen_tcdata* handle,
                                       const char* template_id,
                                       const char* name, const char* cue_id);
int lumen_tcdata_batch(lumen_tcdata* handle, const char* op,
                       const char* ids_csv, const char* value_text,
                       int value_int);
int lumen_tcdata_report(lumen_tcdata* handle, int format);
int lumen_tcdata_import_policy(lumen_tcdata* handle, const char* data,
                               int policy);
int lumen_tcdata_search_filters(lumen_tcdata* handle, const char* text,
                                int enabled_idx, const char* from_text,
                                const char* through_text,
                                const char* tags_csv, int sort_idx,
                                int descending, int favorites_only,
                                int locked_only);
int lumen_tcdata_save_search(lumen_tcdata* handle, const char* name);
int lumen_tcdata_apply_saved_search(lumen_tcdata* handle, const char* name);
int lumen_tcdata_delete_saved_search(lumen_tcdata* handle, const char* name);
int lumen_tcdata_propose(lumen_tcdata* handle, const char* purpose,
                         const char* tags_csv, int favorite);
int lumen_tcdata_preview_proposal(lumen_tcdata* handle, const char* cue_id);
int lumen_tcdata_apply_proposal(lumen_tcdata* handle, const char* cue_id);
int lumen_tcdata_teach(lumen_tcdata* handle, int mode);
int lumen_tcdata_export_data(const lumen_tcdata* handle, char* out, int cap);
#ifdef __cplusplus
}
#endif

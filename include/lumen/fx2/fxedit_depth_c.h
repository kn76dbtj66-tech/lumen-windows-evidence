#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Stable C ABI over lumen::fx2::fxedit (S14.01 depth, CP410) for
   the QML/Python Fxedit bridge. Stateful handle: preset/template
   library for the fx2 effect editor; every mutation is core-
   validated (slug id, wave 0..7, speed 0.01..10 Hz, size 0..2,
   spread -2..2, low<=high in 0..1, unique tags). Locked presets
   refuse edit/remove/move/rename/note/favorite/batch/import-
   replace/apply-template (explicit unlock reaches them).
   Loading a preset into the editor draft is a separate explicit
   bridge intent; AI apply inserts a validated preset only.
   Physical output blocked, TX OFF.
   tags: "tag1,tag2". sort_idx: 0 id, 1 name, 2 speed,
   3 registry, 4 favorite, 5 wave. import policy: 0 reject,
   1 skip, 2 replace-unlocked, 3 rename-incoming.
   All int functions return 1 on success, 0 on failure
   (see lumen_fxedit_last_error). */
typedef struct lumen_fxedit lumen_fxedit;
lumen_fxedit* lumen_fxedit_create(void);
void lumen_fxedit_destroy(lumen_fxedit* handle);
int lumen_fxedit_set_preset(lumen_fxedit* handle, const char* id,
                            const char* name, int wave, double speed_hz,
                            double size, double spread, double low,
                            double high, const char* tags);
int lumen_fxedit_remove_preset(lumen_fxedit* handle, const char* id);
int lumen_fxedit_set_template(lumen_fxedit* handle, const char* id,
                              const char* name, int wave, double speed_hz,
                              double size, double spread, double low,
                              double high, const char* tags);
int lumen_fxedit_remove_template(lumen_fxedit* handle, const char* id);
int lumen_fxedit_apply_template(lumen_fxedit* handle, const char* preset_id,
                                const char* template_id);
int lumen_fxedit_preview_preset_codec(lumen_fxedit* handle, const char* preset_id);
int lumen_fxedit_import_data(lumen_fxedit* handle, const char* encoded);
int lumen_fxedit_search(lumen_fxedit* handle, const char* text, int wave,
                        const char* tag, int sort_idx, int descending);
int lumen_fxedit_state_json(const lumen_fxedit* handle, char* out, int cap);
int lumen_fxedit_encode(const lumen_fxedit* handle, char* out, int cap);
int lumen_fxedit_decode(lumen_fxedit* handle, const char* data);
const char* lumen_fxedit_last_error(const lumen_fxedit* handle);
int lumen_fxedit_set_locked(lumen_fxedit* handle, const char* id, int value);
int lumen_fxedit_set_favorite(lumen_fxedit* handle, const char* id, int value);
int lumen_fxedit_set_note(lumen_fxedit* handle, const char* id, const char* note);
int lumen_fxedit_move_preset(lumen_fxedit* handle, const char* id, int new_index);
int lumen_fxedit_rename_preset(lumen_fxedit* handle, const char* id, const char* new_id);
int lumen_fxedit_duplicate_preset(lumen_fxedit* handle, const char* id, const char* new_id);
int lumen_fxedit_batch(lumen_fxedit* handle, const char* op, const char* ids,
                       const char* value_text, int value_int);
int lumen_fxedit_report(lumen_fxedit* handle, int format_idx);
int lumen_fxedit_import_policy(lumen_fxedit* handle, const char* encoded, int policy_idx);
int lumen_fxedit_search_filters(lumen_fxedit* handle, const char* text, int wave,
                                const char* tag, int sort_idx, int descending,
                                int favorites_only, int locked_only);
int lumen_fxedit_add_template_from_preset(lumen_fxedit* handle,
                                          const char* template_id,
                                          const char* name,
                                          const char* preset_id);
int lumen_fxedit_rename_template(lumen_fxedit* handle, const char* template_id,
                                 const char* new_name);
int lumen_fxedit_instantiate_template(lumen_fxedit* handle,
                                      const char* template_id,
                                      const char* preset_id,
                                      const char* name);
int lumen_fxedit_save_search(lumen_fxedit* handle, const char* name);
int lumen_fxedit_apply_saved_search(lumen_fxedit* handle, const char* name);
int lumen_fxedit_delete_saved_search(lumen_fxedit* handle, const char* name);
int lumen_fxedit_propose(lumen_fxedit* handle, const char* purpose,
                         const char* tags, int favorite, int energy);
int lumen_fxedit_preview_proposal(lumen_fxedit* handle, const char* preset_id);
int lumen_fxedit_apply_proposal(lumen_fxedit* handle, const char* preset_id);
int lumen_fxedit_teach(lumen_fxedit* handle, int mode);
int lumen_fxedit_export_data(const lumen_fxedit* handle, char* out, int cap);
#ifdef __cplusplus
}
#endif

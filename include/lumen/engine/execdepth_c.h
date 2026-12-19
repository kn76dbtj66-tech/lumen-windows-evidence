#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Stable C ABI over lumen::engine::execdepth (S13.01 depth, CP411)
   for the QML/Python Execdepth bridge. Stateful handle: executor
   assignment & page-bank registry separate from ShowEngine/
   ExecutorOutput (never touches live engine, never starts
   playback); every mutation core-validated (slug id, page/slot
   1..64, sequence 0..9999, priority -100..100, fader 0..7,
   button 0..9, exclusive 0..64, unique tags). Locked entries
   refuse edit/remove/move/rename/note/favorite/batch/import-
   replace/apply-template (explicit unlock reaches them).
   flags: bit0 fixed, bit1 kill_protect. AI apply inserts a
   validated assignment only; live-engine apply/output are
   separate explicit intents, output blocked, TX OFF.
   tags: "tag1,tag2". sort_idx: 0 id, 1 name, 2 page/slot,
   3 registry, 4 favorite, 5 priority. import policy: 0 reject,
   1 skip, 2 replace-unlocked, 3 rename-incoming.
   All int functions return 1 on success, 0 on failure
   (see lumen_execdepth_last_error). */
typedef struct lumen_execdepth lumen_execdepth;
lumen_execdepth* lumen_execdepth_create(void);
void lumen_execdepth_destroy(lumen_execdepth* handle);
int lumen_execdepth_set_assignment(lumen_execdepth* handle, const char* id,
    const char* name, int page, int slot, int sequence_id, int priority,
    int fader_mode, int button_mode, int flags, int exclusive_group,
    const char* tags);
int lumen_execdepth_remove_assignment(lumen_execdepth* handle, const char* id);
int lumen_execdepth_set_template(lumen_execdepth* handle, const char* id,
    const char* name, int sequence_id, int priority, int fader_mode,
    int button_mode, int flags, int exclusive_group, const char* tags);
int lumen_execdepth_remove_template(lumen_execdepth* handle, const char* id);
int lumen_execdepth_apply_template(lumen_execdepth* handle,
    const char* assignment_id, const char* template_id);
int lumen_execdepth_preview_assignment_codec(lumen_execdepth* handle,
    const char* assignment_id);
int lumen_execdepth_import_data(lumen_execdepth* handle, const char* encoded);
int lumen_execdepth_search(lumen_execdepth* handle, const char* text,
    int page, const char* tag, int sort_idx, int descending);
int lumen_execdepth_state_json(const lumen_execdepth* handle, char* out, int cap);
int lumen_execdepth_encode(const lumen_execdepth* handle, char* out, int cap);
int lumen_execdepth_decode(lumen_execdepth* handle, const char* data);
const char* lumen_execdepth_last_error(const lumen_execdepth* handle);
int lumen_execdepth_set_locked(lumen_execdepth* handle, const char* id, int value);
int lumen_execdepth_set_favorite(lumen_execdepth* handle, const char* id, int value);
int lumen_execdepth_set_note(lumen_execdepth* handle, const char* id, const char* note);
int lumen_execdepth_move_assignment(lumen_execdepth* handle, const char* id, int new_index);
int lumen_execdepth_rename_assignment(lumen_execdepth* handle, const char* id, const char* new_id);
int lumen_execdepth_duplicate_assignment(lumen_execdepth* handle, const char* id, const char* new_id);
int lumen_execdepth_batch(lumen_execdepth* handle, const char* op, const char* ids,
    const char* value_text, int value_int);
int lumen_execdepth_report(lumen_execdepth* handle, int format_idx);
int lumen_execdepth_import_policy(lumen_execdepth* handle, const char* encoded, int policy_idx);
int lumen_execdepth_search_filters(lumen_execdepth* handle, const char* text,
    int page, const char* tag, int sort_idx, int descending,
    int favorites_only, int locked_only);
int lumen_execdepth_add_template_from(lumen_execdepth* handle,
    const char* template_id, const char* name, const char* assignment_id);
int lumen_execdepth_rename_template(lumen_execdepth* handle,
    const char* template_id, const char* new_name);
int lumen_execdepth_instantiate_template(lumen_execdepth* handle,
    const char* template_id, const char* assignment_id, const char* name,
    int page, int slot);
int lumen_execdepth_save_search(lumen_execdepth* handle, const char* name);
int lumen_execdepth_apply_saved_search(lumen_execdepth* handle, const char* name);
int lumen_execdepth_delete_saved_search(lumen_execdepth* handle, const char* name);
int lumen_execdepth_propose(lumen_execdepth* handle, const char* purpose,
    const char* tags, int favorite, int energy);
int lumen_execdepth_preview_proposal(lumen_execdepth* handle, const char* assignment_id);
int lumen_execdepth_apply_proposal(lumen_execdepth* handle, const char* assignment_id);
int lumen_execdepth_teach(lumen_execdepth* handle, int mode);
int lumen_execdepth_export_data(const lumen_execdepth* handle, char* out, int cap);
#ifdef __cplusplus
}
#endif

#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Stable C ABI over lumen::seldepth (S08.01 depth, CP420) for
   the QML/Python Seldepth bridge. Stateful handle: selection
   order transform registry separate from ShowEngine (never
   touches live engine, never writes values); every mutation
   core-validated (slug id, mode 0..9, filter 0..2, seed
   0..999999, step 1..32, blocks 1..64, wings 1..8, groups
   0..64, centre 0..3, offset 0..63, repeat 1..64, scope 0..2,
   source 0..4, unique tags). Locked entries refuse edit/
   remove/move/rename/note/favorite/batch/import-replace/
   apply-template (explicit unlock reaches them). flags: bit0
   invert, bit1 mirror. AI apply inserts a validated transform
   only; live selection apply/output are separate staged
   intents, output blocked, TX OFF.
   tags: "tag1,tag2". sort_idx: 0 id, 1 name, 2 mode, 3 registry,
   4 favorite, 5 step. import policy: 0 reject, 1 skip,
   2 replace-unlocked, 3 rename-incoming.
   All int functions return 1 on success, 0 on failure
   (see lumen_seldepth_last_error). */
typedef struct lumen_seldepth lumen_seldepth;
lumen_seldepth* lumen_seldepth_create(void);
void lumen_seldepth_destroy(lumen_seldepth* handle);
int lumen_seldepth_set_entry(lumen_seldepth* handle, const char* id,
    const char* name, int mode, int filter, int seed,
    int step, int blocks, int wings, int groups,
    int centre, int offset, int repeat,
    int scope, int source, int flags, const char* tags);
int lumen_seldepth_remove_entry(lumen_seldepth* handle, const char* id);
int lumen_seldepth_set_template(lumen_seldepth* handle, const char* id,
    const char* name, int mode, int filter, int seed, int step,
    int blocks, int wings, int groups, int centre, int offset,
    int repeat, int scope, int source, int flags,
    const char* tags);
int lumen_seldepth_remove_template(lumen_seldepth* handle, const char* id);
int lumen_seldepth_apply_template(lumen_seldepth* handle,
    const char* entry_id, const char* template_id);
int lumen_seldepth_preview_entry_codec(lumen_seldepth* handle,
    const char* entry_id);
int lumen_seldepth_import_data(lumen_seldepth* handle, const char* encoded);
int lumen_seldepth_search(lumen_seldepth* handle, const char* text,
    int mode, const char* tag, int sort_idx, int descending);
int lumen_seldepth_state_json(const lumen_seldepth* handle, char* out, int cap);
int lumen_seldepth_encode(const lumen_seldepth* handle, char* out, int cap);
int lumen_seldepth_decode(lumen_seldepth* handle, const char* data);
const char* lumen_seldepth_last_error(const lumen_seldepth* handle);
int lumen_seldepth_set_locked(lumen_seldepth* handle, const char* id, int value);
int lumen_seldepth_set_favorite(lumen_seldepth* handle, const char* id, int value);
int lumen_seldepth_set_note(lumen_seldepth* handle, const char* id, const char* note);
int lumen_seldepth_move_entry(lumen_seldepth* handle, const char* id, int new_index);
int lumen_seldepth_rename_entry(lumen_seldepth* handle, const char* id, const char* new_id);
int lumen_seldepth_duplicate_entry(lumen_seldepth* handle, const char* id, const char* new_id);
int lumen_seldepth_batch(lumen_seldepth* handle, const char* op, const char* ids,
    const char* value_text, int value_int);
int lumen_seldepth_report(lumen_seldepth* handle, int format_idx);
int lumen_seldepth_import_policy(lumen_seldepth* handle, const char* encoded, int policy_idx);
int lumen_seldepth_search_filters(lumen_seldepth* handle, const char* text,
    int mode, const char* tag, int sort_idx, int descending,
    int favorites_only, int locked_only);
int lumen_seldepth_add_template_from(lumen_seldepth* handle,
    const char* template_id, const char* name, const char* entry_id);
int lumen_seldepth_rename_template(lumen_seldepth* handle,
    const char* template_id, const char* new_name);
int lumen_seldepth_instantiate_template(lumen_seldepth* handle,
    const char* template_id, const char* entry_id, const char* name,
    int mode, int seed, int filter);
int lumen_seldepth_save_search(lumen_seldepth* handle, const char* name);
int lumen_seldepth_apply_saved_search(lumen_seldepth* handle, const char* name);
int lumen_seldepth_delete_saved_search(lumen_seldepth* handle, const char* name);
int lumen_seldepth_propose(lumen_seldepth* handle, const char* purpose,
    const char* tags, int favorite, int energy);
int lumen_seldepth_preview_proposal(lumen_seldepth* handle, const char* entry_id);
int lumen_seldepth_apply_proposal(lumen_seldepth* handle, const char* entry_id);
int lumen_seldepth_teach(lumen_seldepth* handle, int mode);
int lumen_seldepth_export_data(const lumen_seldepth* handle, char* out, int cap);
#ifdef __cplusplus
}
#endif

#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Stable C ABI over lumen::cuedepth (S12.01 depth, CP417) for
   the QML/Python Cuedepth bridge. Stateful handle: part-cue &
   per-attribute timing registry separate from ShowEngine (never
   touches live engine, never plays a cue); every mutation
   core-validated (slug id, list 1..64, part 0..63, cue_x100
   0..999900, fades/delay/attr 0..600000 ms, follow -1..3600000,
   attr_class 0..7, tracking 0..2, trigger 0..4, unique tags).
   Locked entries refuse edit/remove/move/rename/note/favorite/
   batch/import-replace/apply-template (explicit unlock reaches
   them). flags: bit0 block_cue, bit1 mib. AI apply inserts a
   validated timing only; live apply/output are separate staged
   intents, output blocked, TX OFF.
   tags: "tag1,tag2". sort_idx: 0 id, 1 name, 2 cue, 3 registry,
   4 favorite, 5 fade. import policy: 0 reject, 1 skip,
   2 replace-unlocked, 3 rename-incoming.
   All int functions return 1 on success, 0 on failure
   (see lumen_cuedepth_last_error). */
typedef struct lumen_cuedepth lumen_cuedepth;
lumen_cuedepth* lumen_cuedepth_create(void);
void lumen_cuedepth_destroy(lumen_cuedepth* handle);
int lumen_cuedepth_set_entry(lumen_cuedepth* handle, const char* id,
    const char* name, int list_no, int part, int cue_x100,
    int fade_in_ms, int fade_out_ms, int delay_ms, int follow_ms,
    int attr_class, int attr_delay_ms, int attr_fade_ms,
    int tracking, int trigger, int flags, const char* tags);
int lumen_cuedepth_remove_entry(lumen_cuedepth* handle, const char* id);
int lumen_cuedepth_set_template(lumen_cuedepth* handle, const char* id,
    const char* name, int fade_in_ms, int fade_out_ms, int delay_ms,
    int follow_ms, int attr_class, int attr_delay_ms,
    int attr_fade_ms, int tracking, int trigger, int flags,
    const char* tags);
int lumen_cuedepth_remove_template(lumen_cuedepth* handle, const char* id);
int lumen_cuedepth_apply_template(lumen_cuedepth* handle,
    const char* entry_id, const char* template_id);
int lumen_cuedepth_preview_entry_codec(lumen_cuedepth* handle,
    const char* entry_id);
int lumen_cuedepth_import_data(lumen_cuedepth* handle, const char* encoded);
int lumen_cuedepth_search(lumen_cuedepth* handle, const char* text,
    int list_no, const char* tag, int sort_idx, int descending);
int lumen_cuedepth_state_json(const lumen_cuedepth* handle, char* out, int cap);
int lumen_cuedepth_encode(const lumen_cuedepth* handle, char* out, int cap);
int lumen_cuedepth_decode(lumen_cuedepth* handle, const char* data);
const char* lumen_cuedepth_last_error(const lumen_cuedepth* handle);
int lumen_cuedepth_set_locked(lumen_cuedepth* handle, const char* id, int value);
int lumen_cuedepth_set_favorite(lumen_cuedepth* handle, const char* id, int value);
int lumen_cuedepth_set_note(lumen_cuedepth* handle, const char* id, const char* note);
int lumen_cuedepth_move_entry(lumen_cuedepth* handle, const char* id, int new_index);
int lumen_cuedepth_rename_entry(lumen_cuedepth* handle, const char* id, const char* new_id);
int lumen_cuedepth_duplicate_entry(lumen_cuedepth* handle, const char* id, const char* new_id);
int lumen_cuedepth_batch(lumen_cuedepth* handle, const char* op, const char* ids,
    const char* value_text, int value_int);
int lumen_cuedepth_report(lumen_cuedepth* handle, int format_idx);
int lumen_cuedepth_import_policy(lumen_cuedepth* handle, const char* encoded, int policy_idx);
int lumen_cuedepth_search_filters(lumen_cuedepth* handle, const char* text,
    int list_no, const char* tag, int sort_idx, int descending,
    int favorites_only, int locked_only);
int lumen_cuedepth_add_template_from(lumen_cuedepth* handle,
    const char* template_id, const char* name, const char* entry_id);
int lumen_cuedepth_rename_template(lumen_cuedepth* handle,
    const char* template_id, const char* new_name);
int lumen_cuedepth_instantiate_template(lumen_cuedepth* handle,
    const char* template_id, const char* entry_id, const char* name,
    int list_no, int cue_x100, int part);
int lumen_cuedepth_save_search(lumen_cuedepth* handle, const char* name);
int lumen_cuedepth_apply_saved_search(lumen_cuedepth* handle, const char* name);
int lumen_cuedepth_delete_saved_search(lumen_cuedepth* handle, const char* name);
int lumen_cuedepth_propose(lumen_cuedepth* handle, const char* purpose,
    const char* tags, int favorite, int energy);
int lumen_cuedepth_preview_proposal(lumen_cuedepth* handle, const char* entry_id);
int lumen_cuedepth_apply_proposal(lumen_cuedepth* handle, const char* entry_id);
int lumen_cuedepth_teach(lumen_cuedepth* handle, int mode);
int lumen_cuedepth_export_data(const lumen_cuedepth* handle, char* out, int cap);
#ifdef __cplusplus
}
#endif

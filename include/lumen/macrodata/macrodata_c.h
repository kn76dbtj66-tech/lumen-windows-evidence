#pragma once
/* Stable C ABI over lumen::macrodata for the QML/Python Macrodata bridge
   (Nova UI-core integration, S26.91). Stateful handle: Registry of
   macros/templates/presets, all validated by the core. Virtual model
   only: macros/triggers are data, nothing is executed and no
   DMX/network output exists (TX OFF).
   All functions are null-safe; string outputs are NUL-terminated and
   truncated to the caller buffer. Return 1 on success, 0 on failure
   (see lumen_macrodata_last_error). */
#ifdef __cplusplus
extern "C" {
#endif

/* Legacy demo probe: macros, templates, presets, triggers, enabled,
   encoded bytes, codec ok. */
int lumen_macrodata_demo(double* out, int capacity);

typedef struct lumen_macrodata lumen_macrodata;

/* Seeded with labelled demo macros (blackout, house-half), builtin
   templates and a demo preset; no trigger is ever executed. */
lumen_macrodata* lumen_macrodata_create(void);
void lumen_macrodata_destroy(lumen_macrodata* handle);

/* Core-validated macro add/erase/enable. tags_csv is comma-separated;
   a non-empty trigger_type adds one trigger (id "t1"). Duplicate ids
   and empty id/name are rejected, state untouched. */
int lumen_macrodata_add_macro(lumen_macrodata* handle, const char* id,
                              const char* name, const char* description,
                              const char* tags_csv, int enabled,
                              const char* trigger_type,
                              const char* trigger_value);
int lumen_macrodata_erase_macro(lumen_macrodata* handle, const char* id);
int lumen_macrodata_set_enabled(lumen_macrodata* handle, const char* id,
                                int enabled);

/* View filter for state_json macros: core Query text/tag/enabled
   (enabled_filter -1=any 0=disabled 1=enabled), sort_idx
   0=id 1=name 2=trigger_count. */
int lumen_macrodata_search(lumen_macrodata* handle, const char* text,
                           const char* tag, int enabled_filter,
                           int sort_idx, int descending);

/* Instantiate a builtin template under a new macro id (core
   Registry::instantiate_template); duplicate ids are rejected. */
int lumen_macrodata_instantiate_template(lumen_macrodata* handle,
                                         const char* template_id,
                                         const char* new_macro_id);

/* Apply a builtin preset profile (core Registry::apply_preset);
   replace=1 swaps the macro set, replace=0 merges and conflicts
   are rejected with state untouched. */
int lumen_macrodata_apply_preset(lumen_macrodata* handle,
                                 const char* preset_id, int replace);

/* Full live state as JSON: filtered/sorted macros with tags/triggers,
   counts, templates, presets, encoded byte size, codec round-trip
   flag and txOff. */
int lumen_macrodata_state_json(const lumen_macrodata* handle, char* out,
                               int cap);

/* Snapshot/restore of the macro set (core export_profile/
   import_profile codec) — the bridge's undo/redo currency.
   Templates/presets are seed data and are not part of the snapshot.
   Failed decode keeps state. */
int lumen_macrodata_encode(const lumen_macrodata* handle, char* out,
                           int cap);
int lumen_macrodata_decode(lumen_macrodata* handle, const char* data);

/* Depth (S26.91, append-only): locked/favorite/note, registry move,
   rename/duplicate/replace, user templates, batch, report, import
   policies, favorites/locked search filters, saved searches, AI
   macro propose/preview/apply/teach. Sort codes add 3 registry,
   4 favorite. Import policies: 0 reject, 1 skip, 2 replace-unlocked,
   3 rename-incoming. Snapshot encode =
   LUMEN-MACRODATA-SNAPSHOT/2 (macros/templates/teach/saved);
   legacy profile codec /1 and /2 still decode. Macros are virtual
   data, never executed, TX OFF. */
int lumen_macrodata_replace_macro(lumen_macrodata* handle, const char* id,
                                  const char* name, const char* description,
                                  const char* tags_csv, int enabled,
                                  const char* trigger_type,
                                  const char* trigger_value);
int lumen_macrodata_set_locked(lumen_macrodata* handle, const char* id, int value);
int lumen_macrodata_set_favorite(lumen_macrodata* handle, const char* id, int value);
int lumen_macrodata_set_note(lumen_macrodata* handle, const char* id, const char* note);
int lumen_macrodata_move_macro(lumen_macrodata* handle, const char* id, int new_index);
int lumen_macrodata_rename_macro(lumen_macrodata* handle, const char* id, const char* new_id);
int lumen_macrodata_duplicate_macro(lumen_macrodata* handle, const char* id, const char* new_id);
int lumen_macrodata_add_template(lumen_macrodata* handle, const char* template_id, const char* name, const char* macro_id);
int lumen_macrodata_remove_template(lumen_macrodata* handle, const char* template_id);
int lumen_macrodata_rename_template(lumen_macrodata* handle, const char* template_id, const char* new_name);
int lumen_macrodata_batch(lumen_macrodata* handle, const char* op, const char* ids_csv, const char* value_text, int value_int);
int lumen_macrodata_report(lumen_macrodata* handle, int format_idx);
int lumen_macrodata_import_policy(lumen_macrodata* handle, const char* data, int policy_idx);
int lumen_macrodata_search_filters(lumen_macrodata* handle, const char* text, const char* tag, int enabled_filter, int sort_idx, int descending, int favorites_only, int locked_only);
int lumen_macrodata_save_search(lumen_macrodata* handle, const char* name);
int lumen_macrodata_apply_saved_search(lumen_macrodata* handle, const char* name);
int lumen_macrodata_delete_saved_search(lumen_macrodata* handle, const char* name);
int lumen_macrodata_propose(lumen_macrodata* handle, const char* purpose, const char* tags_csv, int trigger_count, int enabled);
int lumen_macrodata_preview_proposal(lumen_macrodata* handle, const char* macro_id);
int lumen_macrodata_apply_proposal(lumen_macrodata* handle, const char* macro_id);
int lumen_macrodata_teach(lumen_macrodata* handle, int mode);
/* Profile codec export (LUMEN-MACRO-PROFILE/2) for clipboard/import. */
int lumen_macrodata_export_data(const lumen_macrodata* handle, char* out, int cap);

const char* lumen_macrodata_last_error(const lumen_macrodata* handle);

#ifdef __cplusplus
}
#endif

#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo: commands, macros, presets, templates, expanded lines, encoded bytes, codec ok. */
int lumen_cmddata_demo(double* out, int capacity);

/* Stable C ABI over lumen::cmddata for the QML/Python Cmddata
   bridge (S10.91 UI-core). Stateful handle: the working Profile
   (commands/macros/presets/templates) stays in the core; every
   mutation is validated on a candidate profile through the core
   codec/Registry rules (valid names, no duplicate or shared
   command/macro names, script lines parse) and failed edits leave
   the previous state untouched. Removing a command/macro that a
   macro or preset still references is refused with the referrers
   named. Macro expansion (Registry::expand_script, $1.. args,
   recursion/depth/unknown refused by the core), preset expansion,
   template rendering (${key} values) and search (text/kind/sort,
   core search_entries) are core-side. Profile import/export and
   the undo/redo snapshot use the core LUMEN-CMD-PROFILE codec.
   Model only: expanded/rendered lines are shown, never executed,
   no fixture or physical output is driven, TX OFF.
   Macro/preset lines_text is newline-separated script lines.
   kind_idx: -1 any, 0 command, 1 macro, 2 preset, 3 template.
   sort_idx: 0 name asc, 1 name desc, 2 kind then name.
   All int functions return 1 on success, 0 on failure (see
   lumen_cmddata_last_error). */
typedef struct lumen_cmddata lumen_cmddata;

lumen_cmddata* lumen_cmddata_create(void);
void lumen_cmddata_destroy(lumen_cmddata* handle);

int lumen_cmddata_set_command(lumen_cmddata* handle, const char* name,
                              const char* description);
int lumen_cmddata_remove_command(lumen_cmddata* handle, const char* name);
int lumen_cmddata_set_macro(lumen_cmddata* handle, const char* name,
                            const char* description, const char* lines_text);
int lumen_cmddata_remove_macro(lumen_cmddata* handle, const char* name);
int lumen_cmddata_set_preset(lumen_cmddata* handle, const char* name,
                             const char* description, const char* lines_text);
int lumen_cmddata_remove_preset(lumen_cmddata* handle, const char* name);
/* Expand a preset's script through the macro registry (preview only). */
int lumen_cmddata_expand_preset(lumen_cmddata* handle, const char* name);
int lumen_cmddata_set_template(lumen_cmddata* handle, const char* name,
                               const char* description, const char* body);
int lumen_cmddata_remove_template(lumen_cmddata* handle, const char* name);
/* Expand an ad-hoc script through the macro registry (preview only). */
int lumen_cmddata_expand_script(lumen_cmddata* handle, const char* script);
/* Render a template with values_csv "who=Ada,attr=dimmer" (preview only). */
int lumen_cmddata_render_template(lumen_cmddata* handle, const char* name,
                                  const char* values_csv);
int lumen_cmddata_set_profile_name(lumen_cmddata* handle, const char* name);
/* Core profile import (LUMEN-CMD-PROFILE codec), atomic decode before swap. */
int lumen_cmddata_import_profile(lumen_cmddata* handle, const char* encoded);
int lumen_cmddata_search(lumen_cmddata* handle, const char* text,
                         int kind_idx, int sort_idx);
int lumen_cmddata_state_json(const lumen_cmddata* handle, char* out, int cap);
int lumen_cmddata_encode(const lumen_cmddata* handle, char* out, int cap);
int lumen_cmddata_decode(lumen_cmddata* handle, const char* data);
/* Depth (S10.91): locked/favorite/note/tags, registry move,
   rename (rewrites invoking lines), duplicate, user-template
   ops, counted batch, report, import merge policies, saved
   searches, AI macro propose/preview/apply/teach/explain.
   kind_idx here: 0 command, 1 macro, 2 preset, 3 template.
   Apply is a validated undoable intent at the bridge;
   expanded lines are preview only, output blocked:
   lumen_cmddata_request_output(1) is refused by the
   interlock. TX OFF. */
int lumen_cmddata_request_output(lumen_cmddata* handle, int enabled);
int lumen_cmddata_set_locked(lumen_cmddata* handle, int kind_idx,
                             const char* name, int value);
int lumen_cmddata_set_favorite(lumen_cmddata* handle, int kind_idx,
                               const char* name, int value);
int lumen_cmddata_set_note(lumen_cmddata* handle, int kind_idx,
                           const char* name, const char* note);
int lumen_cmddata_set_tags(lumen_cmddata* handle, int kind_idx,
                           const char* name, const char* tags_csv);
int lumen_cmddata_move_entry(lumen_cmddata* handle, int kind_idx,
                             const char* name, int new_index);
int lumen_cmddata_rename_entry(lumen_cmddata* handle, int kind_idx,
                               const char* name, const char* new_name);
int lumen_cmddata_duplicate_entry(lumen_cmddata* handle, int kind_idx,
                                  const char* name,
                                  const char* new_name);
int lumen_cmddata_add_preset_from_macro(lumen_cmddata* handle,
                                        const char* name,
                                        const char* macro_name);
int lumen_cmddata_add_template_from_preset(lumen_cmddata* handle,
                                           const char* name,
                                           const char* preset_name);
/* ids_csv: "kind:name,..." keys. op: delete|add-tag|
   remove-tag|favorite|lock|prefix-note|append-line. */
int lumen_cmddata_batch(lumen_cmddata* handle, const char* op,
                        const char* ids_csv, const char* value_text,
                        int value_int);
/* format_idx: 0 text, 1 CSV, 2 Markdown (state reportText). */
int lumen_cmddata_report(lumen_cmddata* handle, int format_idx);
/* policy_idx: 0 reject, 1 skip, 2 replace-unlocked, 3 rename. */
int lumen_cmddata_import_policy(lumen_cmddata* handle, const char* data,
                                int policy_idx);
int lumen_cmddata_search_filters(lumen_cmddata* handle, const char* text,
                                 int kind_idx, int sort_idx,
                                 const char* tags_csv,
                                 int favorites_only, int locked_only);
int lumen_cmddata_save_search(lumen_cmddata* handle, const char* name);
int lumen_cmddata_apply_saved_search(lumen_cmddata* handle,
                                     const char* name);
int lumen_cmddata_delete_saved_search(lumen_cmddata* handle,
                                      const char* name);
int lumen_cmddata_propose(lumen_cmddata* handle, const char* purpose,
                          const char* tags_csv, int favorite);
int lumen_cmddata_preview_proposal(lumen_cmddata* handle,
                                   const char* name);
int lumen_cmddata_apply_proposal(lumen_cmddata* handle,
                                 const char* name);
/* mode: 0 accept, 1 reject, 2 edited. */
int lumen_cmddata_teach(lumen_cmddata* handle, int mode);
int lumen_cmddata_export_data(const lumen_cmddata* handle, char* out,
                              int cap);
const char* lumen_cmddata_last_error(const lumen_cmddata* handle);
#ifdef __cplusplus
}
#endif

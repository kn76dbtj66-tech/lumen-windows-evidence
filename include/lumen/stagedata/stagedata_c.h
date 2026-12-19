#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo: templates, presets, plots, fixtures, search hits, encoded bytes, codec ok. */
int lumen_stagedata_demo(double* out, int capacity);

/* Stable C ABI over lumen::stagedata for the QML/Python
   Stagedata bridge (S16.91 depth). Stateful handle: the
   working registry (plots/presets/fixture templates +
   registry order) stays in the core; every mutation is
   validated by the core (locked-safe, duplicate/invalid
   refused, failed edits leave state untouched). Search
   (text/kind/sort/tags/favorite/locked), counted batch,
   report text/CSV/Markdown, import merge policies, saved
   searches and AI plot propose/preview/apply/teach/explain
   are core-side. Snapshot encode = catalog codec v2
   (meta+order+safety noOutput/txOff) + teach/saved-search
   records; v1 plot/profile codecs still decode. Model only:
   no rigging load calculation, no DMX/network output;
   enabling output is refused by the interlock. TX OFF.
   kind_idx: -1 any (search), 0 plot, 1 preset, 2 template.
   sort_idx: 0 name asc, 1 name desc, 2 kind+name,
   3 registry, 4 favorite.
   Plot body: "width_mm;height_mm[;fixtureCount]" (fixtures
   preserved on edit). Preset body: "fixtureCount" (fixtures
   preserved). Template body: "type;channels;width_mm;height_mm".
   All int functions return 1 on success, 0 on failure (see
   lumen_stagedata_last_error). */
typedef struct lumen_stagedata lumen_stagedata;

lumen_stagedata* lumen_stagedata_create(void);
void lumen_stagedata_destroy(lumen_stagedata* handle);

int lumen_stagedata_set_plot(lumen_stagedata* handle,
                             const char* id, const char* name,
                             const char* body);
int lumen_stagedata_remove_plot(lumen_stagedata* handle,
                                const char* id);
int lumen_stagedata_set_preset(lumen_stagedata* handle,
                               const char* id, const char* name,
                               const char* body);
int lumen_stagedata_remove_preset(lumen_stagedata* handle,
                                  const char* id);
int lumen_stagedata_set_template(lumen_stagedata* handle,
                                 const char* id, const char* name,
                                 const char* body);
int lumen_stagedata_remove_template(lumen_stagedata* handle,
                                    const char* id);
int lumen_stagedata_set_title(lumen_stagedata* handle,
                              const char* title);
/* Whole-registry import (codec v1/v2), atomic decode first. */
int lumen_stagedata_import_document(lumen_stagedata* handle,
                                    const char* encoded);
int lumen_stagedata_search(lumen_stagedata* handle, const char* text,
                           int kind_idx, int sort_idx);
int lumen_stagedata_state_json(const lumen_stagedata* handle,
                               char* out, int cap);
int lumen_stagedata_encode(const lumen_stagedata* handle, char* out,
                           int cap);
int lumen_stagedata_decode(lumen_stagedata* handle, const char* data);
/* Depth: locked/favorite/note/tags, registry move, rename
   (template rename rewrites fixture references), duplicate,
   user templates, counted batch, report, import policies,
   saved searches, AI propose/preview/apply/teach/explain. */
int lumen_stagedata_request_output(lumen_stagedata* handle,
                                   int enabled);
int lumen_stagedata_set_locked(lumen_stagedata* handle, int kind_idx,
                               const char* name, int value);
int lumen_stagedata_set_favorite(lumen_stagedata* handle,
                                 int kind_idx, const char* name,
                                 int value);
int lumen_stagedata_set_note(lumen_stagedata* handle, int kind_idx,
                             const char* name, const char* note);
int lumen_stagedata_set_tags(lumen_stagedata* handle, int kind_idx,
                             const char* name, const char* tags_csv);
int lumen_stagedata_move_entry(lumen_stagedata* handle, int kind_idx,
                               const char* name, int new_index);
int lumen_stagedata_rename_entry(lumen_stagedata* handle,
                                 int kind_idx, const char* name,
                                 const char* new_name);
int lumen_stagedata_duplicate_entry(lumen_stagedata* handle,
                                    int kind_idx, const char* name,
                                    const char* new_name);
int lumen_stagedata_add_preset_from_plot(lumen_stagedata* handle,
                                         const char* plot_id,
                                         const char* new_id);
int lumen_stagedata_add_template_from_fixture(lumen_stagedata* handle,
                                              const char* plot_id,
                                              const char* fixture_id,
                                              const char* new_id);
int lumen_stagedata_instantiate_preset(lumen_stagedata* handle,
                                       const char* plot_id,
                                       const char* preset_id);
/* ids_csv: "kind:id,...". op: delete|add-tag|remove-tag|
   favorite|lock|prefix-note. */
int lumen_stagedata_batch(lumen_stagedata* handle, const char* op,
                          const char* ids_csv,
                          const char* value_text, int value_int);
/* format_idx: 0 text, 1 CSV, 2 Markdown (state reportText). */
int lumen_stagedata_report(lumen_stagedata* handle, int format_idx);
/* policy_idx: 0 reject, 1 skip, 2 replace-unlocked, 3 rename. */
int lumen_stagedata_import_policy(lumen_stagedata* handle,
                                  const char* data, int policy_idx);
int lumen_stagedata_search_filters(lumen_stagedata* handle,
                                   const char* text, int kind_idx,
                                   int sort_idx, const char* tags_csv,
                                   int favorites_only,
                                   int locked_only);
int lumen_stagedata_save_search(lumen_stagedata* handle,
                                const char* name);
int lumen_stagedata_apply_saved_search(lumen_stagedata* handle,
                                       const char* name);
int lumen_stagedata_delete_saved_search(lumen_stagedata* handle,
                                        const char* name);
int lumen_stagedata_propose(lumen_stagedata* handle,
                            const char* purpose,
                            const char* tags_csv, int favorite);
int lumen_stagedata_preview_proposal(lumen_stagedata* handle,
                                     const char* name);
int lumen_stagedata_apply_proposal(lumen_stagedata* handle,
                                   const char* name);
/* mode: 0 accept, 1 reject, 2 edited. */
int lumen_stagedata_teach(lumen_stagedata* handle, int mode);
int lumen_stagedata_export_data(const lumen_stagedata* handle,
                                char* out, int cap);
const char* lumen_stagedata_last_error(const lumen_stagedata* handle);
#ifdef __cplusplus
}
#endif

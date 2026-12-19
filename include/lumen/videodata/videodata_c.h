#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo: layers, presets, templates, width, height, encoded bytes, codec ok. */
int lumen_videodata_demo(double* out, int capacity);

/* Stable C ABI over lumen::videodata for the QML/Python
   Videodata bridge (S20.91 depth). Stateful handle: the
   working VideoDocument (layers/presets/templates + registry
   order) stays in the core; every mutation is validated by
   the core (locked-safe, duplicate/invalid refused, failed
   edits leave state untouched). Search (text/kind/sort/tags/
   favorite/locked), counted batch, report text/CSV/Markdown,
   import merge policies, saved searches and AI layer
   propose/preview/apply/teach/explain are core-side.
   Snapshot encode = catalog codec v2 (meta+order+safety
   noOutput/txOff) + teach/saved-search records; v1 document
   codec still decodes. Metadata only: no decoder, capture,
   file playback or display/LED/projector output; enabling
   output is refused by the interlock. TX OFF, no video
   device is touched.
   kind_idx: -1 any (search), 0 layer, 1 preset, 2 template.
   sort_idx: 0 name asc, 1 name desc, 2 kind+name,
   3 registry, 4 favorite.
   Layer body: "source;first;last;stack;visible;opacity".
   Preset/template body: "codec;pixel;width;height;fpsNum;fpsDen"
   (template save preserves its layers; a new template
   captures the current layers).
   All int functions return 1 on success, 0 on failure (see
   lumen_videodata_last_error). */
typedef struct lumen_videodata lumen_videodata;

lumen_videodata* lumen_videodata_create(void);
void lumen_videodata_destroy(lumen_videodata* handle);

int lumen_videodata_set_layer(lumen_videodata* handle,
                              const char* id, const char* name,
                              const char* body);
int lumen_videodata_remove_layer(lumen_videodata* handle,
                                 const char* id);
int lumen_videodata_set_preset(lumen_videodata* handle,
                               const char* name, const char* body);
int lumen_videodata_remove_preset(lumen_videodata* handle,
                                  const char* name);
int lumen_videodata_set_template(lumen_videodata* handle,
                                 const char* name, const char* body);
int lumen_videodata_remove_template(lumen_videodata* handle,
                                    const char* name);
int lumen_videodata_set_title(lumen_videodata* handle,
                              const char* title);
/* Whole-document import (codec v1/v2), atomic decode first. */
int lumen_videodata_import_document(lumen_videodata* handle,
                                    const char* encoded);
int lumen_videodata_search(lumen_videodata* handle, const char* text,
                           int kind_idx, int sort_idx);
int lumen_videodata_state_json(const lumen_videodata* handle,
                               char* out, int cap);
int lumen_videodata_encode(const lumen_videodata* handle, char* out,
                           int cap);
int lumen_videodata_decode(lumen_videodata* handle, const char* data);
/* Depth: locked/favorite/note/tags, registry move, rename
   (layer rename rewrites template copies), duplicate, user
   templates, counted batch, report, import policies, saved
   searches, AI propose/preview/apply/teach/explain. */
int lumen_videodata_request_output(lumen_videodata* handle,
                                   int enabled);
int lumen_videodata_set_locked(lumen_videodata* handle, int kind_idx,
                               const char* name, int value);
int lumen_videodata_set_favorite(lumen_videodata* handle,
                                 int kind_idx, const char* name,
                                 int value);
int lumen_videodata_set_note(lumen_videodata* handle, int kind_idx,
                             const char* name, const char* note);
int lumen_videodata_set_tags(lumen_videodata* handle, int kind_idx,
                             const char* name, const char* tags_csv);
int lumen_videodata_move_entry(lumen_videodata* handle, int kind_idx,
                               const char* name, int new_index);
int lumen_videodata_rename_entry(lumen_videodata* handle,
                                 int kind_idx, const char* name,
                                 const char* new_name);
int lumen_videodata_duplicate_entry(lumen_videodata* handle,
                                    int kind_idx, const char* name,
                                    const char* new_name);
int lumen_videodata_add_preset_from_document(lumen_videodata* handle,
                                             const char* name);
int lumen_videodata_add_template_from_layers(lumen_videodata* handle,
                                             const char* name);
int lumen_videodata_instantiate_template(lumen_videodata* handle,
                                         const char* name,
                                         const char* id_prefix);
/* ids_csv: "kind:name,...". op: delete|add-tag|remove-tag|
   favorite|lock|prefix-note|visible. */
int lumen_videodata_batch(lumen_videodata* handle, const char* op,
                          const char* ids_csv,
                          const char* value_text, int value_int);
/* format_idx: 0 text, 1 CSV, 2 Markdown (state reportText). */
int lumen_videodata_report(lumen_videodata* handle, int format_idx);
/* policy_idx: 0 reject, 1 skip, 2 replace-unlocked, 3 rename. */
int lumen_videodata_import_policy(lumen_videodata* handle,
                                  const char* data, int policy_idx);
int lumen_videodata_search_filters(lumen_videodata* handle,
                                   const char* text, int kind_idx,
                                   int sort_idx, const char* tags_csv,
                                   int favorites_only,
                                   int locked_only);
int lumen_videodata_save_search(lumen_videodata* handle,
                                const char* name);
int lumen_videodata_apply_saved_search(lumen_videodata* handle,
                                       const char* name);
int lumen_videodata_delete_saved_search(lumen_videodata* handle,
                                        const char* name);
int lumen_videodata_propose(lumen_videodata* handle,
                            const char* purpose,
                            const char* tags_csv, int favorite);
int lumen_videodata_preview_proposal(lumen_videodata* handle,
                                     const char* name);
int lumen_videodata_apply_proposal(lumen_videodata* handle,
                                   const char* name);
/* mode: 0 accept, 1 reject, 2 edited. */
int lumen_videodata_teach(lumen_videodata* handle, int mode);
int lumen_videodata_export_data(const lumen_videodata* handle,
                                char* out, int cap);
const char* lumen_videodata_last_error(const lumen_videodata* handle);
#ifdef __cplusplus
}
#endif

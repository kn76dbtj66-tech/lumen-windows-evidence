#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo: entries, templates, search hits, footprint, overlap rejected,
   csv bytes, codec ok. */
int lumen_patchdata_demo(double* out, int capacity);

/* Stable C ABI over lumen::patchdata for the QML/Python Patchdata
   bridge (S07.91 UI-core). Stateful handle: EntryRegistry (overlap
   guard), TemplateRegistry and the profile codec stay in the core;
   every mutation is core-validated and atomic where the core is
   (replace / CSV import / snapshot decode). Model only: patch data
   never drives fixtures or physical output, TX OFF.
   Tags are comma-separated; profile channels are
   "Name:offset:default,..." (offset 1..512, default 0..255).
   Search sort: 0 id, 1 fixture, 2 profile, 3 address; universe 0 =
   all universes. Encode/decode is the LUMEN-PATCHDATA/1 snapshot
   (entries via the core CSV codec) used for undo/redo.
   All int functions return 1 on success, 0 on failure (see
   lumen_patchdata_last_error). */
typedef struct lumen_patchdata lumen_patchdata;

lumen_patchdata* lumen_patchdata_create(void);
void lumen_patchdata_destroy(lumen_patchdata* handle);

int lumen_patchdata_add_entry(lumen_patchdata* handle, const char* id,
                              const char* fixture, const char* profile,
                              int universe, int address, int footprint,
                              const char* tags_csv);
int lumen_patchdata_replace_entry(lumen_patchdata* handle, const char* id,
                                  const char* fixture, const char* profile,
                                  int universe, int address, int footprint,
                                  const char* tags_csv);
int lumen_patchdata_remove_entry(lumen_patchdata* handle, const char* id);
int lumen_patchdata_add_template(lumen_patchdata* handle, const char* name,
                                 const char* fixture, const char* profile,
                                 int footprint, const char* tags_csv);
int lumen_patchdata_instantiate_template(lumen_patchdata* handle,
                                         const char* name, const char* id,
                                         int universe, int address);
/* Core CSV import (id,fixture,profile,universe,address,footprint,tags),
   atomic in the EntryRegistry. */
int lumen_patchdata_import_csv(lumen_patchdata* handle, const char* csv);
/* Profile codec: validated + encode/decode round-trip before swap. */
int lumen_patchdata_set_profile(lumen_patchdata* handle, const char* name,
                                const char* channels_csv);
int lumen_patchdata_search(lumen_patchdata* handle, const char* text,
                           int universe, const char* tag, int sort_idx,
                           int descending);
/* Depth (S07.91, append-only): locked/favorite/note, registry
   move/rename/duplicate, template remove/rename, batch
   (delete|add-tag|remove-tag|prefix-fixture|favorite|lock|
   move-universe), report (0 text, 1 CSV, 2 Markdown), CSV import
   merge policies (0 reject, 1 skip, 2 replace-unlocked,
   3 rename-incoming), search filters (sort 4 registry,
   5 footprint), saved searches, AI placement hooks
   (propose/preview/apply validated undoable/teach/explain in
   state JSON; physical output blocked, TX OFF). Snapshot
   LUMEN-PATCHDATA/2 carries entry meta/teach/saved searches;
   /1 snapshots still decode. */
int lumen_patchdata_set_locked(lumen_patchdata* handle, const char* id,
                               int value);
int lumen_patchdata_set_favorite(lumen_patchdata* handle, const char* id,
                                 int value);
int lumen_patchdata_set_note(lumen_patchdata* handle, const char* id,
                             const char* note);
int lumen_patchdata_move_entry(lumen_patchdata* handle, const char* id,
                               int new_index);
int lumen_patchdata_rename_entry(lumen_patchdata* handle, const char* id,
                                 const char* new_id);
int lumen_patchdata_duplicate_entry(lumen_patchdata* handle, const char* id,
                                    const char* new_id);
int lumen_patchdata_remove_template(lumen_patchdata* handle,
                                    const char* name);
int lumen_patchdata_rename_template(lumen_patchdata* handle,
                                    const char* name,
                                    const char* new_name);
int lumen_patchdata_batch(lumen_patchdata* handle, const char* op,
                          const char* ids_csv, const char* value_text,
                          int value_int);
int lumen_patchdata_report(lumen_patchdata* handle, int format_idx);
int lumen_patchdata_import_csv_policy(lumen_patchdata* handle,
                                      const char* csv, int policy_idx);
int lumen_patchdata_search_filters(lumen_patchdata* handle,
                                   const char* text, int universe,
                                   const char* tag, int sort_idx,
                                   int descending, int favorites_only,
                                   int locked_only);
int lumen_patchdata_save_search(lumen_patchdata* handle, const char* name);
int lumen_patchdata_apply_saved_search(lumen_patchdata* handle,
                                       const char* name);
int lumen_patchdata_delete_saved_search(lumen_patchdata* handle,
                                        const char* name);
int lumen_patchdata_propose(lumen_patchdata* handle, const char* fixture,
                            const char* profile, int footprint,
                            int preferred_universe, const char* tags_csv);
int lumen_patchdata_preview_proposal(lumen_patchdata* handle,
                                     const char* entry_id);
int lumen_patchdata_apply_proposal(lumen_patchdata* handle,
                                   const char* entry_id);
int lumen_patchdata_teach(lumen_patchdata* handle, int mode);
int lumen_patchdata_state_json(const lumen_patchdata* handle, char* out,
                               int cap);
int lumen_patchdata_encode(const lumen_patchdata* handle, char* out, int cap);
int lumen_patchdata_decode(lumen_patchdata* handle, const char* data);
const char* lumen_patchdata_last_error(const lumen_patchdata* handle);
#ifdef __cplusplus
}
#endif

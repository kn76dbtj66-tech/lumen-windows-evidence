#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo: profiles, styles, presets, bpm, intensity, encoded bytes, codec ok. */
int lumen_dirdata_demo(double* out, int capacity);

/* Stable C ABI over lumen::dirdata for the QML/Python
   Dirdata bridge (S28.91 UI-core). Stateful handle: the
   working DirectorData (styles + presets + Director
   profiles) stays in the core; profile save/search/codec
   preview and profile import/export are core operations
   (save requires an existing style, bpm 20..300, intensity
   0..100, non-empty tags normalized by the core; search is
   core text/style/bpm-range/tag with sort id/name/style/bpm).
   The core registries are insert-only, so style/preset
   upsert and the atomicity of profile import (core import
   is partial: valid lines land, bad lines are reported)
   are done on a candidate copy in this C layer and only
   committed when the core accepts everything; a refused
   import names the core line errors and leaves the state
   untouched. Removing a style referenced by profiles or
   presets is refused with the referents named; a preset
   whose style does not exist is refused here (the core
   preset registry alone does not check that). Applying a
   preset is core instantiate + core save under a new
   profile id (existing id refused, never overwritten).
   Depth (CP395): locked/favorite profiles (locked never
   edited/removed/moved/batch-mutated/applied, counted in
   batch results), drag-reorder registry order, duplicate,
   batch ops, report text/CSV/Markdown, import merge policies
   (0 reject duplicates, 1 skip, 2 replace unlocked, 3 rename),
   AI hooks propose/preview_apply/apply_intent (validated,
   usage-only, output blocked)/teach/explain with counters.
   Undo/redo snapshots are a C-layer envelope
   (LUMEN-DIRDATA-STATE/1: percent-encoded style/preset
   lines + the core LUMEN-DIRDATA/1 profile export),
   decoded into a candidate and validated by the core
   before commit. Profiles are data only: no Director
   inference is run, nothing is persisted to disk, no
   network/DMX output, TX OFF.
   tags: "tag1,tag2". sort_idx: 0 id, 1 name, 2 style, 3 bpm,
   4 intensity, 5 registry order. batch op: delete, add-tag,
   remove-tag, intensity, favorite, prefix-name. teach mode:
   0 accepted, 1 rejected, 2 edited.
   Search bpm bounds: 0 means unbounded.
   All int functions return 1 on success, 0 on failure
   (see lumen_dirdata_last_error). */
typedef struct lumen_dirdata lumen_dirdata;

lumen_dirdata* lumen_dirdata_create(void);
void lumen_dirdata_destroy(lumen_dirdata* handle);

int lumen_dirdata_set_style(lumen_dirdata* handle, const char* id,
                            const char* name,
                            const char* description);
int lumen_dirdata_remove_style(lumen_dirdata* handle, const char* id);
int lumen_dirdata_set_preset(lumen_dirdata* handle, const char* id,
                             const char* name, const char* style_id,
                             int bpm, int intensity, const char* tags,
                             const char* notes);
int lumen_dirdata_remove_preset(lumen_dirdata* handle, const char* id);
int lumen_dirdata_apply_preset(lumen_dirdata* handle,
                               const char* preset_id,
                               const char* new_profile_id,
                               const char* new_profile_name);
int lumen_dirdata_set_profile(lumen_dirdata* handle, const char* id,
                              const char* name, const char* style_id,
                              int bpm, int intensity, const char* tags,
                              const char* notes);
int lumen_dirdata_remove_profile(lumen_dirdata* handle, const char* id);
int lumen_dirdata_preview_profile_codec(lumen_dirdata* handle,
                                        const char* profile_id);
int lumen_dirdata_import_data(lumen_dirdata* handle,
                              const char* encoded);
int lumen_dirdata_import_data_policy(lumen_dirdata* handle,
                                     const char* encoded,
                                     int policy_idx);
int lumen_dirdata_move_profile(lumen_dirdata* handle, const char* id,
                               int new_index);
int lumen_dirdata_duplicate_profile(lumen_dirdata* handle,
                                    const char* id,
                                    const char* new_id,
                                    const char* new_name);
int lumen_dirdata_set_locked(lumen_dirdata* handle, const char* id,
                             int locked);
int lumen_dirdata_set_favorite(lumen_dirdata* handle, const char* id,
                               int favorite);
int lumen_dirdata_batch(lumen_dirdata* handle, const char* op,
                        const char* ids_csv, const char* value_text,
                        int value_int);
int lumen_dirdata_report(lumen_dirdata* handle, int format_idx);
int lumen_dirdata_preview_apply(lumen_dirdata* handle, const char* id);
int lumen_dirdata_apply_intent(lumen_dirdata* handle, const char* id,
                               int day);
int lumen_dirdata_teach(lumen_dirdata* handle, const char* id,
                        int mode);
int lumen_dirdata_preview_situation(lumen_dirdata* handle,
                                    const char* style_id,
                                    int target_bpm,
                                    int min_intensity);
int lumen_dirdata_search(lumen_dirdata* handle, const char* text,
                         const char* style_id, const char* tag,
                         int min_bpm, int max_bpm, int sort_idx,
                         int descending);
int lumen_dirdata_search_filters(lumen_dirdata* handle,
                                 const char* text,
                                 const char* style_id,
                                 const char* tag, int min_bpm,
                                 int max_bpm, int sort_idx,
                                 int descending, int favorites_only,
                                 int locked_only);
int lumen_dirdata_state_json(const lumen_dirdata* handle, char* out,
                             int cap);
int lumen_dirdata_encode(const lumen_dirdata* handle, char* out, int cap);
int lumen_dirdata_decode(lumen_dirdata* handle, const char* data);
const char* lumen_dirdata_last_error(const lumen_dirdata* handle);
#ifdef __cplusplus
}
#endif

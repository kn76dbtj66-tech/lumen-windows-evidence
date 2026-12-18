#pragma once
/* Stable C ABI over lumen::paldata for the QML/Python Paldata bridge
   (Nova UI-core, S11.91). Stateful handle seeded with labelled demo
   palettes; every intent is validated by the core Registry /
   validate() before it lands. Palettes are model data only: nothing
   here drives fixtures or enables physical output (TX OFF).
   Mutating calls return 1 on success, 0 on a core-rejected intent
   (see lumen_paldata_last_error).
   stops_csv format: "pos:#RRGGBB,pos:#RRGGBBAA,..." with pos in
   0..10000, first 0 and last 10000, strictly increasing (core rule).
   Profile codes: interpolation 0 linear / 1 step, color space
   0 sRGB / 1 linear. Sort codes: 0 id, 1 name, 2 stop count. */
#ifdef __cplusplus
extern "C" {
#endif
/* Demo: palettes, presets, stops, search hits, tag hits, exported bytes, codec ok. */
int lumen_paldata_demo(double* out, int capacity);

typedef struct lumen_paldata lumen_paldata;

lumen_paldata* lumen_paldata_create(void);
void lumen_paldata_destroy(lumen_paldata* handle);

int lumen_paldata_add_palette(lumen_paldata* handle, const char* id,
                              const char* name, const char* tags_csv,
                              const char* stops_csv, int interpolation,
                              int color_space, int cyclic);
int lumen_paldata_replace_palette(lumen_paldata* handle, const char* id,
                                  const char* name, const char* tags_csv,
                                  const char* stops_csv, int interpolation,
                                  int color_space, int cyclic);
int lumen_paldata_remove_palette(lumen_paldata* handle, const char* id);
int lumen_paldata_instantiate_preset(lumen_paldata* handle,
                                     const char* preset_key,
                                     const char* new_id);
/* Core codec import (LUMEN-PALDATA/1), atomic in the Registry. */
int lumen_paldata_import_data(lumen_paldata* handle, const char* data);
/* View-only query (not a document change). tags_csv: all must match. */
int lumen_paldata_search(lumen_paldata* handle, const char* text,
                         const char* tags_csv, int sort_idx,
                         int descending);

/* JSON state for the panel (filtered palettes + presets + counts). */
int lumen_paldata_state_json(const lumen_paldata* handle, char* out,
                             int cap);
/* Core codec snapshot of the registry (undo/redo in the bridge). */
int lumen_paldata_encode(const lumen_paldata* handle, char* out, int cap);
int lumen_paldata_decode(lumen_paldata* handle, const char* data);
/* Depth (S11.91, append-only): locked/favorite/note, registry move,
   rename/duplicate, user templates, batch, report, import policies,
   favorites/locked search filters, saved searches, AI palette
   propose/preview/apply/teach. Sort codes add 3 registry, 4 favorite.
   Import policies: 0 reject, 1 skip, 2 replace-unlocked, 3 rename.
   Snapshot encode = LUMEN-PALDATA-SNAPSHOT/2 (palettes/templates/
   teach/saved); legacy registry codec /1 and /2 still decode. */
int lumen_paldata_set_locked(lumen_paldata* handle, const char* id, int value);
int lumen_paldata_set_favorite(lumen_paldata* handle, const char* id, int value);
int lumen_paldata_set_note(lumen_paldata* handle, const char* id, const char* note);
int lumen_paldata_move_palette(lumen_paldata* handle, const char* id, int new_index);
int lumen_paldata_rename_palette(lumen_paldata* handle, const char* id, const char* new_id);
int lumen_paldata_duplicate_palette(lumen_paldata* handle, const char* id, const char* new_id);
int lumen_paldata_add_template(lumen_paldata* handle, const char* name, const char* palette_id);
int lumen_paldata_instantiate_template(lumen_paldata* handle, const char* name, const char* new_id);
int lumen_paldata_remove_template(lumen_paldata* handle, const char* name);
int lumen_paldata_rename_template(lumen_paldata* handle, const char* name, const char* new_name);
int lumen_paldata_batch(lumen_paldata* handle, const char* op, const char* ids_csv, const char* value_text, int value_int);
int lumen_paldata_report(lumen_paldata* handle, int format_idx);
int lumen_paldata_import_policy(lumen_paldata* handle, const char* data, int policy_idx);
int lumen_paldata_search_filters(lumen_paldata* handle, const char* text, const char* tags_csv, int sort_idx, int descending, int favorites_only, int locked_only);
int lumen_paldata_save_search(lumen_paldata* handle, const char* name);
int lumen_paldata_apply_saved_search(lumen_paldata* handle, const char* name);
int lumen_paldata_delete_saved_search(lumen_paldata* handle, const char* name);
int lumen_paldata_propose(lumen_paldata* handle, const char* mood, const char* tags_csv, int stop_count, int cyclic, int interpolation);
int lumen_paldata_preview_proposal(lumen_paldata* handle, const char* palette_id);
int lumen_paldata_apply_proposal(lumen_paldata* handle, const char* palette_id);
int lumen_paldata_teach(lumen_paldata* handle, int mode);
/* Registry codec export (LUMEN-PALDATA/2) for clipboard/import. */
int lumen_paldata_export_data(const lumen_paldata* handle, char* out, int cap);
const char* lumen_paldata_last_error(const lumen_paldata* handle);
#ifdef __cplusplus
}
#endif

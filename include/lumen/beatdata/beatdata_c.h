#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo: profiles, presets, grids, bpm, duration_s, encoded bytes, codec ok. */
int lumen_beatdata_demo(double* out, int capacity);

/* Stable C ABI over lumen::beatdata for the QML/Python Beatdata
   bridge (S22.91 UI-core). Stateful handle: the working Catalog
   (track profiles with beat grids, grid presets) stays in the
   core; every mutation is validated by the core (grid bpm
   (0,1000], beats/bar 1..32, confidence 0..1, markers nonnegative
   strictly increasing and within duration, unique grid ids and
   tags per profile, preset values/tags) on a candidate first, so
   failed edits leave the previous state untouched. set_profile
   adds or updates metadata preserving existing grids; set_grid
   adds/updates one grid inside a profile; set_preset adds or
   replaces (catalog rebuilt through core add_preset/upsert);
   apply_preset is the core Catalog::apply_preset. Profile
   import/export uses the core LUMEN_BEATDATA/1 profile codec.
   The whole-state snapshot (undo/redo) is a C-layer envelope
   (LUMEN_BEATDATA_STATE/1) embedding core-encoded profiles plus
   preset records, decoded atomically into a candidate Catalog
   through core validation before swap. Search (text/tag/duration
   range/bpm range/sort) is the core Catalog::search.
   Model only: beat grids are registry data, no audio is analysed
   or played, nothing leaves the machine, TX OFF.
   sort_idx: 0 id, 1 title, 2 artist, 3 duration, 4 bpm,
   5 registry, 6 favorite. Depth (S22.91): locked/favorite/
   note/tags, registry move, duplicate/rename, counted batch,
   report, import merge policies, saved searches, user
   template (preset from grid) and AI profile hooks
   (propose/preview/apply validated undoable/teach/explain;
   registry data only). Whole-state snapshot is now the core
   LUMEN_BEATDATA/2 catalog codec (meta+order+presets+safety
   row noAudioDevice/txOff true); legacy STATE/1 snapshots
   still decode. request_output(1) is always refused by the
   interlock: no audio device/file, no playback, TX OFF.
   min_ms/max_ms: -1 = unbounded. min_bpm/max_bpm: -1 = unbounded.
   tags_csv/markers_csv: comma-separated.
   All int functions return 1 on success, 0 on failure (see
   lumen_beatdata_last_error). */
typedef struct lumen_beatdata lumen_beatdata;

lumen_beatdata* lumen_beatdata_create(void);
void lumen_beatdata_destroy(lumen_beatdata* handle);

int lumen_beatdata_set_profile(lumen_beatdata* handle, const char* id,
                               const char* title, const char* artist,
                               long long duration_ms, const char* tags_csv,
                               const char* notes);
int lumen_beatdata_remove_profile(lumen_beatdata* handle, const char* id);
int lumen_beatdata_set_grid(lumen_beatdata* handle, const char* profile_id,
                            const char* grid_id, double bpm,
                            int beats_per_bar, long long offset_ms,
                            double confidence, const char* markers_csv);
int lumen_beatdata_remove_grid(lumen_beatdata* handle,
                               const char* profile_id, const char* grid_id);
int lumen_beatdata_set_preset(lumen_beatdata* handle, const char* id,
                              const char* name, double bpm,
                              int beats_per_bar, long long offset_ms,
                              double confidence, const char* tags_csv);
int lumen_beatdata_remove_preset(lumen_beatdata* handle, const char* id);
int lumen_beatdata_apply_preset(lumen_beatdata* handle,
                                const char* profile_id,
                                const char* preset_id, const char* grid_id);
int lumen_beatdata_import_profile(lumen_beatdata* handle,
                                  const char* encoded);
int lumen_beatdata_search(lumen_beatdata* handle, const char* text,
                          const char* tag, long long min_ms,
                          long long max_ms, double min_bpm, double max_bpm,
                          int sort_idx, int descending);
int lumen_beatdata_state_json(const lumen_beatdata* handle, char* out,
                              int cap);
int lumen_beatdata_encode(const lumen_beatdata* handle, char* out, int cap);
int lumen_beatdata_decode(lumen_beatdata* handle, const char* data);
const char* lumen_beatdata_last_error(const lumen_beatdata* handle);
int lumen_beatdata_request_output(lumen_beatdata* handle, int enabled);
int lumen_beatdata_set_locked(lumen_beatdata* handle, const char* id, int value);
int lumen_beatdata_set_favorite(lumen_beatdata* handle, const char* id, int value);
int lumen_beatdata_set_note(lumen_beatdata* handle, const char* id, const char* note);
int lumen_beatdata_set_tags(lumen_beatdata* handle, const char* id, const char* tags_csv);
int lumen_beatdata_move_profile(lumen_beatdata* handle, const char* id, int new_index);
int lumen_beatdata_rename_profile(lumen_beatdata* handle, const char* id, const char* new_id);
int lumen_beatdata_duplicate_profile(lumen_beatdata* handle, const char* id, const char* new_id);
int lumen_beatdata_set_preset_locked(lumen_beatdata* handle, const char* id, int value);
int lumen_beatdata_set_preset_favorite(lumen_beatdata* handle, const char* id, int value);
int lumen_beatdata_set_preset_note(lumen_beatdata* handle, const char* id, const char* note);
int lumen_beatdata_move_preset(lumen_beatdata* handle, const char* id, int new_index);
int lumen_beatdata_rename_preset(lumen_beatdata* handle, const char* id, const char* new_name);
int lumen_beatdata_duplicate_preset(lumen_beatdata* handle, const char* id, const char* new_id);
int lumen_beatdata_add_preset_from_grid(lumen_beatdata* handle, const char* preset_id, const char* name, const char* profile_id, const char* grid_id);
int lumen_beatdata_batch(lumen_beatdata* handle, const char* op, const char* ids_csv, const char* value_text, int value_int);
int lumen_beatdata_report(lumen_beatdata* handle, int format_idx);
int lumen_beatdata_import_policy(lumen_beatdata* handle, const char* data, int policy_idx);
int lumen_beatdata_search_filters(lumen_beatdata* handle, const char* text, const char* tag, long long min_ms, long long max_ms, double min_bpm, double max_bpm, int sort_idx, int descending, const char* tags_any_csv, int favorites_only, int locked_only);
int lumen_beatdata_save_search(lumen_beatdata* handle, const char* name);
int lumen_beatdata_apply_saved_search(lumen_beatdata* handle, const char* name);
int lumen_beatdata_delete_saved_search(lumen_beatdata* handle, const char* name);
int lumen_beatdata_propose(lumen_beatdata* handle, const char* purpose, const char* tags_csv, int favorite);
int lumen_beatdata_preview_proposal(lumen_beatdata* handle, const char* profile_id);
int lumen_beatdata_apply_proposal(lumen_beatdata* handle, const char* profile_id);
int lumen_beatdata_teach(lumen_beatdata* handle, int mode);
int lumen_beatdata_export_data(const lumen_beatdata* handle, char* out, int cap);
#ifdef __cplusplus
}
#endif

#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo: profiles, presets, captures, sample rate, channels, encoded bytes, codec ok. */
int lumen_auddata_demo(double* out, int capacity);

/* Stable C ABI over lumen::auddata for the QML/Python Auddata
   bridge (S21.91 UI-core). Stateful handle: the working Library
   (audio device profiles, profile presets, capture entries) stays
   in the core; every mutation goes through the core Library rules
   (profile validation: rate 8000..384000, channels 1..64, buffer
   16..65536, format; duplicate ids refused; a profile used by a
   capture cannot be removed; a capture needs an existing profile;
   tags normalized by the core) and failed edits leave the
   previous state untouched. set_* adds when the id is new and
   updates when it exists. Preset apply instantiates a profile
   through the core. Capture search (text/profile/duration range/
   required tags/sort) is the core Library::search. Library
   import/export and the undo/redo snapshot use the core
   LUMEN_AUDDATA codec, decoded atomically before swap.
   Model only: profiles/captures are registry data, no audio
   device is opened, nothing is recorded or played, TX OFF.
   format_idx: 0 s16, 1 s24, 2 s32, 3 f32.
   sort_idx: 0 id, 1 title, 2 duration_ms, 3 profile_id,
   4 registry, 5 favorite. Depth (S21.91): locked/favorite/
   note/tags, registry move, duplicate/rename, counted batch,
   report, import merge policies, saved searches, user
   template (preset from profile) and AI profile hooks
   (propose/preview/apply validated undoable/teach/explain;
   registry data only). Whole-state snapshot is now the core
   LUMEN_AUDDATA/2 catalog codec (meta+order+safety row
   noAudioDevice/txOff true); v1 library codec still decodes.
   request_output(1) is always refused by the interlock: no
   audio device opened, nothing recorded/played, TX OFF.
   profile sort_idx: 0 id, 1 name, 2 rate, 3 channels,
   4 buffer, 5 registry, 6 favorite.
   min_ms/max_ms: -1 = unbounded. tags_csv: comma-separated.
   All int functions return 1 on success, 0 on failure (see
   lumen_auddata_last_error). */
typedef struct lumen_auddata lumen_auddata;

lumen_auddata* lumen_auddata_create(void);
void lumen_auddata_destroy(lumen_auddata* handle);

int lumen_auddata_set_profile(lumen_auddata* handle, const char* id,
                              const char* name, const char* device_id,
                              int sample_rate_hz, int channels,
                              int buffer_frames, int format_idx);
int lumen_auddata_remove_profile(lumen_auddata* handle, const char* id);
/* Preset template profile fields (its own id/name/device inside). */
int lumen_auddata_set_preset(lumen_auddata* handle, const char* id,
                             const char* name,
                             const char* template_id,
                             const char* template_name,
                             const char* template_device_id,
                             int sample_rate_hz, int channels,
                             int buffer_frames, int format_idx);
int lumen_auddata_remove_preset(lumen_auddata* handle, const char* id);
/* Instantiate a profile from a preset through the core. */
int lumen_auddata_apply_preset(lumen_auddata* handle, const char* preset_id,
                               const char* profile_id,
                               const char* profile_name,
                               const char* device_id);
int lumen_auddata_set_capture(lumen_auddata* handle, const char* id,
                              const char* title, const char* profile_id,
                              long long duration_ms, const char* notes,
                              const char* tags_csv);
int lumen_auddata_remove_capture(lumen_auddata* handle, const char* id);
/* Core Library import (LUMEN_AUDDATA codec), atomic decode before swap. */
int lumen_auddata_import_library(lumen_auddata* handle, const char* encoded);
int lumen_auddata_search(lumen_auddata* handle, const char* text,
                         const char* profile_id,
                         long long min_ms, long long max_ms,
                         const char* tags_csv, int sort_idx,
                         int descending);
int lumen_auddata_state_json(const lumen_auddata* handle, char* out, int cap);
int lumen_auddata_encode(const lumen_auddata* handle, char* out, int cap);
int lumen_auddata_decode(lumen_auddata* handle, const char* data);
const char* lumen_auddata_last_error(const lumen_auddata* handle);
int lumen_auddata_request_output(lumen_auddata* handle, int enabled);
int lumen_auddata_set_locked(lumen_auddata* handle, const char* id, int value);
int lumen_auddata_set_favorite(lumen_auddata* handle, const char* id, int value);
int lumen_auddata_set_note(lumen_auddata* handle, const char* id, const char* note);
int lumen_auddata_set_tags(lumen_auddata* handle, const char* id, const char* tags_csv);
int lumen_auddata_move_profile(lumen_auddata* handle, const char* id, int new_index);
int lumen_auddata_rename_profile(lumen_auddata* handle, const char* id, const char* new_id);
int lumen_auddata_duplicate_profile(lumen_auddata* handle, const char* id, const char* new_id);
int lumen_auddata_set_preset_locked(lumen_auddata* handle, const char* id, int value);
int lumen_auddata_set_preset_favorite(lumen_auddata* handle, const char* id, int value);
int lumen_auddata_set_preset_note(lumen_auddata* handle, const char* id, const char* note);
int lumen_auddata_move_preset(lumen_auddata* handle, const char* id, int new_index);
int lumen_auddata_rename_preset(lumen_auddata* handle, const char* id, const char* new_name);
int lumen_auddata_duplicate_preset(lumen_auddata* handle, const char* id, const char* new_id);
int lumen_auddata_add_preset_from_profile(lumen_auddata* handle, const char* preset_id, const char* name, const char* profile_id);
int lumen_auddata_set_capture_locked(lumen_auddata* handle, const char* id, int value);
int lumen_auddata_set_capture_favorite(lumen_auddata* handle, const char* id, int value);
int lumen_auddata_move_capture(lumen_auddata* handle, const char* id, int new_index);
int lumen_auddata_rename_capture(lumen_auddata* handle, const char* id, const char* new_id);
int lumen_auddata_duplicate_capture(lumen_auddata* handle, const char* id, const char* new_id);
int lumen_auddata_batch(lumen_auddata* handle, const char* op, const char* ids_csv, const char* value_text, int value_int);
int lumen_auddata_report(lumen_auddata* handle, int format_idx);
int lumen_auddata_import_policy(lumen_auddata* handle, const char* data, int policy_idx);
int lumen_auddata_search_profiles(lumen_auddata* handle, const char* text, const char* tag, int min_rate, int max_rate, int min_channels, int sort_idx, int descending, const char* tags_any_csv, int favorites_only, int locked_only);
int lumen_auddata_search_capture_filters(lumen_auddata* handle, const char* text, const char* profile_id, long long min_ms, long long max_ms, const char* tags_csv, int sort_idx, int descending, const char* tags_any_csv, int favorites_only, int locked_only);
int lumen_auddata_save_search(lumen_auddata* handle, const char* name);
int lumen_auddata_apply_saved_search(lumen_auddata* handle, const char* name);
int lumen_auddata_delete_saved_search(lumen_auddata* handle, const char* name);
int lumen_auddata_propose(lumen_auddata* handle, const char* purpose, const char* tags_csv, int favorite);
int lumen_auddata_preview_proposal(lumen_auddata* handle, const char* profile_id);
int lumen_auddata_apply_proposal(lumen_auddata* handle, const char* profile_id);
int lumen_auddata_teach(lumen_auddata* handle, int mode);
int lumen_auddata_export_data(const lumen_auddata* handle, char* out, int cap);
#ifdef __cplusplus
}
#endif

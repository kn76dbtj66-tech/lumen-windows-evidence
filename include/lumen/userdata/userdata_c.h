#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo: profiles, templates, sessions, search hits, preferences, encoded bytes, codec ok. */
int lumen_userdata_demo(double* out, int capacity);

/* Stable C ABI over lumen::userdata for the QML/Python
   Userdata bridge (S27.91 UI-core). Stateful handle: the
   working Store (user profiles + profile templates +
   sessions) stays in the core; every mutation goes through
   the core put_/erase_/apply_ functions, which validate
   ids/names/locale/theme, unique non-empty tags, preference
   keys (credential-like keys such as password/token/secret
   are refused by the core, so no credential is ever stored),
   session -> profile references and ISO timestamps
   (shape, ranges, last_seen >= started). Removing a profile
   referenced by sessions is refused with the session ids
   named. Search is core Store::search (text/locale/tag,
   sort id/display_name/locale). The profile codec preview
   is core encode_profile + decode_profile round-trip,
   computed only. Import/export and the undo/redo snapshot
   are the core LUMEN-USERDATA-1 codec (import is atomic in
   the core). Sessions are data records only: no login or
   authentication is performed, nothing is persisted to
   disk, no network/DMX output, TX OFF.
   tags: "tag1,tag2". preferences: "key=value;key2=value2".
   sort_idx: 0 id, 1 display_name, 2 locale.
   All int functions return 1 on success, 0 on failure
   (see lumen_userdata_last_error). */
typedef struct lumen_userdata lumen_userdata;

lumen_userdata* lumen_userdata_create(void);
void lumen_userdata_destroy(lumen_userdata* handle);

int lumen_userdata_set_profile(lumen_userdata* handle, const char* id,
                               const char* display_name,
                               const char* locale, const char* theme,
                               const char* tags,
                               const char* preferences);
int lumen_userdata_remove_profile(lumen_userdata* handle, const char* id);
int lumen_userdata_set_template(lumen_userdata* handle, const char* id,
                                const char* name, const char* locale,
                                const char* theme, const char* tags,
                                const char* preferences);
int lumen_userdata_remove_template(lumen_userdata* handle, const char* id);
int lumen_userdata_apply_template(lumen_userdata* handle,
                                  const char* profile_id,
                                  const char* template_id);
int lumen_userdata_set_session(lumen_userdata* handle, const char* id,
                               const char* profile_id,
                               const char* started_at,
                               const char* last_seen_at);
int lumen_userdata_remove_session(lumen_userdata* handle, const char* id);
int lumen_userdata_preview_profile_codec(lumen_userdata* handle,
                                         const char* profile_id);
int lumen_userdata_import_data(lumen_userdata* handle,
                               const char* encoded);
int lumen_userdata_search(lumen_userdata* handle, const char* text,
                          const char* locale, const char* tag,
                          int sort_idx, int descending);
int lumen_userdata_state_json(const lumen_userdata* handle, char* out,
                              int cap);
int lumen_userdata_encode(const lumen_userdata* handle, char* out, int cap);
int lumen_userdata_decode(lumen_userdata* handle, const char* data);
const char* lumen_userdata_last_error(const lumen_userdata* handle);
/* Depth append (S27.91): locked/favorite/note, registry move,
   rename (session refs follow), duplicate (sessions not copied),
   batch counted, report text/CSV/Markdown, import merge policies
   (0 reject, 1 skip, 2 replace-unlocked, 3 rename-incoming),
   search filters (favorites/locked/has-sessions; sort 0 id,
   1 name, 2 locale, 3 registry, 4 favorite, 5 theme), user
   templates from profile/rename/instantiate, saved searches,
   AI propose/preview/apply/teach (validated undoable intent at
   bridge; no login, no credential, no session created by AI,
   output blocked, TX OFF). Codec /2 meta+order, /1 decodes. */
int lumen_userdata_set_locked(lumen_userdata* handle, const char* id, int value);
int lumen_userdata_set_favorite(lumen_userdata* handle, const char* id, int value);
int lumen_userdata_set_note(lumen_userdata* handle, const char* id, const char* note);
int lumen_userdata_move_profile(lumen_userdata* handle, const char* id, int new_index);
int lumen_userdata_rename_profile(lumen_userdata* handle, const char* id, const char* new_id);
int lumen_userdata_duplicate_profile(lumen_userdata* handle, const char* id, const char* new_id);
int lumen_userdata_batch(lumen_userdata* handle, const char* op, const char* ids,
                         const char* value_text, int value_int);
int lumen_userdata_report(lumen_userdata* handle, int format_idx);
int lumen_userdata_import_policy(lumen_userdata* handle, const char* encoded, int policy_idx);
int lumen_userdata_search_filters(lumen_userdata* handle, const char* text,
                                  const char* locale, const char* tag,
                                  int sort_idx, int descending,
                                  int favorites_only, int locked_only,
                                  int has_sessions_only);
int lumen_userdata_add_template_from_profile(lumen_userdata* handle,
                                             const char* template_id,
                                             const char* name,
                                             const char* profile_id);
int lumen_userdata_rename_template(lumen_userdata* handle, const char* template_id,
                                   const char* new_name);
int lumen_userdata_instantiate_template(lumen_userdata* handle,
                                        const char* template_id,
                                        const char* profile_id,
                                        const char* display_name);
int lumen_userdata_save_search(lumen_userdata* handle, const char* name);
int lumen_userdata_apply_saved_search(lumen_userdata* handle, const char* name);
int lumen_userdata_delete_saved_search(lumen_userdata* handle, const char* name);
int lumen_userdata_propose(lumen_userdata* handle, const char* purpose,
                           const char* tags, int favorite, const char* locale);
int lumen_userdata_preview_proposal(lumen_userdata* handle, const char* profile_id);
int lumen_userdata_apply_proposal(lumen_userdata* handle, const char* profile_id);
int lumen_userdata_teach(lumen_userdata* handle, int mode);
int lumen_userdata_export_data(const lumen_userdata* handle, char* out, int cap);
#ifdef __cplusplus
}
#endif

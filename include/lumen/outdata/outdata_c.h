#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo: universes, profiles, presets, templates, output enabled, encoded bytes, codec ok. */
int lumen_outdata_demo(double* out, int capacity);

/* Stable C ABI over lumen::outdata for the QML/Python Outdata
   bridge (S25.91 depth). Stateful handle: the working
   Document (universes + output profiles + presets +
   templates) stays in the core; every mutation is applied
   to a candidate and validated by the core validate()
   (ids, universe references, channel names/slots/widths,
   overlaps, preset channel values and ranges) so failed
   edits leave the previous state untouched. Register/
   unregister universe and apply-template are the core
   functions; search is core search_profiles; the slot
   preview is core encode_profile + decode_profile
   round-trip, computed only, never transmitted.
   Import/export and the undo/redo snapshot are the core
   LUMEN-OUTDATA codec (import is atomic in the core and
   refuses any document whose safety row is not OFF).
   SAFETY: output_enabled is locked OFF in this handle.
   There is no enable path: lumen_outdata_request_output(1)
   is refused by the demo interlock, exports always record
   safety OFF, no DMX/network frame is ever sent, TX OFF.
   byte_order: 0 big-endian, 1 little-endian.
   channels: "name@slot:width;name2@slot:width" (slot 1-based).
   values: "name=value;name2=value2".
   sort_idx: 0 name, 1 id, 2 universe. universe -1 = any
   (search only). All int functions return 1 on success,
   0 on failure (see lumen_outdata_last_error). */
typedef struct lumen_outdata lumen_outdata;

lumen_outdata* lumen_outdata_create(void);
void lumen_outdata_destroy(lumen_outdata* handle);

int lumen_outdata_register_universe(lumen_outdata* handle, int id,
                                    const char* name);
int lumen_outdata_unregister_universe(lumen_outdata* handle, int id);
int lumen_outdata_set_profile(lumen_outdata* handle, const char* id,
                              const char* name, int universe,
                              int byte_order, const char* channels);
int lumen_outdata_remove_profile(lumen_outdata* handle, const char* id);
int lumen_outdata_set_preset(lumen_outdata* handle, const char* id,
                             const char* name, const char* profile_id,
                             const char* values);
int lumen_outdata_remove_preset(lumen_outdata* handle, const char* id);
int lumen_outdata_set_template(lumen_outdata* handle, const char* id,
                               const char* name, int byte_order,
                               const char* channels);
int lumen_outdata_remove_template(lumen_outdata* handle, const char* id);
int lumen_outdata_apply_template(lumen_outdata* handle,
                                 const char* profile_id,
                                 const char* template_id);
int lumen_outdata_preview_values(lumen_outdata* handle,
                                 const char* profile_id,
                                 const char* values);
int lumen_outdata_preview_preset(lumen_outdata* handle,
                                 const char* preset_id);
int lumen_outdata_request_output(lumen_outdata* handle, int enabled);
int lumen_outdata_import_document(lumen_outdata* handle,
                                  const char* encoded);
int lumen_outdata_search(lumen_outdata* handle, const char* text,
                         int universe, int sort_idx, int descending);
int lumen_outdata_state_json(const lumen_outdata* handle, char* out,
                             int cap);
int lumen_outdata_encode(const lumen_outdata* handle, char* out, int cap);
int lumen_outdata_decode(lumen_outdata* handle, const char* data);
const char* lumen_outdata_last_error(const lumen_outdata* handle);

/* Depth (S25.91): locked/favorite/note/tags, registry move,
   duplicate/rename (preset refs follow), counted batch,
   report, import merge policies, user-template ops, saved
   searches, AI propose/preview/apply/teach. AI apply is a
   validated undoable insert of layout data only; output
   stays OFF and lumen_outdata_request_output(1) is refused.
   sort_idx: 0 name 1 id 2 universe 3 registry 4 favorite
   5 channels. policy: 0 reject 1 skip 2 replace-unlocked
   3 rename-incoming. teach mode: 0 accept 1 reject 2 edited. */
int lumen_outdata_set_locked(lumen_outdata* handle, const char* id, int value);
int lumen_outdata_set_favorite(lumen_outdata* handle, const char* id, int value);
int lumen_outdata_set_note(lumen_outdata* handle, const char* id, const char* note);
int lumen_outdata_set_tags(lumen_outdata* handle, const char* id, const char* tags_csv);
int lumen_outdata_move_profile(lumen_outdata* handle, const char* id, int new_index);
int lumen_outdata_rename_profile(lumen_outdata* handle, const char* id, const char* new_id);
int lumen_outdata_duplicate_profile(lumen_outdata* handle, const char* id, const char* new_id);
int lumen_outdata_batch(lumen_outdata* handle, const char* op, const char* ids_csv,
                        const char* value_text, int value_int);
int lumen_outdata_report(lumen_outdata* handle, int format_idx);
int lumen_outdata_import_policy(lumen_outdata* handle, const char* encoded, int policy_idx);
int lumen_outdata_search_filters(lumen_outdata* handle, const char* text, int universe,
                                 const char* tag, int sort_idx, int descending,
                                 int favorites_only, int locked_only);
int lumen_outdata_add_template_from_profile(lumen_outdata* handle, const char* template_id,
                                            const char* name, const char* profile_id);
int lumen_outdata_rename_template(lumen_outdata* handle, const char* template_id,
                                  const char* new_name);
int lumen_outdata_instantiate_template(lumen_outdata* handle, const char* template_id,
                                       const char* profile_id, const char* name,
                                       int universe);
int lumen_outdata_save_search(lumen_outdata* handle, const char* name);
int lumen_outdata_apply_saved_search(lumen_outdata* handle, const char* name);
int lumen_outdata_delete_saved_search(lumen_outdata* handle, const char* name);
int lumen_outdata_propose(lumen_outdata* handle, const char* purpose,
                          const char* tags_csv, int favorite, int universe);
int lumen_outdata_preview_proposal(lumen_outdata* handle, const char* profile_id);
int lumen_outdata_apply_proposal(lumen_outdata* handle, const char* profile_id);
int lumen_outdata_teach(lumen_outdata* handle, int mode);
int lumen_outdata_export_data(const lumen_outdata* handle, char* out, int cap);
#ifdef __cplusplus
}
#endif

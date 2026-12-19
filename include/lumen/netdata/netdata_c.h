#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo: nodes, templates, universes, search hits, listen-only, encoded bytes, codec ok. */
int lumen_netdata_demo(double* out, int capacity);

/* Stable C ABI over lumen::netdata for the QML/Python Netdata
   bridge (S24.91 depth; panel CP378). Stateful handle: the working
   Registry (profile name + network nodes + node templates)
   stays in the core; every mutation is validated by the core
   (non-empty id/name/protocol, non-empty tags and attribute
   keys, tags deduplicated/sorted by the core) and failed
   edits leave the previous state untouched. Search
   (text/protocol/universe/required-tags-all/sort) is the core
   Registry::search. Import/export and the undo/redo snapshot
   are the core JSON profile codec (schema 1, import_json is
   atomic in the core). Apply-template instantiates a node
   from a template in the core (same node id = upsert/update,
   the core has no duplicate refusal and no template erase).
   Model only, listen-only by construction: nodes are registry
   data, no socket is opened, nothing is discovered/resolved
   or sent, output blocked, TX OFF. Codec schema 2 carries
   locked/favorite/note + registry order and listenOnly/txOff
   true (schema 1 still decodes; a payload claiming transmit
   is refused). lumen_netdata_request_output(1) is refused by
   the interlock. Depth: locked/favorite/note/tags, registry
   move, duplicate/rename, counted batch, report, import
   merge policies, user-template ops, saved searches, AI
   propose/preview/apply validated undoable/teach/explain
   (registry data only, endpoint empty, output blocked).
   sort_idx: 0 id 1 name 2 protocol 3 endpoint 4 universe
   5 registry 6 favorite. policy: 0 reject 1 skip
   2 replace-unlocked 3 rename-incoming. teach: 0 accept
   1 reject 2 edited.
   universe: -1 = any (search) / must be 0..65535 (set).
   sort_idx: 0 id, 1 name, 2 protocol, 3 endpoint, 4 universe.
   tags_csv: comma-separated. attrs: "key=value;key2=value2".
   All int functions return 1 on success, 0 on failure (see
   lumen_netdata_last_error). */
typedef struct lumen_netdata lumen_netdata;

lumen_netdata* lumen_netdata_create(void);
void lumen_netdata_destroy(lumen_netdata* handle);

int lumen_netdata_rename_profile(lumen_netdata* handle, const char* name);
int lumen_netdata_set_node(lumen_netdata* handle, const char* id,
                           const char* name, const char* protocol,
                           const char* endpoint, int universe,
                           const char* tags_csv, const char* attrs);
int lumen_netdata_remove_node(lumen_netdata* handle, const char* id);
int lumen_netdata_set_template(lumen_netdata* handle, const char* id,
                               const char* name, const char* protocol,
                               const char* endpoint, int universe,
                               const char* tags_csv, const char* attrs);
int lumen_netdata_install_builtins(lumen_netdata* handle);
int lumen_netdata_apply_template(lumen_netdata* handle,
                                 const char* template_id,
                                 const char* node_id, const char* name,
                                 const char* endpoint);
int lumen_netdata_import_json(lumen_netdata* handle, const char* encoded);
int lumen_netdata_search(lumen_netdata* handle, const char* text,
                         const char* protocol, int universe,
                         const char* tags_csv, int sort_idx,
                         int descending);
int lumen_netdata_state_json(const lumen_netdata* handle, char* out, int cap);
int lumen_netdata_encode(const lumen_netdata* handle, char* out, int cap);
int lumen_netdata_decode(lumen_netdata* handle, const char* data);
const char* lumen_netdata_last_error(const lumen_netdata* handle);
int lumen_netdata_request_output(lumen_netdata* handle, int enabled);
int lumen_netdata_set_locked(lumen_netdata* handle, const char* id, int value);
int lumen_netdata_set_favorite(lumen_netdata* handle, const char* id, int value);
int lumen_netdata_set_note(lumen_netdata* handle, const char* id, const char* note);
int lumen_netdata_set_tags(lumen_netdata* handle, const char* id, const char* tags_csv);
int lumen_netdata_move_node(lumen_netdata* handle, const char* id, int new_index);
int lumen_netdata_rename_node(lumen_netdata* handle, const char* id, const char* new_id);
int lumen_netdata_duplicate_node(lumen_netdata* handle, const char* id, const char* new_id);
int lumen_netdata_remove_template(lumen_netdata* handle, const char* id);
int lumen_netdata_rename_template(lumen_netdata* handle, const char* id, const char* new_name);
int lumen_netdata_add_template_from_node(lumen_netdata* handle, const char* template_id, const char* name, const char* node_id);
int lumen_netdata_batch(lumen_netdata* handle, const char* op, const char* ids_csv, const char* value_text, int value_int);
int lumen_netdata_report(lumen_netdata* handle, int format_idx);
int lumen_netdata_import_policy(lumen_netdata* handle, const char* encoded, int policy_idx);
int lumen_netdata_search_filters(lumen_netdata* handle, const char* text, const char* protocol, int universe, const char* tags_csv, int sort_idx, int descending, int favorites_only, int locked_only);
int lumen_netdata_save_search(lumen_netdata* handle, const char* name);
int lumen_netdata_apply_saved_search(lumen_netdata* handle, const char* name);
int lumen_netdata_delete_saved_search(lumen_netdata* handle, const char* name);
int lumen_netdata_propose(lumen_netdata* handle, const char* purpose, const char* tags_csv, int favorite, int universe);
int lumen_netdata_preview_proposal(lumen_netdata* handle, const char* node_id);
int lumen_netdata_apply_proposal(lumen_netdata* handle, const char* node_id);
int lumen_netdata_teach(lumen_netdata* handle, int mode);
int lumen_netdata_export_data(const lumen_netdata* handle, char* out, int cap);
#ifdef __cplusplus
}
#endif

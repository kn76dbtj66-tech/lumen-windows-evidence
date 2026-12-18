#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo model values: examples, search matches, batch changed, batch missing,
   templates, encoded bytes, codec ok. Synthetic data only, no physical output. */
int lumen_teachdata_demo(double* out, int capacity);

/* Stable C ABI over lumen::teachdata for the QML/Python
   Teachdata bridge (S29.91 UI-core). Stateful handle: the
   working Registry (teach examples + synthetic factory
   templates) stays in the core; add/update is validated by
   the core taxonomy (validateExample, issues named in the
   error), search/filter/sort, batch ops, report
   (text/CSV/Markdown), template instantiation, Teach
   feedback counters and the AI intent preview
   (proposeApply/proposeForSituation, physical output
   blocked) are core operations. Composite edits and
   import/decode run on a candidate Registry copy and are
   committed atomically only when the core accepts
   everything; locked examples refuse mutation/removal/
   batch (core), unlocking is always allowed. Import
   (core merge policies skip/replace/rename, all-or-nothing
   parse) and decode additionally refuse any builtin that
   is not an exact synthetic factory template, so imported
   data cannot forge builtin provenance. Undo/redo are
   C-layer Registry snapshots (cap 64), so a composite
   edit is one undo step and Teach counters survive undo
   (the core codec alone would clear them). Examples are
   data only: no Director inference is run, no external
   dataset source exists, nothing is persisted to disk,
   no network/DMX output, TX OFF.
   tags/palette/ids: comma-separated. situation/feedback/
   source: core names ("" = any in search). sort_idx:
   0 registry, 1 name, 2 situation, 3 rating, 4 energy,
   5 updated, 6 usage. teach mode: 0 accepted, 1 rejected,
   2 edited. batch op: favorite, unfavorite, add-tag,
   remove-tag, move-session, rating, prefix-name, delete
   (value_text for tag/session/prefix, value_int rating).
   report format: 0 text, 1 csv, 2 markdown.
   import policy: 0 skip, 1 replace, 2 rename.
   All int functions return 1 on success, 0 on failure
   (see lumen_teachdata_last_error). */
typedef struct lumen_teachdata lumen_teachdata;

lumen_teachdata* lumen_teachdata_create(void);
void lumen_teachdata_destroy(lumen_teachdata* handle);

int lumen_teachdata_search(lumen_teachdata* handle, const char* text,
                           const char* tag, const char* session,
                           const char* situation, const char* feedback,
                           int favorites_only, int templates_only,
                           int builtin_only, int min_rating,
                           double min_energy, double max_energy,
                           int sort_idx, int descending);
int lumen_teachdata_set_example(lumen_teachdata* handle, const char* id,
                                const char* name, const char* session,
                                const char* description,
                                const char* situation, const char* tags,
                                const char* palette, double energy,
                                double intensity, double movement,
                                double confidence, int tempo_bpm,
                                int rating, const char* feedback,
                                const char* feedback_note,
                                const char* source, int favorite,
                                int is_template);
int lumen_teachdata_remove_example(lumen_teachdata* handle, const char* id);
/* Drag reorder: core Registry::move to a registry index (undoable
   via the candidate commit); locked/missing/out-of-range refused. */
int lumen_teachdata_move_example(lumen_teachdata* handle, const char* id,
                                 int new_index);
int lumen_teachdata_duplicate_example(lumen_teachdata* handle,
                                      const char* id, const char* new_id);
int lumen_teachdata_set_locked(lumen_teachdata* handle, const char* id,
                               int value);
int lumen_teachdata_set_favorite(lumen_teachdata* handle, const char* id,
                                 int value);
int lumen_teachdata_load_templates(lumen_teachdata* handle);
int lumen_teachdata_instantiate_template(lumen_teachdata* handle,
                                         const char* template_id,
                                         const char* new_id,
                                         const char* name, int day);
int lumen_teachdata_record_use(lumen_teachdata* handle, const char* id,
                               int day);
int lumen_teachdata_teach(lumen_teachdata* handle, const char* id, int mode);
int lumen_teachdata_preview_example(lumen_teachdata* handle, const char* id);
/* AI apply hook: validated undoable intent (core applyIntent records
   usage only); rejected/locked/missing/bad day refused, physical
   output stays blocked. Preview is refreshed on the applied example. */
int lumen_teachdata_apply_intent(lumen_teachdata* handle, const char* id,
                                 int day);
int lumen_teachdata_preview_situation(lumen_teachdata* handle,
                                      const char* situation, int min_rating);
int lumen_teachdata_batch(lumen_teachdata* handle, const char* op,
                          const char* ids, const char* value_text,
                          int value_int);
int lumen_teachdata_report(lumen_teachdata* handle, int format_idx);
int lumen_teachdata_import_data(lumen_teachdata* handle, const char* encoded,
                                int policy_idx);
int lumen_teachdata_undo(lumen_teachdata* handle);
int lumen_teachdata_redo(lumen_teachdata* handle);
int lumen_teachdata_state_json(const lumen_teachdata* handle, char* out,
                               int cap);
int lumen_teachdata_encode(const lumen_teachdata* handle, char* out, int cap);
int lumen_teachdata_decode(lumen_teachdata* handle, const char* data);
const char* lumen_teachdata_last_error(const lumen_teachdata* handle);
#ifdef __cplusplus
}
#endif

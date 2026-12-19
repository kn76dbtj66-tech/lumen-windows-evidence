#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo: lists, cues, presets, templates, search hits, exported bytes, codec ok. */
int lumen_cuedata_demo(double* out, int capacity);

/* Stable C ABI over lumen::cuedata for the QML/Python Cuedata
   bridge (S12.91 UI-core). Stateful handle: the cue-list
   Registry, timing presets/templates and the active timing
   profile stay in the core; every mutation is core-validated
   and atomic where the core is (replace / list import /
   profile import / snapshot decode). Model only: cue data
   never plays back, never drives fixtures or physical
   output, TX OFF.
   Cues spec: "number:label:notes:fadeInMs:fadeOutMs:waitMs:
   tracking;..." (tracking 0=tracking, 1=cue_only, 2=block;
   empty spec = no cues; ':' and ';' are separators, so they
   cannot appear in label/notes through this spec — the core
   codec import has no such limit).
   Search: tracking -1 = all, min/max 0 = unbounded,
   sort 0 number asc, 1 number desc, 2 name, 3 duration asc,
   4 duration desc, 5 list. Encode/decode is the
   LUMEN-CUEDATA-SNAPSHOT/1 snapshot used for undo/redo.
   All int functions return 1 on success, 0 on failure (see
   lumen_cuedata_last_error). */
typedef struct lumen_cuedata lumen_cuedata;

lumen_cuedata* lumen_cuedata_create(void);
void lumen_cuedata_destroy(lumen_cuedata* handle);

int lumen_cuedata_add_list(lumen_cuedata* handle, const char* id,
                           const char* name, const char* cues_spec);
int lumen_cuedata_replace_list(lumen_cuedata* handle, const char* id,
                               const char* name, const char* cues_spec);
int lumen_cuedata_remove_list(lumen_cuedata* handle, const char* id);
int lumen_cuedata_add_cue(lumen_cuedata* handle, const char* list_id,
                          int number, const char* label,
                          const char* notes, int fade_in_ms,
                          int fade_out_ms, int wait_ms, int tracking);
int lumen_cuedata_update_cue(lumen_cuedata* handle, const char* list_id,
                             int number, const char* label,
                             const char* notes, int fade_in_ms,
                             int fade_out_ms, int wait_ms, int tracking);
int lumen_cuedata_remove_cue(lumen_cuedata* handle, const char* list_id,
                             int number);
/* Core timing preset applied to an existing cue. */
int lumen_cuedata_apply_preset(lumen_cuedata* handle, const char* list_id,
                               int number, const char* preset_name);
/* Core cue template instantiated into a list (duplicate number
   is rejected by the core, nothing is added). */
int lumen_cuedata_instantiate_template(lumen_cuedata* handle,
                                       const char* list_id,
                                       const char* template_name,
                                       int number, const char* label);
int lumen_cuedata_set_profile(lumen_cuedata* handle, const char* name,
                              int fade_in_ms, int fade_out_ms,
                              int wait_ms, int tracking);
/* Core timing-profile import (LUMEN-TIMING|1), atomic. */
int lumen_cuedata_import_profile(lumen_cuedata* handle,
                                 const char* encoded);
/* Core cue-list import (LUMEN-CUELIST|1), atomic. */
int lumen_cuedata_import_list(lumen_cuedata* handle, const char* encoded);
/* Core cue-list export (LUMEN-CUELIST|1) into out. */
int lumen_cuedata_export_list(const lumen_cuedata* handle, const char* id,
                              char* out, int cap);
int lumen_cuedata_search(lumen_cuedata* handle, const char* text,
                         const char* list_id, int min_number,
                         int max_number, int tracking, int sort_idx);
int lumen_cuedata_state_json(const lumen_cuedata* handle, char* out,
                             int cap);
int lumen_cuedata_encode(const lumen_cuedata* handle, char* out, int cap);
int lumen_cuedata_decode(lumen_cuedata* handle, const char* data);
const char* lumen_cuedata_last_error(const lumen_cuedata* handle);
#ifdef __cplusplus
}
#endif

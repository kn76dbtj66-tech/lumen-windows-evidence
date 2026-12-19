#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo: groups, selections, templates, programmer values, search hits, encoded bytes, codec ok. */
int lumen_progdata_demo(double* out, int capacity);

/* Stable C ABI over lumen::progdata for the QML/Python Progdata
   bridge (S08.91 UI-core). Stateful handle: the working Profile
   (group/selection Registry, value templates, programmer values)
   stays in the core; every mutation is core-validated and atomic
   (candidate profile validated before swap where the core has no
   replace/erase-single operation). Search (text, fixture, min/max
   fixture count, sort id/name/count) is core-side. Encode/decode
   and profile import use the core LUMEN-PROGDATA codec, which is
   also the undo/redo snapshot. Model only: programmer values here
   never drive fixtures or physical output, TX OFF.
   Fixture lists: "1,2,3" (empty = none, duplicates deduplicated
   by the core). Template values: "attribute=value,..." (int32).
   All int functions return 1 on success, 0 on failure (see
   lumen_progdata_last_error). */
typedef struct lumen_progdata lumen_progdata;

lumen_progdata* lumen_progdata_create(void);
void lumen_progdata_destroy(lumen_progdata* handle);

int lumen_progdata_add_group(lumen_progdata* handle, const char* id,
                             const char* name, const char* fixtures_csv);
int lumen_progdata_replace_group(lumen_progdata* handle, const char* id,
                                 const char* name, const char* fixtures_csv);
int lumen_progdata_remove_group(lumen_progdata* handle, const char* id);
int lumen_progdata_add_selection(lumen_progdata* handle, const char* id,
                                 const char* name, const char* fixtures_csv);
int lumen_progdata_replace_selection(lumen_progdata* handle, const char* id,
                                     const char* name,
                                     const char* fixtures_csv);
int lumen_progdata_remove_selection(lumen_progdata* handle, const char* id);
int lumen_progdata_add_template(lumen_progdata* handle, const char* id,
                                const char* name, const char* values_csv);
int lumen_progdata_replace_template(lumen_progdata* handle, const char* id,
                                    const char* name, const char* values_csv);
int lumen_progdata_remove_template(lumen_progdata* handle, const char* id);
/* Apply a template to an explicit fixture list, or to every fixture
   of a registered group / selection (core apply_template). */
int lumen_progdata_apply_template(lumen_progdata* handle,
                                  const char* template_id,
                                  const char* fixtures_csv);
int lumen_progdata_apply_template_group(lumen_progdata* handle,
                                        const char* template_id,
                                        const char* group_id);
int lumen_progdata_apply_template_selection(lumen_progdata* handle,
                                            const char* template_id,
                                            const char* selection_id);
int lumen_progdata_set_value(lumen_progdata* handle, int fixture,
                             const char* attribute, int value);
int lumen_progdata_remove_value(lumen_progdata* handle, int fixture,
                                const char* attribute);
int lumen_progdata_clear_programmer(lumen_progdata* handle);
int lumen_progdata_set_profile_name(lumen_progdata* handle, const char* name);
/* Core profile import (LUMEN-PROGDATA codec), atomic decode before swap. */
int lumen_progdata_import_profile(lumen_progdata* handle, const char* encoded);
/* fixture/min_count/max_count: -1 = no filter. sort: 0 id, 1 name, 2 count. */
int lumen_progdata_search_groups(lumen_progdata* handle, const char* text,
                                 int fixture, int min_count, int max_count,
                                 int sort_idx, int descending);
int lumen_progdata_search_selections(lumen_progdata* handle, const char* text,
                                     int fixture, int min_count,
                                     int max_count, int sort_idx,
                                     int descending);
int lumen_progdata_state_json(const lumen_progdata* handle, char* out, int cap);
int lumen_progdata_encode(const lumen_progdata* handle, char* out, int cap);
int lumen_progdata_decode(lumen_progdata* handle, const char* data);
const char* lumen_progdata_last_error(const lumen_progdata* handle);
#ifdef __cplusplus
}
#endif

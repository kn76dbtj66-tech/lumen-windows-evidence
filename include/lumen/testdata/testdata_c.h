#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo: suites, templates, cases, enabled cases, search hits, encoded bytes, codec ok. */
int lumen_testdata_demo(double* out, int capacity);

/* Stable C ABI over lumen::testdata for the QML/Python Testdata
   bridge (S38.91 UI-core). Stateful handle: SuiteRegistry,
   TemplateRegistry and the profile codec stay in the core; every
   mutation is core-validated and atomic where the core is
   (replace / profile import / snapshot decode). Model only:
   test data never runs tests or CI and never drives physical
   output, TX OFF.
   Cases spec: "id:name:category:tag1|tag2:1;..." (last field
   1=enabled, 0=disabled; empty spec = no cases). Template/profile
   values: "key=value,key=value". Tags are comma-separated.
   Search sort: 0 id, 1 name. Template kind: 0 preset,
   1 profile_template (search kind -1 = all). Apply mode:
   0 merge, 1 keep_existing, 2 replace. Encode/decode is the
   LUMEN-TESTDATA/1 snapshot used for undo/redo.
   All int functions return 1 on success, 0 on failure (see
   lumen_testdata_last_error). */
typedef struct lumen_testdata lumen_testdata;

lumen_testdata* lumen_testdata_create(void);
void lumen_testdata_destroy(lumen_testdata* handle);

int lumen_testdata_add_suite(lumen_testdata* handle, const char* id,
                             const char* name, const char* description,
                             const char* cases_spec);
int lumen_testdata_replace_suite(lumen_testdata* handle, const char* id,
                                 const char* name, const char* description,
                                 const char* cases_spec);
int lumen_testdata_remove_suite(lumen_testdata* handle, const char* id);
int lumen_testdata_add_case(lumen_testdata* handle, const char* suite_id,
                            const char* case_id, const char* name,
                            const char* category, const char* tags_csv,
                            int enabled);
int lumen_testdata_set_case_enabled(lumen_testdata* handle,
                                    const char* suite_id,
                                    const char* case_id, int enabled);
int lumen_testdata_remove_case(lumen_testdata* handle, const char* suite_id,
                               const char* case_id);
int lumen_testdata_add_template(lumen_testdata* handle, const char* id,
                                const char* name, const char* description,
                                int kind, const char* values_csv);
int lumen_testdata_remove_template(lumen_testdata* handle, const char* id);
int lumen_testdata_apply_template(lumen_testdata* handle, const char* id,
                                  int mode);
int lumen_testdata_set_profile_value(lumen_testdata* handle, const char* key,
                                     const char* value);
int lumen_testdata_erase_profile_value(lumen_testdata* handle,
                                       const char* key);
/* Core profile import (LUMEN-PROFILE/1), atomic decode before swap. */
int lumen_testdata_import_profile(lumen_testdata* handle, const char* encoded);
int lumen_testdata_search_suites(lumen_testdata* handle, const char* text,
                                 const char* required_tags_csv,
                                 int enabled_only, int sort_idx,
                                 int descending);
int lumen_testdata_search_templates(lumen_testdata* handle, const char* text,
                                    int kind, int sort_idx, int descending);
int lumen_testdata_state_json(const lumen_testdata* handle, char* out,
                              int cap);
int lumen_testdata_encode(const lumen_testdata* handle, char* out, int cap);
int lumen_testdata_decode(lumen_testdata* handle, const char* data);
const char* lumen_testdata_last_error(const lumen_testdata* handle);
#ifdef __cplusplus
}
#endif

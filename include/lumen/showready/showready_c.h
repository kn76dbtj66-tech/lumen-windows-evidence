#pragma once
/* Stable C ABI over lumen::showready for the QML/Python Showready
   bridge (Nova UI-core). Stateful handle seeded with a labelled demo
   show; every intent is validated by the core Registry / isValidShow
   before it lands. Evaluation is model-only: ready never enables
   physical output (kPhysicalOutputEnabled=false, TX OFF). Mutating
   calls return 1 on success, 0 on a core-rejected intent (see
   lumen_showready_last_error). Status codes: 0 pending, 1 pass,
   2 warn, 3 fail; filters use -1 for "any". */
#ifdef __cplusplus
extern "C" {
#endif
int lumen_showready_demo(double* out, int capacity);

typedef struct lumen_showready lumen_showready;

lumen_showready* lumen_showready_create(void);
void lumen_showready_destroy(lumen_showready* handle);

int lumen_showready_set_item_status(lumen_showready* handle,
                                    const char* item_id, int status,
                                    const char* detail);
int lumen_showready_add_item(lumen_showready* handle, const char* id,
                             const char* label, int critical);
int lumen_showready_remove_item(lumen_showready* handle,
                                const char* item_id);
int lumen_showready_add_fixture(lumen_showready* handle, const char* id,
                                const char* name, const char* tags_csv,
                                int tested);
int lumen_showready_set_fixture_tested(lumen_showready* handle,
                                       const char* fixture_id, int tested);
int lumen_showready_remove_fixture(lumen_showready* handle,
                                   const char* fixture_id);
/* View-only queries (not document changes). sort: items 0 id, 1 label,
   2 status; fixtures 0 id, 1 name. */
int lumen_showready_search_items(lumen_showready* handle, const char* text,
                                 int status_filter, int critical_filter,
                                 int sort_idx, int descending);
int lumen_showready_search_fixtures(lumen_showready* handle,
                                    const char* text, int tested_filter,
                                    int sort_idx, int descending);
int lumen_showready_apply_template(lumen_showready* handle,
                                   const char* name);
int lumen_showready_save_preset(lumen_showready* handle, const char* name);
int lumen_showready_apply_preset(lumen_showready* handle,
                                 const char* name);

/* JSON state for the panel (filtered items/fixtures + evaluation). */
int lumen_showready_state_json(const lumen_showready* handle, char* out,
                               int cap);
/* Core codec snapshot of the current show (undo/redo in the bridge). */
int lumen_showready_encode(const lumen_showready* handle, char* out,
                           int cap);
int lumen_showready_decode(lumen_showready* handle, const char* data);
const char* lumen_showready_last_error(const lumen_showready* handle);
#ifdef __cplusplus
}
#endif

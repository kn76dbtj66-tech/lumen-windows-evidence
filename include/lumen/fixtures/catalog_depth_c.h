#pragma once
// Stateful C API over lumen::fixtures::CatalogWorkspace (S05.01).
// create() loads the bundled catalog directory (index.json + OFL
// fixture files, parsed by the real OFL parser); a missing/empty
// catalog yields a handle whose state reports fixtureCount 0 and a
// named last_error (never faked). All mutations are validated core
// intents; AI apply shortlists only, physical output blocked, TX OFF.
#ifdef __cplusplus
extern "C" {
#endif

typedef struct LumenCatalog LumenCatalog;

LumenCatalog* lumen_catalog_create(const char* catalog_dir);
void lumen_catalog_destroy(LumenCatalog* h);
const char* lumen_catalog_last_error(LumenCatalog* h);

// Search via the real FixtureBrowser + overlay filters.
// sort: 0 relevance 1 name 2 manufacturer 3 footprint asc
//       4 footprint desc 5 lumens 6 power 7 registry 8 favorite-first
int lumen_catalog_search(LumenCatalog* h, const char* text,
                         const char* category, const char* manufacturer,
                         const char* attribute, int max_channels,
                         double min_lumens, int sort, int favorites_only,
                         int locked_only, const char* tag, int page);
// Fixture Finder: functions_csv in DMX order ("Dimmer,Red,Green").
int lumen_catalog_finder(LumenCatalog* h, int channel_count,
                         const char* functions_csv, const char* category,
                         int pixel_count);

int lumen_catalog_set_favorite(LumenCatalog* h, const char* id, int value);
int lumen_catalog_set_locked(LumenCatalog* h, const char* id, int value);
int lumen_catalog_add_tag(LumenCatalog* h, const char* id, const char* tag);
int lumen_catalog_remove_tag(LumenCatalog* h, const char* id, const char* tag);
int lumen_catalog_set_note(LumenCatalog* h, const char* id, const char* note);
int lumen_catalog_move(LumenCatalog* h, const char* id, int new_index);
int lumen_catalog_duplicate(LumenCatalog* h, const char* id,
                            const char* new_model);
int lumen_catalog_remove(LumenCatalog* h, const char* id);
int lumen_catalog_rename_user(LumenCatalog* h, const char* id,
                              const char* new_model);
int lumen_catalog_batch(LumenCatalog* h, const char* op, const char* ids_csv,
                        const char* value);
int lumen_catalog_report(LumenCatalog* h, int format); // 0 text 1 csv 2 md
int lumen_catalog_export_fixture(LumenCatalog* h, const char* id);
// Import fixture JSON (universal/OFL) or overlay text; policy
// 0 reject 1 skip 2 replace-unlocked 3 rename-incoming.
int lumen_catalog_import_data(LumenCatalog* h, const char* text, int policy);
int lumen_catalog_save_search(LumenCatalog* h, const char* name,
                              const char* text, const char* category,
                              const char* manufacturer,
                              const char* attribute, int max_channels,
                              double min_lumens, int sort);
int lumen_catalog_remove_search(LumenCatalog* h, const char* name);
int lumen_catalog_apply_search(LumenCatalog* h, const char* name);

// AI hooks: suggest/preview/apply/teach/explain (output blocked).
int lumen_catalog_preview_need(LumenCatalog* h, const char* text,
                               const char* category, const char* attribute,
                               int max_channels, double min_lumens,
                               double max_power_w);
int lumen_catalog_preview_intent(LumenCatalog* h, const char* id);
int lumen_catalog_apply_intent(LumenCatalog* h, const char* id, int day);
int lumen_catalog_teach(LumenCatalog* h, const char* id, int mode);

int lumen_catalog_state_json(LumenCatalog* h, char* buf, int buf_size);
int lumen_catalog_encode(LumenCatalog* h, char* buf, int buf_size);
int lumen_catalog_decode(LumenCatalog* h, const char* text);

#ifdef __cplusplus
}
#endif

#pragma once
// Stable C ABI over lumen::stageassets for the QML bridge
// (src/app/stageassets_bridge.py). S17.04, demo/planning only.
// One process-wide layout backs the drawer. Build:
//   g++ -std=c++20 -O2 -fPIC -shared -Iinclude src/stageassets/*.cpp
//     -o build/liblumen_stageassets.so
#ifdef __cplusplus
extern "C" {
#endif
// String getters: copy into buf (NUL-terminated), return full length
// (excluding NUL); -1 on error (see lumen_stageassets_last_error).
int lumen_stageassets_catalog_json(char* buf, int bufLen);
int lumen_stageassets_search_json(const char* text, const char* category,
                                  double maxWidthM, char* buf, int bufLen);
int lumen_stageassets_state_json(char* buf, int bufLen);
int lumen_stageassets_export_json(char* buf, int bufLen);
// Mutators return 1 on success (place: new uid > 0), 0/-1 on failure
// with last_error set; failures are atomic (layout untouched).
int lumen_stageassets_place(const char* assetId, double x, double z,
                            double yawDeg, double scale, double baseYM);
int lumen_stageassets_remove(int uid);
int lumen_stageassets_move(int uid, double x, double z);
int lumen_stageassets_rotate(int uid, double yawDeg);
int lumen_stageassets_undo(void);
int lumen_stageassets_redo(void);
int lumen_stageassets_clear(void);
int lumen_stageassets_demo(void);  // replace with the demo layout
int lumen_stageassets_import_json(const char* text);
int lumen_stageassets_last_error(char* buf, int bufLen);
#ifdef __cplusplus
}
#endif

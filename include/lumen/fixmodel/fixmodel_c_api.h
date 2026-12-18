#pragma once
// Stable C ABI over lumen::fixmodel for the QML bridge
// (src/app/fixture_model_bridge.py). S17.02, demo/planning only.
// Build: g++ -std=c++20 -O2 -fPIC -shared -Iinclude src/fixmodel/*.cpp
//   -o build/liblumen_fixmodel.so
#ifdef __cplusplus
extern "C" {
#endif
// String getters: copy into buf (NUL-terminated), return full length
// (excluding NUL); -1 on error (see lumen_fixmodel_last_error).
int lumen_fixmodel_catalog_json(char* buf, int bufLen);
// familyOrAlias: canonical key or alias; lod: 0=low, 1=high.
int lumen_fixmodel_model_json(const char* familyOrAlias, int lod,
                              char* buf, int bufLen);
// Validate an exported model JSON: 1 valid, 0 invalid (error set).
int lumen_fixmodel_validate_json(const char* text);
int lumen_fixmodel_last_error(char* buf, int bufLen);
#ifdef __cplusplus
}
#endif

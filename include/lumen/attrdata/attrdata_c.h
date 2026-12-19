#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo: attributes, colors, presets, templates, search hits, encoded bytes, codec ok. */
int lumen_attrdata_demo(double* out, int capacity);

/* Stable C ABI over lumen::attrdata for the QML/Python Attrdata
   bridge (S09.91 UI-core). Stateful handle: attribute Registry,
   named ColorRegistry, preset/template Catalogs and the working
   profile name stay in the core; every mutation is core-validated
   (Registry::set / ColorRegistry::add / Catalog::save+apply) and
   failed imports/applies leave the previous state untouched.
   Search (text/kind/sort for attributes, text for colors and
   presets/templates) is core-side. Profile import/export use the
   core LUMEN-ATTRDATA codec; encode/decode is the full-state
   snapshot used for undo/redo. Model only: attribute values here
   never drive fixtures or physical output, TX OFF.
   Attribute values: kind scalar "75", color "255,96,0,0" (RGBW),
   beam "pan,tilt,zoom,focus,iris,shutter", depth "near,far,focus"
   (mm). Preset/template save captures named registry attributes
   by id list "dimmer,color". kind_idx: -1 any, 0 scalar, 1 color,
   2 beam, 3 depth. sort_idx: 0 id, 1 label, 2 kind.
   All int functions return 1 on success, 0 on failure (see
   lumen_attrdata_last_error). */
typedef struct lumen_attrdata lumen_attrdata;

lumen_attrdata* lumen_attrdata_create(void);
void lumen_attrdata_destroy(lumen_attrdata* handle);

int lumen_attrdata_set_attribute(lumen_attrdata* handle, const char* id,
                                 const char* label, const char* unit,
                                 const char* kind, const char* value_csv);
int lumen_attrdata_remove_attribute(lumen_attrdata* handle, const char* id);
int lumen_attrdata_clear_attributes(lumen_attrdata* handle);
int lumen_attrdata_add_color(lumen_attrdata* handle, const char* name,
                             int r, int g, int b, int w);
int lumen_attrdata_remove_color(lumen_attrdata* handle, const char* name);
/* Copy a named color into a color attribute (created if missing,
   label/unit of an existing attribute are preserved). */
int lumen_attrdata_apply_color(lumen_attrdata* handle, const char* name,
                               const char* attribute_id);
int lumen_attrdata_save_preset(lumen_attrdata* handle, const char* id,
                               const char* name, const char* attribute_ids_csv);
int lumen_attrdata_remove_preset(lumen_attrdata* handle, const char* id);
int lumen_attrdata_apply_preset(lumen_attrdata* handle, const char* id);
int lumen_attrdata_save_template(lumen_attrdata* handle, const char* id,
                                 const char* name,
                                 const char* attribute_ids_csv);
int lumen_attrdata_remove_template(lumen_attrdata* handle, const char* id);
int lumen_attrdata_apply_template(lumen_attrdata* handle, const char* id);
int lumen_attrdata_set_profile_name(lumen_attrdata* handle, const char* name);
/* Core profile import (LUMEN-ATTRDATA codec), atomic decode before swap;
   replaces the registry and adopts the imported profile name. */
int lumen_attrdata_import_profile(lumen_attrdata* handle, const char* encoded);
int lumen_attrdata_search_attributes(lumen_attrdata* handle, const char* text,
                                     int kind_idx, int sort_idx,
                                     int descending);
int lumen_attrdata_search_colors(lumen_attrdata* handle, const char* text,
                                 int descending);
int lumen_attrdata_search_presets(lumen_attrdata* handle, const char* text,
                                  int descending);
int lumen_attrdata_state_json(const lumen_attrdata* handle, char* out, int cap);
int lumen_attrdata_encode(const lumen_attrdata* handle, char* out, int cap);
int lumen_attrdata_decode(lumen_attrdata* handle, const char* data);
const char* lumen_attrdata_last_error(const lumen_attrdata* handle);
#ifdef __cplusplus
}
#endif

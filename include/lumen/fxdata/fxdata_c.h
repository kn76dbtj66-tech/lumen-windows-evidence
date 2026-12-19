#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo: definitions, templates, parameters, depth, rate, encoded bytes, codec ok. */
int lumen_fxdata_demo(double* out, int capacity);

/* Stable C ABI over lumen::fxdata for the QML/Python Fxdata bridge
   (S14.91 UI-core). Stateful handle: Registry, TemplateLibrary and
   the working Profile stay in the core; every mutation is
   core-validated (parameter ranges/integer rules, template apply,
   profile codec) and atomic (candidate validated before swap).
   Model only: effect definitions never run an effect and never
   drive physical output, TX OFF.
   Parameter spec: "key:min:max:default:integer;..." (integer 0/1,
   empty = no parameters). Template values: "key=value,key=value".
   Definition sort: 0 id, 1 name, 2 category. Template sort:
   0 id, 1 name, 2 effect id. Encode/decode is the
   LUMEN-FXDATA/1 snapshot used for undo/redo.
   All int functions return 1 on success, 0 on failure (see
   lumen_fxdata_last_error). */
typedef struct lumen_fxdata lumen_fxdata;

lumen_fxdata* lumen_fxdata_create(void);
void lumen_fxdata_destroy(lumen_fxdata* handle);

int lumen_fxdata_add_definition(lumen_fxdata* handle, const char* id,
                                const char* name, const char* category,
                                const char* params_spec);
int lumen_fxdata_replace_definition(lumen_fxdata* handle, const char* id,
                                    const char* name, const char* category,
                                    const char* params_spec);
int lumen_fxdata_remove_definition(lumen_fxdata* handle, const char* id);
int lumen_fxdata_add_template(lumen_fxdata* handle, const char* id,
                              const char* name, const char* effect_id,
                              const char* values_csv);
int lumen_fxdata_remove_template(lumen_fxdata* handle, const char* id);
int lumen_fxdata_add_effect(lumen_fxdata* handle, const char* effect_id,
                            const char* name);
int lumen_fxdata_remove_effect(lumen_fxdata* handle, int index);
int lumen_fxdata_rename_effect(lumen_fxdata* handle, int index,
                               const char* name);
int lumen_fxdata_set_parameter(lumen_fxdata* handle, int index,
                               const char* key, double value);
int lumen_fxdata_apply_template(lumen_fxdata* handle, int index,
                                const char* template_id);
int lumen_fxdata_set_profile_name(lumen_fxdata* handle, const char* name);
/* Core profile import (export_profile codec), atomic decode before swap. */
int lumen_fxdata_import_profile(lumen_fxdata* handle, const char* encoded);
int lumen_fxdata_search_definitions(lumen_fxdata* handle, const char* text,
                                    const char* category, int sort_idx,
                                    int descending);
int lumen_fxdata_search_templates(lumen_fxdata* handle, const char* text,
                                  const char* effect_id, int sort_idx,
                                  int descending);
int lumen_fxdata_state_json(const lumen_fxdata* handle, char* out, int cap);
int lumen_fxdata_encode(const lumen_fxdata* handle, char* out, int cap);
int lumen_fxdata_decode(lumen_fxdata* handle, const char* data);
const char* lumen_fxdata_last_error(const lumen_fxdata* handle);
#ifdef __cplusplus
}
#endif

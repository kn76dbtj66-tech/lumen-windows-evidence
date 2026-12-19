#pragma once
/* Stable C ABI over lumen::leddata for the QML/Python Leddata bridge
   (Nova UI-core integration, S19.91). Stateful handle: WallRegistry +
   TemplateRegistry + current Profile, all validated by the core.
   Virtual model only: walls/profiles are data, no sender/processor is
   contacted and no DMX/network output exists (TX OFF).
   All functions are null-safe; string outputs are NUL-terminated and
   truncated to the caller buffer. Return 1 on success, 0 on failure
   (see lumen_leddata_last_error). */
#ifdef __cplusplus
extern "C" {
#endif

/* Legacy demo probe: walls, templates, pixel width, pixel height,
   refresh hz, encoded bytes, codec ok. */
int lumen_leddata_demo(double* out, int capacity);

typedef struct lumen_leddata lumen_leddata;

/* Seeded with one labelled demo wall (main-wall 1920x1080) in a demo
   profile; builtin templates come from the core TemplateRegistry. */
lumen_leddata* lumen_leddata_create(void);
void lumen_leddata_destroy(lumen_leddata* handle);

/* Core-validated wall upsert/erase (registry + current profile walls
   stay in sync). Invalid intents are rejected, state untouched. */
int lumen_leddata_upsert_wall(lumen_leddata* handle, const char* id,
                              const char* name, int pixel_width,
                              int pixel_height, double width_mm,
                              double height_mm, const char* processor);
int lumen_leddata_erase_wall(lumen_leddata* handle, const char* id);

/* View filter for state_json walls: text search (core WallFilter),
   sort_idx 0=id 1=name 2=pixel_width 3=pixel_height 4=processor. */
int lumen_leddata_search(lumen_leddata* handle, const char* text,
                         int sort_idx, int descending);

/* Instantiate a builtin template as the current profile (core
   TemplateRegistry::instantiate); registry walls are kept. */
int lumen_leddata_instantiate_template(lumen_leddata* handle,
                                       const char* template_id,
                                       const char* profile_id,
                                       const char* profile_name);

/* Core-validated profile edit: refresh 1..1000 Hz, bit_depth
   8/10/12/16, brightness_pct 0..100, non-empty color space. */
int lumen_leddata_set_profile(lumen_leddata* handle, int refresh_hz,
                              int bit_depth, double brightness_pct,
                              const char* color_space);

/* Full live state as JSON: profile, filtered/sorted walls, wall and
   template counts, templates, encoded byte size, codec round-trip
   flag and txOff. */
int lumen_leddata_state_json(const lumen_leddata* handle, char* out,
                             int cap);

/* Snapshot/restore (core export_profile/import_profile codec) — the
   bridge's undo/redo currency. Failed decode keeps state. */
int lumen_leddata_encode(const lumen_leddata* handle, char* out, int cap);
int lumen_leddata_decode(lumen_leddata* handle, const char* data);

const char* lumen_leddata_last_error(const lumen_leddata* handle);

#ifdef __cplusplus
}
#endif

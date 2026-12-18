/* LUMEN gltfimp C API — M8.06 glTF stage/venue import depth (PARTIAL).
 * Opaque importer holding the last parsed document + validation report.
 * Text in, counts/summary text out. No file loading, no rendering, no
 * output path. All functions tolerate NULL handles. */
#ifndef LUMEN_GLTFIMP_C_H
#define LUMEN_GLTFIMP_C_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct lumen_gltfimp lumen_gltfimp_t;

lumen_gltfimp_t* lumen_gltfimp_create(void);
void lumen_gltfimp_destroy(lumen_gltfimp_t* h);

/* Parse glTF JSON text (NUL-terminated). Returns 0 on syntactic success
 * (semantic problems are reported via error/warning counts), -1 on
 * syntax error / NULL input. Previous document is replaced either way. */
int lumen_gltfimp_parse_text(lumen_gltfimp_t* h, const char* json);
/* Parse the built-in synthetic demo venue. Returns 0 on success. */
int lumen_gltfimp_seed_demo(lumen_gltfimp_t* h);
void lumen_gltfimp_clear(lumen_gltfimp_t* h);

int lumen_gltfimp_has_document(const lumen_gltfimp_t* h);
int lumen_gltfimp_node_count(const lumen_gltfimp_t* h);
int lumen_gltfimp_mesh_count(const lumen_gltfimp_t* h);
int lumen_gltfimp_material_count(const lumen_gltfimp_t* h);
int lumen_gltfimp_accessor_count(const lumen_gltfimp_t* h);
int lumen_gltfimp_scene_count(const lumen_gltfimp_t* h);
int lumen_gltfimp_camera_count(const lumen_gltfimp_t* h);
int lumen_gltfimp_animation_count(const lumen_gltfimp_t* h);
int lumen_gltfimp_max_depth(const lumen_gltfimp_t* h);
int lumen_gltfimp_triangle_count(const lumen_gltfimp_t* h); /* scene instances */
int lumen_gltfimp_vertex_count(const lumen_gltfimp_t* h);   /* scene instances */
int lumen_gltfimp_error_count(const lumen_gltfimp_t* h);
int lumen_gltfimp_warning_count(const lumen_gltfimp_t* h);
int lumen_gltfimp_bbox_valid(const lumen_gltfimp_t* h);
/* Writes scene bbox min/max (glTF metres, Y-up). Returns 0 if valid. */
int lumen_gltfimp_bbox(const lumen_gltfimp_t* h, double* min_xyz, double* max_xyz);

/* Text outputs: write NUL-terminated text into buf, return bytes written
 * excluding NUL, or -1 on NULL. Truncation is safe. */
int lumen_gltfimp_summary(const lumen_gltfimp_t* h, char* buf, int cap);
int lumen_gltfimp_validation(const lumen_gltfimp_t* h, char* buf, int cap);
int lumen_gltfimp_conversion(const lumen_gltfimp_t* h, char* buf, int cap);
int lumen_gltfimp_encode_summary(const lumen_gltfimp_t* h, char* buf, int cap);
int lumen_gltfimp_last_error(const lumen_gltfimp_t* h, char* buf, int cap);
/* Decode an encoded summary and compare with the current document.
 * Returns 0 when it decodes and matches, 1 when it decodes but differs,
 * -1 when it does not decode. */
int lumen_gltfimp_decode_check(const lumen_gltfimp_t* h, const char* text);

#ifdef __cplusplus
}
#endif
#endif

#pragma once
#ifdef __cplusplus
extern "C" {
#endif
// S31.02 C ABI over annotate core (Vega). Synthetic/demo only.
// Error codes mirror lumen::annotate::Error (0 = ok).
typedef struct lumen_annotate lumen_annotate;
lumen_annotate* lumen_annotate_create(void);
void lumen_annotate_destroy(lumen_annotate*);
// kind 0=look 1=section. Returns assigned id >0, or -error.
long long lumen_annotate_add(lumen_annotate*, double start, double end, int kind,
                             const char* label, const char* author, int rating,
                             const char* color);
int lumen_annotate_remove(lumen_annotate*, long long id);
int lumen_annotate_undo(lumen_annotate*);
int lumen_annotate_redo(lumen_annotate*);
int lumen_annotate_clear(lumen_annotate*);
int lumen_annotate_set_policy(lumen_annotate*, int policy);  // 0/1/2
long long lumen_annotate_count(lumen_annotate*);
// Snap one annotation to a uniform beat grid (offset + k*period) within tol.
// Returns 0 ok (changed out), else error.
int lumen_annotate_snap_beat(lumen_annotate*, long long id, double offset,
                             double period, double tolerance, int* changed);
// Writes JSON export into buf (NUL-terminated if cap>0); returns full length.
long long lumen_annotate_export_json(lumen_annotate*, char* buf, long long cap);
int lumen_annotate_import_json(lumen_annotate*, const char* text);
#ifdef __cplusplus
}
#endif

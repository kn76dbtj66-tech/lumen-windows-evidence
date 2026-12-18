#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* S31.09 taxonomy C ABI (Vega). Situation-tag controlled vocabulary +
   annotation schema. Labels only (SIM): no dataset, no DMX/TX output. */
typedef struct lumen_taxonomy lumen_taxonomy;
lumen_taxonomy* lumen_taxonomy_create(void);
void lumen_taxonomy_destroy(lumen_taxonomy*);
/* Build demo annotation from Italian free text, validate, run query. 0=ok. */
int lumen_taxonomy_seed_demo(lumen_taxonomy*);
int lumen_taxonomy_term_count(lumen_taxonomy*);
int lumen_taxonomy_axis_count(lumen_taxonomy*);   /* always 6 */
int lumen_taxonomy_tag_count(lumen_taxonomy*);
int lumen_taxonomy_issue_count(lumen_taxonomy*);  /* errors + warnings */
int lumen_taxonomy_valid(lumen_taxonomy*);        /* 1 = seeded, 0 errors */
int lumen_taxonomy_match_milli(lumen_taxonomy*);  /* demo query score * 1000 */
int lumen_taxonomy_schema_major(lumen_taxonomy*);
int lumen_taxonomy_schema_minor(lumen_taxonomy*);
/* Human summary / full schema export into buf (NUL-terminated); bytes excl NUL. */
int lumen_taxonomy_summary(lumen_taxonomy*, char* buf, int cap);
int lumen_taxonomy_export_schema(lumen_taxonomy*, char* buf, int cap);
#ifdef __cplusplus
}
#endif

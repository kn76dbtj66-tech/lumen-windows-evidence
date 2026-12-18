#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* S31.13 convdata C ABI (Vega). Deterministic synthetic dialogue +
   situation-QA generator (SIM): no real conversations/dataset, no output. */
typedef struct lumen_convdata lumen_convdata;
lumen_convdata* lumen_convdata_create(void);
void lumen_convdata_destroy(lumen_convdata*);
/* Generate demo set (seed 3113, 240 examples). 0=ok. */
int lumen_convdata_seed_demo(lumen_convdata*);
int lumen_convdata_count(lumen_convdata*);
int lumen_convdata_train(lumen_convdata*);
int lumen_convdata_val(lumen_convdata*);
int lumen_convdata_dialogue(lumen_convdata*);
int lumen_convdata_situation_qa(lumen_convdata*);
int lumen_convdata_duplicates(lumen_convdata*);
int lumen_convdata_distinct_tags(lumen_convdata*);   /* of 60 taxonomy tags */
int lumen_convdata_avg_quality_milli(lumen_convdata*);
/* Human summary / sample JSONL into buf (NUL-terminated); bytes excl NUL. */
int lumen_convdata_summary(lumen_convdata*, char* buf, int cap);
int lumen_convdata_sample_jsonl(lumen_convdata*, char* buf, int cap);
#ifdef __cplusplus
}
#endif

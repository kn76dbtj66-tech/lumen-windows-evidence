#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* S02.06 palette C ABI (Vega). Command palette / global search, demo only:
   dispatch produces SIM intents, physical verbs BLOCKED, no output path. */
typedef struct lumen_palette lumen_palette;
lumen_palette* lumen_palette_create(void);
void lumen_palette_destroy(lumen_palette*);
/* Seed synthetic demo index, run IT search + keyboard nav + SIM dispatch +
   one blocked physical attempt. 0=ok. */
int lumen_palette_seed_demo(lumen_palette*);
int lumen_palette_entry_count(lumen_palette*);
int lumen_palette_kind_count(lumen_palette*, int kind); /* 0..6 fixture..action */
int lumen_palette_result_count(lumen_palette*);         /* last demo search */
int lumen_palette_top_score_milli(lumen_palette*);
int lumen_palette_selected_index(lumen_palette*);       /* after nav demo */
int lumen_palette_intent_count(lumen_palette*);
int lumen_palette_blocked_count(lumen_palette*);
int lumen_palette_valid(lumen_palette*); /* seeded, intent ok, blocked>=1 */
/* Ad-hoc search: returns hit count, writes "score|kind|id|title|tier" lines. */
int lumen_palette_search(lumen_palette*, const char* query, char* buf, int cap);
/* Human summary into buf (NUL-terminated); bytes excl NUL. */
int lumen_palette_summary(lumen_palette*, char* buf, int cap);
#ifdef __cplusplus
}
#endif

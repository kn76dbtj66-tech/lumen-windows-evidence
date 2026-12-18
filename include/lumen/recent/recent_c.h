/* S03.04 recent projects registry — C ABI for the Python/QML bridge. */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
typedef struct lumen_recent lumen_recent;
lumen_recent* lumen_recent_create(void);
void lumen_recent_destroy(lumen_recent* r);
/* Seed a synthetic demo registry (no disk access). 0 ok, -1 null. */
int lumen_recent_seed_demo(lumen_recent* r);
int lumen_recent_count(lumen_recent* r);
int lumen_recent_pinned_count(lumen_recent* r);
int lumen_recent_missing_count(lumen_recent* r);
int lumen_recent_capacity(lumen_recent* r);
int lumen_recent_record_open(lumen_recent* r, const char* path,
                             const char* name, long long now);
int lumen_recent_pin(lumen_recent* r, const char* path, int pinned);
int lumen_recent_remove_missing(lumen_recent* r); /* returns removed */
/* Case-insensitive substring search count; -1 on null. */
int lumen_recent_search_count(lumen_recent* r, const char* query);
/* Browser listing, one "name|path|pinned|missing|lastOpened" per line,
   pinned first then MRU. Returns bytes needed (excl. NUL). */
int lumen_recent_listing(lumen_recent* r, char* buf, int cap);
int lumen_recent_summary(lumen_recent* r, char* buf, int cap);
#ifdef __cplusplus
}
#endif

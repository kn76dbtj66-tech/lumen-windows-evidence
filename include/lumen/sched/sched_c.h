/* LUMEN S26.03 scheduler — C ABI over lumen::sched (see sched.hpp).
   Virtual clock only; advance returns due *intents* (count + summary).
   TX/RDM/laser intents are refused in C++; nothing is transmitted. */
#ifndef LUMEN_SCHED_C_H
#define LUMEN_SCHED_C_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct lumen_sched lumen_sched;
lumen_sched* lumen_sched_create(void);
void lumen_sched_destroy(lumen_sched* s);
int lumen_sched_seed_demo(lumen_sched* s);          /* 0 ok, -1 null */
int lumen_sched_event_count(const lumen_sched* s);
int lumen_sched_enabled_count(const lumen_sched* s);
int lumen_sched_conflict_count(const lumen_sched* s); /* next 7 days */
int lumen_sched_fired_total(const lumen_sched* s);
int lumen_sched_skipped_total(const lumen_sched* s);
int lumen_sched_refused_count(const lumen_sched* s);
int64_t lumen_sched_now(const lumen_sched* s);        /* virtual minutes */
/* Next enabled fire instant, or -1 if none. */
int64_t lumen_sched_next_fire(const lumen_sched* s);
/* Advance virtual clock; returns due-intent count, -1 on bad input. */
int lumen_sched_advance(lumen_sched* s, int64_t delta_min);
/* Writes summary + last due list; returns bytes written (excl. NUL). */
int lumen_sched_summary(const lumen_sched* s, char* buf, int buf_len);
#ifdef __cplusplus
}
#endif
#endif

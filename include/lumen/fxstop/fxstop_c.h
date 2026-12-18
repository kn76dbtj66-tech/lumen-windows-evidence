#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* S14.04 fxstop C ABI (Vega). Effect stop/release & stomp state model,
   deterministic virtual clock. VIRTUAL ONLY: no DMX/TX, RDM or laser. */
typedef struct lumen_fxstop lumen_fxstop;
lumen_fxstop* lumen_fxstop_create(void);
void lumen_fxstop_destroy(lumen_fxstop*);
/* Scripted demo: seed 3 effects, then step stages. 0=ok. */
int lumen_fxstop_seed_demo(lumen_fxstop*);
int lumen_fxstop_demo_step(lumen_fxstop*);   /* returns stage reached, -1 err */
int lumen_fxstop_demo_stage(lumen_fxstop*);
int lumen_fxstop_advance(lumen_fxstop*, int dt_ms);
int lumen_fxstop_effect_count(lumen_fxstop*);
int lumen_fxstop_count_state(lumen_fxstop*, int state); /*0 idle 1 run 2 stopping 3 releasing 4 stomped*/
int lumen_fxstop_clock_ms(lumen_fxstop*);
/* Summary / encode into buf (NUL-terminated); bytes excl NUL, -1 on error. */
int lumen_fxstop_summary(lumen_fxstop*, char* buf, int cap);
int lumen_fxstop_encode(lumen_fxstop*, char* buf, int cap);
int lumen_fxstop_decode(lumen_fxstop*, const char* text);
#ifdef __cplusplus
}
#endif

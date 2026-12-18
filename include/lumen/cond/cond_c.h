#pragma once
#ifdef __cplusplus
extern "C" {
#endif
// Coordinator C ABI over Codex Luna Max cond core (M13.04).
typedef struct lumen_cond lumen_cond;
lumen_cond* lumen_cond_create(void);
void lumen_cond_destroy(lumen_cond*);
// Feed synthetic feature frame; returns conditioned energy or -1.
double lumen_cond_frame(lumen_cond*, unsigned long long now_ms, double energy, double bpm, int section);
long long lumen_cond_accepted(lumen_cond*);
long long lumen_cond_transitions(lumen_cond*);
#ifdef __cplusplus
}
#endif

#pragma once
#ifdef __cplusplus
extern "C" {
#endif
// Coordinator-authored C ABI over Codex Luna Max mtc core (M9.05).
typedef struct lumen_mtc lumen_mtc;
lumen_mtc* lumen_mtc_create(void);
void lumen_mtc_destroy(lumen_mtc*);
// Feed synthetic MTC full-frame SysEx for h:m:s:f at rate_code 0..3, virtual now sec. Returns 0 ok.
int lumen_mtc_feed_sysex(lumen_mtc*, int h,int m,int s,int f,int rate_code,double now);
// Feed one quarter-frame data byte. Returns 0 ok.
int lumen_mtc_feed_qf(lumen_mtc*, int data_byte,double now);
// Current extrapolated TC; returns 0 ok, fills h/m/s/f/rate_code/locked.
int lumen_mtc_current(lumen_mtc*, double now,int* h,int* m,int* s,int* f,int* rate_code,int* locked);
long long lumen_mtc_frames(lumen_mtc*);
long long lumen_mtc_errors(lumen_mtc*);
double lumen_mtc_jitter(lumen_mtc*);
#ifdef __cplusplus
}
#endif

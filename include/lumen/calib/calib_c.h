#pragma once
#ifdef __cplusplus
extern "C" {
#endif
// Coordinator C ABI over Codex Luna Max calib core (S28.02).
typedef struct lumen_calib lumen_calib;
lumen_calib* lumen_calib_create(void);
void lumen_calib_destroy(lumen_calib*);
// Fit temperature on synthetic overconfident set; returns ECE after, or -1.
double lumen_calib_fit_demo(lumen_calib*);
double lumen_calib_ece_before(lumen_calib*);
double lumen_calib_temperature(lumen_calib*);
#ifdef __cplusplus
}
#endif

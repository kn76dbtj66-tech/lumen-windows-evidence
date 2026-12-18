#pragma once
#ifdef __cplusplus
extern "C" {
#endif
typedef struct lumen_override lumen_override;
lumen_override* lumen_override_create(void);
void lumen_override_destroy(lumen_override*);
// Demo: automation 0.8 conf .9, grab 0.3, release ramp, advance.
// Returns effective value after demo or -1; mode out: 0 AUTO 1 ASSIST 2 MANUAL 3 LOCKED.
double lumen_override_demo(lumen_override*, int* mode_out);
long long lumen_override_audit(lumen_override*);
#ifdef __cplusplus
}
#endif

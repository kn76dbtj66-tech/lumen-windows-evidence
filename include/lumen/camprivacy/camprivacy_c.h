#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo model values: consent state, local-only(1/0), recording default off(1/0), live started(1/0), indicator shown(1/0), encoded bytes, codec ok. */
int lumen_camprivacy_demo(double* out, int capacity);
#ifdef __cplusplus
}
#endif

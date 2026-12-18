#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo model values: cert status code, pipeline complete(1/0), reputation tier, rollout %, clean downloads, encoded bytes, codec ok. */
int lumen_signrep_demo(double* out, int capacity);
#ifdef __cplusplus
}
#endif

#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo model values: errors, repaired, encoded bytes, decode ok, corrupt rejected, changed, codec ok. */
int lumen_optrobust_demo(double* out, int capacity);
#ifdef __cplusplus
}
#endif

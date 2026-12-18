#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo model values: validation error code, packet bytes, decode ok, corrupt rejected, lock state, missed frames, codec ok. */
int lumen_tcrobust_demo(double* out, int capacity);
#ifdef __cplusplus
}
#endif

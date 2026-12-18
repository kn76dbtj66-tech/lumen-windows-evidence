#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo model values: effects, validation diagnostics, encoded bytes, decode ok, corrupt rejected, recovery accepted, codec ok. */
int lumen_fxrobust_demo(double* out, int capacity);
#ifdef __cplusplus
}
#endif

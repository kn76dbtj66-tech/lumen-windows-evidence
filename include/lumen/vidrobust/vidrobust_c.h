#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo model values: clip errors, layer errors, encode errors, decode compat ok, corrupt rejected, recovery safe, codec ok. */
int lumen_vidrobust_demo(double* out, int capacity);
#ifdef __cplusplus
}
#endif

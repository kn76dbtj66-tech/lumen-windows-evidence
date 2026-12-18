#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo model values: entries, validation issues, encoded bytes, decode ok, corrupt rejected, recovery accepted, codec ok. */
int lumen_progrobust_demo(double* out, int capacity);
#ifdef __cplusplus
}
#endif

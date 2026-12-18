#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo model values: patches, validation errors, encoded bytes, decode ok, corrupt rejected, recovery quarantine, codec ok. */
int lumen_patchrobust_demo(double* out, int capacity);
#ifdef __cplusplus
}
#endif

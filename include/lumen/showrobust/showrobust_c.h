#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo model values: cues, validation issues, encoded bytes, decode ok, corrupt rejected, recovered, codec ok. */
int lumen_showrobust_demo(double* out, int capacity);
#ifdef __cplusplus
}
#endif

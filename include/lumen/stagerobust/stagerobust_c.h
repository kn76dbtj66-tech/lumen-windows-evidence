#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo model values: nodes, diagnostics, encoded bytes, decode ok, corrupt rejected, recovery events, codec ok. */
int lumen_stagerobust_demo(double* out, int capacity);
#ifdef __cplusplus
}
#endif

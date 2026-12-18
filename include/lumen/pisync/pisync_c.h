#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo model values: snapshots, search matches, planned transfers,
   conflicts, templates, encoded bytes, codec ok. No network/filesystem. */
int lumen_pisync_demo(double* out, int capacity);
#ifdef __cplusplus
}
#endif

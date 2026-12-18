#pragma once
// M18.01 arm64pi C API (data models only, no OS calls, demo only).
#ifdef __cplusplus
extern "C" {
#endif
// Fills out[0..6] with demo values, returns number written (7) or 0.
int lumen_arm64pi_demo(double* out, int capacity);
#ifdef __cplusplus
}
#endif

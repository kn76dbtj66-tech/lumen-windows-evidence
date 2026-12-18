#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo model values: tap events, drag events, pinch events, palm rejected(1/0), pressure normalized x100, config bytes, codec ok. */
int lumen_touchgest_demo(double* out, int capacity);
#ifdef __cplusplus
}
#endif

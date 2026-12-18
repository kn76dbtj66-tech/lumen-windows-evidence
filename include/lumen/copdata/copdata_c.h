#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo model values: entries, articles, recipes, search hits for
   "patch", imported entries, bundle bytes, codec ok.
   Local model only, no physical output. */
int lumen_copdata_demo(double* out, int capacity);
#ifdef __cplusplus
}
#endif

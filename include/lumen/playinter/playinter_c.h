#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo model values: executors, search matches, batch changed, batch missing,
   a11y nodes, encoded bytes, codec ok. Model only, no physical output. */
int lumen_playinter_demo(double* out, int capacity);
#ifdef __cplusplus
}
#endif

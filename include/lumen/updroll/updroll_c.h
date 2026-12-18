#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo model values: packages, search matches, batch changed, batch missing,
   templates, encoded bytes, codec ok. Synthetic data only, no OS/media calls,
   no physical output. */
int lumen_updroll_demo(double* out, int capacity);
#ifdef __cplusplus
}
#endif

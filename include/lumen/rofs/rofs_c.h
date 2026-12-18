#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo model values: profiles, search matches, batch changed, batch missing,
   templates, encoded bytes, codec ok. Model only: no OS/filesystem calls,
   no mounting, no physical output. */
int lumen_rofs_demo(double* out, int capacity);
#ifdef __cplusplus
}
#endif

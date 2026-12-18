#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo model values: presets, search matches, batch changed, batch missing,
   templates, encoded bytes, codec ok. Synthetic data only, no OS/filesystem
   calls, no physical output. */
int lumen_filedlg_demo(double* out, int capacity);
#ifdef __cplusplus
}
#endif

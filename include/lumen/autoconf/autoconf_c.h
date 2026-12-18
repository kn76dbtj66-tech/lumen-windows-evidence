#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo model values: conflict kind, resolution applied(1/0), backup kept(1/0), journal entries, external change kind, encoded bytes, codec ok. */
int lumen_autoconf_demo(double* out, int capacity);
#ifdef __cplusplus
}
#endif

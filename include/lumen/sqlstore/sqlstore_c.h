#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo model values: schema tables, columns, migrations planned, journal entries, integrity ok(1/0), encoded bytes, query valid. No SQLite I/O. */
int lumen_sqlstore_demo(double* out, int capacity);
#ifdef __cplusplus
}
#endif

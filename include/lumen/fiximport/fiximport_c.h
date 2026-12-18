/* S05.06 fixture import wizard C ABI (demo/SIM, no DMX output). */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
void* lumen_fiximport_create(void);
void lumen_fiximport_destroy(void* h);
int lumen_fiximport_seed_demo(void* h);     /* parse+validate+plan, no apply */
int lumen_fiximport_apply_demo(void* h);    /* atomic apply */
int lumen_fiximport_rollback_demo(void* h);
int lumen_fiximport_library_count(void* h);
int lumen_fiximport_planned(void* h);
int lumen_fiximport_adds(void* h);
int lumen_fiximport_updates(void* h);
int lumen_fiximport_skips(void* h);
int lumen_fiximport_rejects(void* h);
int lumen_fiximport_errors(void* h);
int lumen_fiximport_warnings(void* h);
int lumen_fiximport_applied(void* h);
int lumen_fiximport_summary(void* h, char* buf, int cap);
#ifdef __cplusplus
}
#endif

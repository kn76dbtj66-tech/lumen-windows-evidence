#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* S03.06 repair wizard C ABI (Vega). Synthetic payloads, SIM only:
   no file IO, no DMX/TX/RDM/laser output. Original kept in quarantine. */
typedef struct lumen_repair lumen_repair;
lumen_repair* lumen_repair_create(void);
void lumen_repair_destroy(lumen_repair*);
/* Repair synthetic damaged demo payload. 0=ok (recoverable). */
int lumen_repair_seed_demo(lumen_repair*);
int lumen_repair_issue_count(lumen_repair*);
int lumen_repair_error_count(lumen_repair*);
int lumen_repair_warning_count(lumen_repair*);
int lumen_repair_salvaged_count(lumen_repair*);
int lumen_repair_dropped_count(lumen_repair*);
int lumen_repair_renamed_count(lumen_repair*);
int lumen_repair_kept_count(lumen_repair*);
int lumen_repair_recoverable(lumen_repair*);       /* 1 = repaired output */
int lumen_repair_original_preserved(lumen_repair*);
int lumen_repair_health_milli(lumen_repair*);
int lumen_repair_quarantine_bytes(lumen_repair*);
/* Human report / repaired payload / quarantine copy into buf; bytes excl NUL. */
int lumen_repair_summary(lumen_repair*, char* buf, int cap);
int lumen_repair_export_repaired(lumen_repair*, char* buf, int cap);
int lumen_repair_export_quarantine(lumen_repair*, char* buf, int cap);
#ifdef __cplusplus
}
#endif

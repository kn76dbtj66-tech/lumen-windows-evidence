// M14.06 C ABI for the Python/QML bridge. SIM-labelled demo state only.
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
void* lumen_suggest_create(void);
void lumen_suggest_destroy(void* h);
void lumen_suggest_seed_demo(void* h);
int lumen_suggest_propose_sim(void* h, double now);       // -> created count
int lumen_suggest_decide(void* h, long long id, int idx, int accept, double now);
int lumen_suggest_decide_all(void* h, long long id, int accept, double now);
int lumen_suggest_apply(void* h, long long id, double now);
int lumen_suggest_undo(void* h, double now);
int lumen_suggest_pending(void* h);
int lumen_suggest_audit_count(void* h);
int lumen_suggest_teach_accepted(void* h);
int lumen_suggest_teach_rejected(void* h);
// Pipe-delimited rows: S|id|title|rationale|confPct|source|status
//                       D|id|idx|key|oldOrDash|new|decision|conflict0/1
int lumen_suggest_rows(void* h, char* buf, int len);
int lumen_suggest_state_text(void* h, char* buf, int len);
int lumen_suggest_last_error(void* h, char* buf, int len);
#ifdef __cplusplus
}
#endif

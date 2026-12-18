#pragma once
#ifdef __cplusplus
extern "C" {
#endif
// S29.03 C ABI over the explain journal. String getters return the needed
// length (excluding NUL); pass buf=NULL/cap=0 to size, then call again.
typedef struct lumen_explain lumen_explain;
lumen_explain* lumen_explain_create(int capacity);
void lumen_explain_destroy(lumen_explain*);
// Append deterministic labelled-SIM decisions. 0 ok.
int lumen_explain_seed_sim(lumen_explain*, int count);
long long lumen_explain_size(lumen_explain*);
long long lumen_explain_dropped(lumen_explain*);
long long lumen_explain_filtered(lumen_explain*);
long long lumen_explain_cursor_pos(lumen_explain*);   // -1 = none
long long lumen_explain_safety_clamps(lumen_explain*);
// Replay: dir +1/-1 step; jump to filtered pos. 0 ok.
int lumen_explain_step(lumen_explain*, int dir);
int lumen_explain_jump(lumen_explain*, int filtered_pos);
int lumen_explain_jump_latest(lumen_explain*);
// Filter by kind/section index (enum order in explain.hpp), -1 = any;
// clamps_only 0/1. 0 ok.
int lumen_explain_set_filter(lumen_explain*, int kind, int section, int clamps_only);
int lumen_explain_current_json(lumen_explain*, char* buf, int cap);
int lumen_explain_why_text(lumen_explain*, char* buf, int cap);
int lumen_explain_export_json(lumen_explain*, char* buf, int cap);
#ifdef __cplusplus
}
#endif

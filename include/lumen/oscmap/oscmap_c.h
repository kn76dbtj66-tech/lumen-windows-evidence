#pragma once
// Stable C ABI over lumen::oscmap::MappingTable for the QML/Python bridge.
// Virtual only: messages are structs, no socket is ever opened, no TX.
// All functions are null-safe; string outputs are NUL-terminated and
// truncated to the caller buffer. Return 1 on success, 0 on failure
// (see lumen_oscmap_last_error), counts return the count or -1.
#ifdef __cplusplus
extern "C" {
#endif

typedef struct lumen_oscmap_table lumen_oscmap_table;

lumen_oscmap_table* lumen_oscmap_create(void);
void lumen_oscmap_destroy(lumen_oscmap_table* table);

// kind: 0=fader 1=go 2=blackout 3=preset; curve: 0=linear 1=smoothstep
// 2=exponential. Validation is the core's (id/pattern/scale/duplicates).
int lumen_oscmap_add(lumen_oscmap_table* table, const char* id,
                     const char* pattern, int kind, const char* target,
                     unsigned int index, double out_min, double out_max,
                     int curve);
int lumen_oscmap_remove(lumen_oscmap_table* table, const char* id);
int lumen_oscmap_count(const lumen_oscmap_table* table);
int lumen_oscmap_conflict_count(const lumen_oscmap_table* table);

// Writes "id\tpattern\tkind\ttarget\tindex" for mapping i. Returns 1 if ok.
int lumen_oscmap_mapping_at(const lumen_oscmap_table* table, int i,
                            char* out, int cap);

// Snapshot/restore (core encode/decode) — the bridge's undo/redo currency.
int lumen_oscmap_encode(const lumen_oscmap_table* table, char* out, int cap);
int lumen_oscmap_decode(lumen_oscmap_table* table, const char* data);

// Dispatch one virtual message with a single float argument.
// On success writes the scaled value and "mapping_id\tkind\ttarget\tindex"
// to intent_out. Returns: 1 = intent produced, 0 = no match/rejected,
// -1 = conflict (intent_out lists conflicting ids), -2 = invalid message.
int lumen_oscmap_process(lumen_oscmap_table* table, const char* address,
                         double value, double* out_value,
                         char* intent_out, int cap);

const char* lumen_oscmap_last_error(const lumen_oscmap_table* table);

// Legacy demo probe (summary line): fills 7 doubles, returns 7.
int lumen_oscmap_demo(double* out, int cap);

#ifdef __cplusplus
}
#endif

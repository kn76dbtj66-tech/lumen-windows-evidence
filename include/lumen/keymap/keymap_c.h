/* LUMEN keymap C API — S02.05 (demo/virtual only, no physical output). */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
typedef struct lumen_keymap lumen_keymap_t;
lumen_keymap_t* lumen_keymap_create(void);
void lumen_keymap_destroy(lumen_keymap_t* h);
/* Seed defaults then run a self-check demo: reserved remap refused,
   conflicting remap refused, valid remap + sequence lookup, physical-output
   registration refused, encode/decode round-trip, undo. Returns 0 on success
   (all expectations met), negative on failure. Idempotent. */
int lumen_keymap_demo_run(lumen_keymap_t* h);
int lumen_keymap_action_count(const lumen_keymap_t* h);
int lumen_keymap_binding_count(const lumen_keymap_t* h);
int lumen_keymap_conflict_count(const lumen_keymap_t* h);
int lumen_keymap_sequence_count(const lumen_keymap_t* h);
int lumen_keymap_macro_safe_count(const lumen_keymap_t* h);
int lumen_keymap_reserved_rejected(const lumen_keymap_t* h);
int lumen_keymap_conflict_rejected(const lumen_keymap_t* h);
int lumen_keymap_physical_rejected(const lumen_keymap_t* h);
int lumen_keymap_remap_ok(const lumen_keymap_t* h);
int lumen_keymap_roundtrip_ok(const lumen_keymap_t* h);
int lumen_keymap_lookup_ok(const lumen_keymap_t* h);
/* Writes IT summary into buf; returns bytes written (excluding NUL) or -1. */
int lumen_keymap_summary(const lumen_keymap_t* h, char* buf, int cap);
#ifdef __cplusplus
}
#endif

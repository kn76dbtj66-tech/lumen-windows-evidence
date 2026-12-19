#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* S02.06 palette C ABI. Stateful session (Nova): index fed with real show
   entries (e.g. cueedit cues) or the labelled demo seed; search/nav over
   the core; dispatch = validated undoable intents (bridge executes
   select/recall/GO virtually, snapshot undo), confirmation gate,
   physical verbs BLOCKED, no output path (TX OFF). */
typedef struct lumen_palette lumen_palette;
lumen_palette* lumen_palette_create(void);
void lumen_palette_destroy(lumen_palette*);
/* Seed synthetic demo index, run IT search + keyboard nav + SIM dispatch +
   one blocked physical attempt. 0=ok. */
int lumen_palette_seed_demo(lumen_palette*);
int lumen_palette_entry_count(lumen_palette*);
int lumen_palette_kind_count(lumen_palette*, int kind); /* 0..6 fixture..action */
int lumen_palette_result_count(lumen_palette*);         /* last search */
int lumen_palette_top_score_milli(lumen_palette*);
int lumen_palette_selected_index(lumen_palette*);
int lumen_palette_intent_count(lumen_palette*);
int lumen_palette_blocked_count(lumen_palette*);
int lumen_palette_valid(lumen_palette*); /* seeded, intent ok, blocked>=1 */
/* Live entries: kind 0..6, aliases comma-separated. Returns AddError
   (0 ok, 1 empty-id, 2 bad-id, 3 empty-title, 4 duplicate, 5 bad-number),
   -1 on null/invalid kind. */
int lumen_palette_add_entry(lumen_palette*, const char* id, int kind,
    const char* title, const char* subtitle, const char* aliases_csv,
    int number, int enabled, int requires_confirmation);
/* Same, with an explicit per-entry default verb ("" = per-kind default),
   e.g. executor MAIN SEQ defaults to go_sim, blackout to toggle_sim. */
int lumen_palette_add_entry_ex(lumen_palette*, const char* id, int kind,
    const char* title, const char* subtitle, const char* aliases_csv,
    int number, int enabled, int requires_confirmation,
    const char* default_verb);
int lumen_palette_remove_entry(lumen_palette*, const char* id); /* 1/0 */
void lumen_palette_clear_entries(lumen_palette*);
/* Stateful search: updates results+selection, returns hit count, writes TSV
   lines score\tkind\tid\ttitle\tsubtitle\ttier\tmatched\tenabled\tverb. */
int lumen_palette_search(lumen_palette*, const char* query, char* buf, int cap);
int lumen_palette_select(lumen_palette*, int index);            /* 1/0 */
/* key: 0 up 1 down 2 pageup 3 pagedown 4 home 5 end; returns selected. */
int lumen_palette_nav(lumen_palette*, int key);
/* Dispatch validated intent: returns DispatchError (0 ok, 1 unknown,
   2 disabled, 3 unknown-verb, 4 blocked-physical, 5 needs-confirmation). */
int lumen_palette_dispatch(lumen_palette*, const char* entry_id,
                           const char* verb, int confirmed);
int lumen_palette_dispatch_selected(lumen_palette*, const char* verb,
                                    int confirmed);
int lumen_palette_has_pending(lumen_palette*);
int lumen_palette_pending_text(lumen_palette*, char* buf, int cap);
int lumen_palette_confirm_pending(lumen_palette*);  /* DispatchError */
int lumen_palette_cancel_pending(lumen_palette*);   /* 1/0 */
int lumen_palette_undo(lumen_palette*);             /* 1/0 */
int lumen_palette_redo(lumen_palette*);             /* 1/0 */
/* Retract newest intent, no redo left (bridge execution rollback). 1/0 */
int lumen_palette_retract_last(lumen_palette*);
int lumen_palette_can_undo(lumen_palette*);
int lumen_palette_can_redo(lumen_palette*);
int lumen_palette_undo_label(lumen_palette*, char* buf, int cap);
int lumen_palette_redo_label(lumen_palette*, char* buf, int cap);
int lumen_palette_last_error(lumen_palette*, char* buf, int cap);
/* Intent i as TSV seq\tentry_id\tkind\tverb\texplain; 1/0. */
int lumen_palette_intent_at(lumen_palette*, int i, char* buf, int cap);
/* Human summary into buf (NUL-terminated); bytes excl NUL. */
int lumen_palette_summary(lumen_palette*, char* buf, int cap);
#ifdef __cplusplus
}
#endif

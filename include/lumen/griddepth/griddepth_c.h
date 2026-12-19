#pragma once
/* C ABI over lumen::griddepth (S07.01 depth, patch2 spreadsheet in-memory probe). Stateful handle.
   call(op,a,b,c,num,out,cap): ops upsert(a=pipe id|name|purpose|policy|scope|description|universeCount|
   fillTargetPct|gapSlots|spareRows|confidenceFloorPct|columnCount|probeFixtures|probeBudgetMs|
   errorBudget|spanSlots|fillPasses|rowCache|confidencePct|freeCapPct|lockTimeoutS|
   fillPct|minHeadroomPct|slotCap|strictQuality|confirmRequired|allowWrap|outputEnabled|tags|note|locked|favorite|reserveSlots|autosave_s|fixtureCap|wrapRequired|fill_tier),
   generate(a=description,b=purpose), remove, duplicate(a,b), rename(a,b),
   move(a,num), lock/favorite(a,num), note(a,b),
   batch(a=ids csv,b=op,c=arg,num) -> counts,
   search(a=text,b=tag,num=sort|desc<<8|fav<<9|locked<<10) -> state json,
   report(num fmt), encode, snapshot, gen via preview/state, import(a,num policy),
   tpl-add(a,b,c) tpl-rename(a,b) tpl-remove(a) tpl-inst(a,b,c),
   saved-save(a,b) saved-apply(a) saved-delete(a), ai-read,
   propose(a=purpose,b=tags,num=energy|fav<<16), preview/apply/explain(a),
   teach(a=verdict,b=proposal), stage(a) intent only,
   output(num) ON refused. Return 1 ok / 0 fail. TX OFF. */
#ifdef __cplusplus
extern "C" {
#endif
typedef struct lumen_griddepth lumen_griddepth;
lumen_griddepth* lumen_griddepth_create(void);
void lumen_griddepth_destroy(lumen_griddepth* h);
int lumen_griddepth_call(lumen_griddepth* h, const char* op,
    const char* a, const char* b, const char* c, int num, char* out, int cap);
const char* lumen_griddepth_last_error(const lumen_griddepth* h);
#ifdef __cplusplus
}
#endif

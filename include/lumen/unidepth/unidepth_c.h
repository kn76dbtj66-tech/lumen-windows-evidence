#pragma once
/* C ABI over lumen::unidepth (M3.01 depth, session presence/locking/ltp-share probe). Stateful handle.
   call(op,a,b,c,num,out,cap): ops upsert(a=pipe id|name|mode|strategy|scope|description|probe_frames|
   parityTargetPct|changedTolerancePct|universes_count|confidenceFloorPct|frameIntervalMs|ltpShareX10|probeBudgetMs|
   channelsBudget|dirtyThreshold|htpShareX10|masterPct|confidencePct|mismatchCapPct|redundantShareX10|
   samplePct|minHeadroomPct|skippedCap|dirtyGuard|confirmRequired|allowBlackout|outputEnabled|tags|note|locked|favorite),
   generate(a=description,b=mode), remove, duplicate(a,b), rename(a,b),
   move(a,num), lock/favorite(a,num), note(a,b),
   batch(a=ids csv,b=op,c=arg,num) -> counts,
   search(a=text,b=tag,num=sort|desc<<8|fav<<9|locked<<10) -> state json,
   report(num fmt), encode, snapshot, decode(a), import(a,num strategy),
   tpl-add(a,b,c) tpl-rename(a,b) tpl-remove(a) tpl-inst(a,b,c),
   saved-save(a,b) saved-apply(a) saved-delete(a), ai-read,
   propose(a=mode,b=tags,num=energy|fav<<16), preview/apply/explain(a),
   teach(a=verdict,b=proposal), stage(a) intent only,
   output(num) ON refused. Return 1 ok / 0 fail. TX OFF. */
#ifdef __cplusplus
extern "C" {
#endif
typedef struct lumen_unidepth lumen_unidepth;
lumen_unidepth* lumen_unidepth_create(void);
void lumen_unidepth_destroy(lumen_unidepth* h);
int lumen_unidepth_call(lumen_unidepth* h, const char* op,
    const char* a, const char* b, const char* c, int num, char* out, int cap);
const char* lumen_unidepth_last_error(const lumen_unidepth* h);
#ifdef __cplusplus
}
#endif

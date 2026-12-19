#pragma once
/* C ABI over lumen::learndepth (S24.04 depth, midi Parser/Surface probe). Stateful handle.
   call(op,a,b,c,num,out,cap): ops upsert(a=pipe id|name|mode|strategy|scope|description|probe_messages|
   appliedTargetPct|ignoredTolerancePct|controls_count|confidenceFloorPct|echoWindowMs|conflictX10|probeBudgetMs|
   opsBudget|learnTimeoutMs|sysexX10|resyncSec|confidencePct|droppedCapPct|deadbandX10|
   samplePct|minHeadroomPct|untestedCap|echoSuppress|confirmRequired|allowFeedback|outputEnabled|tags|note|locked|favorite),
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
typedef struct lumen_learndepth lumen_learndepth;
lumen_learndepth* lumen_learndepth_create(void);
void lumen_learndepth_destroy(lumen_learndepth* h);
int lumen_learndepth_call(lumen_learndepth* h, const char* op,
    const char* a, const char* b, const char* c, int num, char* out, int cap);
const char* lumen_learndepth_last_error(const lumen_learndepth* h);
#ifdef __cplusplus
}
#endif

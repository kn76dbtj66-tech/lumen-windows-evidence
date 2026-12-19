#pragma once
/* C ABI over lumen::handdepth (S41.03 depth, converse2 handoff in-memory probe). Stateful handle.
   call(op,a,b,c,num,out,cap): ops upsert(a=pipe id|name|purpose|policy|scope|description|goalCount|
   confidenceTargetPct|safetyMarginPct|spareCues|confidenceFloorPct|constraintCount|probeTurns|probeBudgetMs|
   warningBudget|ttlSpan|repairPasses|intentCache|confidencePct|warningCapPct|confirmTimeoutS|
   handoffPct|minHeadroomPct|cueCap|strictGate|confirmRequired|allowTakecontrol|outputEnabled|tags|note|locked|favorite|reserveIntents|autosave_s|groupCap|takecontrolRequired|control_tier),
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
typedef struct lumen_handdepth lumen_handdepth;
lumen_handdepth* lumen_handdepth_create(void);
void lumen_handdepth_destroy(lumen_handdepth* h);
int lumen_handdepth_call(lumen_handdepth* h, const char* op,
    const char* a, const char* b, const char* c, int num, char* out, int cap);
const char* lumen_handdepth_last_error(const lumen_handdepth* h);
#ifdef __cplusplus
}
#endif

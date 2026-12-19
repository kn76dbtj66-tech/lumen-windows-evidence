#pragma once
/* C ABI over lumen::netreddepth (S24.06 depth, dual-path SIM). Stateful handle.
   call(op,a,b,c,num,out,cap): ops upsert(a=pipe id|name|purpose|policy|scope|description|universes|
   acceptTargetPct|lossTolerancePct|eventHistory|confidenceFloorPct|paths|probeTicks|simBudgetMs|
   loop_detectedBudget|hysteresisX10|fault_steps|dedupeWindow|confidencePct|dropCapPct|holdoffMs|
   samplePct|minHeadroomPct|dropCap|auto_preference|confirmRequired|allowFailover|outputEnabled|tags|note|locked|favorite),
   generate(a=description,b=purpose), remove, duplicate(a,b), rename(a,b),
   move(a,num), lock/favorite(a,num), note(a,b),
   batch(a=ids csv,b=op,c=arg,num) -> counts,
   search(a=text,b=tag,num=sort|desc<<8|fav<<9|locked<<10) -> state json,
   report(num fmt), encode, snapshot, decode(a), import(a,num policy),
   tpl-add(a,b,c) tpl-rename(a,b) tpl-remove(a) tpl-inst(a,b,c),
   saved-save(a,b) saved-apply(a) saved-delete(a), ai-read,
   propose(a=purpose,b=tags,num=energy|fav<<16), preview/apply/explain(a),
   teach(a=verdict,b=proposal), stage(a) intent only,
   output(num) ON refused. Return 1 ok / 0 fail. TX OFF. */
#ifdef __cplusplus
extern "C" {
#endif
typedef struct lumen_netreddepth lumen_netreddepth;
lumen_netreddepth* lumen_netreddepth_create(void);
void lumen_netreddepth_destroy(lumen_netreddepth* h);
int lumen_netreddepth_call(lumen_netreddepth* h, const char* op,
    const char* a, const char* b, const char* c, int num, char* out, int cap);
const char* lumen_netreddepth_last_error(const lumen_netreddepth* h);
#ifdef __cplusplus
}
#endif

#pragma once
/* C ABI over lumen::sacnrxdepth (S24.02 depth, listen-only). Stateful handle.
   call(op,a,b,c,num,out,cap): ops upsert(a=pipe id|name|purpose|policy|scope|description|universes|
   acceptTargetPct|lossTolerancePct|eventHistory|confidenceFloorPct|sources|probeFrames|ingestBudgetMs|
   malformedBudget|basePriority|expire_steps|receiverCache|confidencePct|dropCapPct|sourceTimeoutMs|
   samplePct|minHeadroomPct|dropCap|strict_sequence|confirmRequired|allowExpire|outputEnabled|tags|note|locked|favorite),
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
typedef struct lumen_sacnrxdepth lumen_sacnrxdepth;
lumen_sacnrxdepth* lumen_sacnrxdepth_create(void);
void lumen_sacnrxdepth_destroy(lumen_sacnrxdepth* h);
int lumen_sacnrxdepth_call(lumen_sacnrxdepth* h, const char* op,
    const char* a, const char* b, const char* c, int num, char* out, int cap);
const char* lumen_sacnrxdepth_last_error(const lumen_sacnrxdepth* h);
#ifdef __cplusplus
}
#endif

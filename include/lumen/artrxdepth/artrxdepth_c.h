#pragma once
/* C ABI over lumen::artrxdepth (S24.01 depth, listen-only). Stateful handle.
   call(op,a,b,c,num,out,cap): ops upsert(a=pipe id|name|purpose|policy|scope|description|universes|
   acceptTargetPct|lossTolerancePct|eventHistory|confidenceFloorPct|sources|probeFrames|ingestBudgetMs|
   malformedBudget|primarySharePct|tick_steps|monitorCache|confidencePct|dropCapPct|discoveryTtlS|
   samplePct|minHeadroomPct|dropCap|strict_sequence|confirmRequired|allowDiscovery|outputEnabled|tags|note|locked|favorite),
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
typedef struct lumen_artrxdepth lumen_artrxdepth;
lumen_artrxdepth* lumen_artrxdepth_create(void);
void lumen_artrxdepth_destroy(lumen_artrxdepth* h);
int lumen_artrxdepth_call(lumen_artrxdepth* h, const char* op,
    const char* a, const char* b, const char* c, int num, char* out, int cap);
const char* lumen_artrxdepth_last_error(const lumen_artrxdepth* h);
#ifdef __cplusplus
}
#endif

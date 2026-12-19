#pragma once
/* C ABI over lumen::viddepth (S20.01 depth). Stateful handle.
   call(op,a,b,c,num,out,cap): ops upsert(a=pipe id|name|purpose|source|pipeline|description|layers|
   qualityPct|keySoftnessPct|bufferFrames|confidenceFloorPct|outputs|probeFrames|frameBudgetMs|
   nodeBudget|blendPct|retries|cacheFrames|confidencePct|dropCapPct|cacheTtlS|
   scalePct|minHeadroomPct|dropCap|vsync|confirmRequired|allowStub|outputEnabled|tags|note|locked|favorite),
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
typedef struct lumen_viddepth lumen_viddepth;
lumen_viddepth* lumen_viddepth_create(void);
void lumen_viddepth_destroy(lumen_viddepth* h);
int lumen_viddepth_call(lumen_viddepth* h, const char* op,
    const char* a, const char* b, const char* c, int num, char* out, int cap);
const char* lumen_viddepth_last_error(const lumen_viddepth* h);
#ifdef __cplusplus
}
#endif

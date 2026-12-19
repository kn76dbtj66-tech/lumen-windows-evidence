#pragma once
/* C ABI over lumen::pixdepth (S19.02 depth, led2 pixel_map+pixel_patch probe). Stateful handle.
   call(op,a,b,c,num,out,cap): ops upsert(a=pipe id|name|purpose|policy|scope|description|fixtures|
   assignedTargetPct|emptyTolerancePct|genCount|confidenceFloorPct|universes|probeSteps|probeBudgetMs|
   channelBudget|gammaX1000|swapSteps|cellWindow|confidencePct|overlapCapPct|frameMs|
   samplePct|minHeadroomPct|uncoveredCap|serpentine|confirmRequired|allowSource|outputEnabled|tags|note|locked|favorite),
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
typedef struct lumen_pixdepth lumen_pixdepth;
lumen_pixdepth* lumen_pixdepth_create(void);
void lumen_pixdepth_destroy(lumen_pixdepth* h);
int lumen_pixdepth_call(lumen_pixdepth* h, const char* op,
    const char* a, const char* b, const char* c, int num, char* out, int cap);
const char* lumen_pixdepth_last_error(const lumen_pixdepth* h);
#ifdef __cplusplus
}
#endif

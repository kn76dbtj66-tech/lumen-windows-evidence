#pragma once
/* C ABI over lumen::gendepth (S20.05 depth, genvis in-memory probe). Stateful handle.
   call(op,a,b,c,num,out,cap): ops upsert(a=pipe id|name|purpose|policy|scope|description|layers|
   energyTargetPct|reactivityPct|trailFrames|confidenceFloorPct|bands|simFrames|simBudgetMs|
   darkBudget|widthPx|blendSteps|frameCache|confidencePct|darkCapPct|holdSeconds|
   brightnessPct|minHeadroomPct|pixelCap|strictQuality|confirmRequired|allowFlash|outputEnabled|tags|note|locked|favorite|heightPx|fps|particleCount|beatRequired|palette),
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
typedef struct lumen_gendepth lumen_gendepth;
lumen_gendepth* lumen_gendepth_create(void);
void lumen_gendepth_destroy(lumen_gendepth* h);
int lumen_gendepth_call(lumen_gendepth* h, const char* op,
    const char* a, const char* b, const char* c, int num, char* out, int cap);
const char* lumen_gendepth_last_error(const lumen_gendepth* h);
#ifdef __cplusplus
}
#endif

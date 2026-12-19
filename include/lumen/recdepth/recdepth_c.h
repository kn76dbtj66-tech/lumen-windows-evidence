#pragma once
/* C ABI over lumen::recdepth (S17.07 depth, stagecapture triangulation probe). Stateful handle.
   call(op,a,b,c,num,out,cap): ops upsert(a=pipe id|name|mode|layout|reference|description|probe_points|
   resolvedTargetPct|residualTolerancePct|cameras|confidenceFloorPct|baselineX10|noisePxX10|probeBudgetMs|
   opsBudget|errorCapMm|outlierCapX10|references|confidencePct|unresolvedCapPct|distanceX10|
   samplePct|minHeadroomPct|untestedCap|scaleRequired|confirmRequired|allowExport|outputEnabled|tags|note|locked|favorite),
   generate(a=description,b=mode), remove, duplicate(a,b), rename(a,b),
   move(a,num), lock/favorite(a,num), note(a,b),
   batch(a=ids csv,b=op,c=arg,num) -> counts,
   search(a=text,b=tag,num=sort|desc<<8|fav<<9|locked<<10) -> state json,
   report(num fmt), encode, snapshot, decode(a), import(a,num layout),
   tpl-add(a,b,c) tpl-rename(a,b) tpl-remove(a) tpl-inst(a,b,c),
   saved-save(a,b) saved-apply(a) saved-delete(a), ai-read,
   propose(a=mode,b=tags,num=energy|fav<<16), preview/apply/explain(a),
   teach(a=verdict,b=proposal), stage(a) intent only,
   output(num) ON refused. Return 1 ok / 0 fail. TX OFF. */
#ifdef __cplusplus
extern "C" {
#endif
typedef struct lumen_recdepth lumen_recdepth;
lumen_recdepth* lumen_recdepth_create(void);
void lumen_recdepth_destroy(lumen_recdepth* h);
int lumen_recdepth_call(lumen_recdepth* h, const char* op,
    const char* a, const char* b, const char* c, int num, char* out, int cap);
const char* lumen_recdepth_last_error(const lumen_recdepth* h);
#ifdef __cplusplus
}
#endif

#pragma once
/* C ABI over lumen::arcdepth (S29.06 depth, audio6+director4 setlist probe). Stateful handle.
   call(op,a,b,c,num,out,cap): ops upsert(a=pipe id|name|mode|strategy|scope|description|songs|
   adherenceTargetPct|transitionTolerancePct|acts|confidenceFloorPct|peakSongs|twooptPasses|probeBudgetMs|
   opsBudget|energyWeightX1000|encoreSongs|durationTargetMin|confidencePct|conflictCapPct|transitionGapSec|
   samplePct|minHeadroomPct|untestedCap|fatigueGuard|confirmRequired|allowResequence|outputEnabled|tags|note|locked|favorite),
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
typedef struct lumen_arcdepth lumen_arcdepth;
lumen_arcdepth* lumen_arcdepth_create(void);
void lumen_arcdepth_destroy(lumen_arcdepth* h);
int lumen_arcdepth_call(lumen_arcdepth* h, const char* op,
    const char* a, const char* b, const char* c, int num, char* out, int cap);
const char* lumen_arcdepth_last_error(const lumen_arcdepth* h);
#ifdef __cplusplus
}
#endif

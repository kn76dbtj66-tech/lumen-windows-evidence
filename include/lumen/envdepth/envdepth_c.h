#pragma once
/* C ABI over lumen::envdepth (S29.04 depth, director2+safety2+envelope safety probe). Stateful handle.
   call(op,a,b,c,num,out,cap): ops upsert(a=pipe id|name|mode|strategy|scope|description|probe_intents|
   safetyTargetPct|clampTolerancePct|zones|confidenceFloorPct|flashBudgetMin|risePerSecX10|probeBudgetMs|
   opsBudget|intensityCapX1000|strobeCapX10|staleAfterSec|confidencePct|violationCapPct|cooldownSec|
   samplePct|minHeadroomPct|untestedCap|photosensitiveGuard|confirmRequired|allowStrobe|outputEnabled|tags|note|locked|favorite),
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
typedef struct lumen_envdepth lumen_envdepth;
lumen_envdepth* lumen_envdepth_create(void);
void lumen_envdepth_destroy(lumen_envdepth* h);
int lumen_envdepth_call(lumen_envdepth* h, const char* op,
    const char* a, const char* b, const char* c, int num, char* out, int cap);
const char* lumen_envdepth_last_error(const lumen_envdepth* h);
#ifdef __cplusplus
}
#endif

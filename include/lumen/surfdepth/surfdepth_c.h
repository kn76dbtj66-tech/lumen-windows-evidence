#pragma once
/* C ABI over lumen::surfdepth (S13.02 depth, surfmap+midisurf probe). Stateful handle.
   call(op,a,b,c,num,out,cap): ops upsert(a=pipe id|name|purpose|policy|scope|description|surfaces|
   mappedTargetPct|unmappedTolerancePct|pages|confidenceFloorPct|banks|probeSteps|probeBudgetMs|
   bindingBudget|deadbandX1000|learnSteps|controlWindow|confidencePct|conflictCapPct|feedbackMs|
   samplePct|minHeadroomPct|uncoveredCap|pickup|confirmRequired|allowFeedback|outputEnabled|tags|note|locked|favorite),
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
typedef struct lumen_surfdepth lumen_surfdepth;
lumen_surfdepth* lumen_surfdepth_create(void);
void lumen_surfdepth_destroy(lumen_surfdepth* h);
int lumen_surfdepth_call(lumen_surfdepth* h, const char* op,
    const char* a, const char* b, const char* c, int num, char* out, int cap);
const char* lumen_surfdepth_last_error(const lumen_surfdepth* h);
#ifdef __cplusplus
}
#endif

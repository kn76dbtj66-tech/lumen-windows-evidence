#pragma once
/* C ABI over lumen::adaptdepth (S39.01 depth, hal/hal2/hal3 adapter-registry probe). Stateful handle.
   call(op,a,b,c,num,out,cap): ops upsert(a=pipe id|name|purpose|kind|transport|description|probe_devices|
   matchTargetPct|ambiguousCapPct|ports|confidenceFloorPct|refreshHz|slots|probeBudgetMs|
   opsBudget|latencyCapMsX10|unknownCapX10|universes|confidencePct|unmatchedCapPct|breakUs|
   samplePct|minHeadroomPct|untestedCap|manualConfirm|confirmRequired|allowExport|outputEnabled|tags|note|locked|favorite),
   generate(a=description,b=purpose), remove, duplicate(a,b), rename(a,b),
   move(a,num), lock/favorite(a,num), note(a,b),
   batch(a=ids csv,b=op,c=arg,num) -> counts,
   search(a=text,b=tag,num=sort|desc<<8|fav<<9|locked<<10) -> state json,
   report(num fmt), encode, snapshot, decode(a), import(a,num layout),
   tpl-add(a,b,c) tpl-rename(a,b) tpl-remove(a) tpl-inst(a,b,c),
   saved-save(a,b) saved-apply(a) saved-delete(a), ai-read,
   propose(a=purpose,b=tags,num=energy|fav<<16), preview/apply/explain(a),
   teach(a=verdict,b=proposal), stage(a) intent only,
   output(num) ON refused. Return 1 ok / 0 fail. TX OFF. */
#ifdef __cplusplus
extern "C" {
#endif
typedef struct lumen_adaptdepth lumen_adaptdepth;
lumen_adaptdepth* lumen_adaptdepth_create(void);
void lumen_adaptdepth_destroy(lumen_adaptdepth* h);
int lumen_adaptdepth_call(lumen_adaptdepth* h, const char* op,
    const char* a, const char* b, const char* c, int num, char* out, int cap);
const char* lumen_adaptdepth_last_error(const lumen_adaptdepth* h);
#ifdef __cplusplus
}
#endif

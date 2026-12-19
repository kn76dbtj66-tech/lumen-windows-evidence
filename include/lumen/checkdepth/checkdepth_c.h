#pragma once
/* C ABI over lumen::checkdepth (S30.03 depth, rigcheck diagnostics/checklist in-memory probe). Stateful handle.
   call(op,a,b,c,num,out,cap): ops upsert(a=pipe id|name|purpose|policy|scope|description|universeCount|
   passTargetPct|voltageMarginPct|spareChecks|confidenceFloorPct|categoryCount|probeFixtures|probeBudgetMs|
   blockerBudget|ruleSpan|recheckPasses|issueCache|confidencePct|warningCapPct|signoffTimeoutS|
   checkPct|minHeadroomPct|issueCap|strictGate|confirmRequired|allowWaiver|outputEnabled|tags|note|locked|favorite|reserveChecks|autosave_s|fixtureCap|waiverRequired|severity_tier),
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
typedef struct lumen_checkdepth lumen_checkdepth;
lumen_checkdepth* lumen_checkdepth_create(void);
void lumen_checkdepth_destroy(lumen_checkdepth* h);
int lumen_checkdepth_call(lumen_checkdepth* h, const char* op,
    const char* a, const char* b, const char* c, int num, char* out, int cap);
const char* lumen_checkdepth_last_error(const lumen_checkdepth* h);
#ifdef __cplusplus
}
#endif

#pragma once
/* C ABI over lumen::plistdepth (S20.02 depth). Stateful handle.
   call(op,a,b,c,num,out,cap): ops upsert(a=pipe id|name|mode|proxy|clipCap|durationBudgetS|
   crossfadeMs|preloadClips|missingCap|layerCap|titleCap|codecCount|cpuLoadPct|complexityPct|confidencePct|
   rightsFlag|decoderPresent|gaplessFlag|outputEnabled|tags|note|locked|favorite|clipsEscaped), remove, duplicate(a,b), rename(a,b),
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
typedef struct lumen_plistdepth lumen_plistdepth;
lumen_plistdepth* lumen_plistdepth_create(void);
void lumen_plistdepth_destroy(lumen_plistdepth* h);
int lumen_plistdepth_call(lumen_plistdepth* h, const char* op,
    const char* a, const char* b, const char* c, int num, char* out, int cap);
const char* lumen_plistdepth_last_error(const lumen_plistdepth* h);
#ifdef __cplusplus
}
#endif

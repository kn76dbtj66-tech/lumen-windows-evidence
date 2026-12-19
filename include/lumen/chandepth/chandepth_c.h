#pragma once
/* C ABI over lumen::chandepth (S06.01 depth). Stateful handle.
   call(op,a,b,c,num,out,cap): ops upsert(a=pipe id|name|kind|snap|attribute|fixtureType|channel|bitDepth|probe|fixtureRefs|cueRefs|presetRefs|functions(label:lo-hi[@snap][#notes];...)|tags|note|locked|favorite), remove, duplicate(a,b), rename(a,b),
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
typedef struct lumen_chandepth lumen_chandepth;
lumen_chandepth* lumen_chandepth_create(void);
void lumen_chandepth_destroy(lumen_chandepth* h);
int lumen_chandepth_call(lumen_chandepth* h, const char* op,
    const char* a, const char* b, const char* c, int num, char* out, int cap);
const char* lumen_chandepth_last_error(const lumen_chandepth* h);
#ifdef __cplusplus
}
#endif

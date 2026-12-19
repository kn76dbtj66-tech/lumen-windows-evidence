#pragma once
/* C ABI over lumen::fxnodedepth (S15.01 depth). Stateful handle.
   call(op,a,b,c,num,out,cap): ops upsert(a=pipe id|name|purpose|
   fixtures|base|rateX100|energy|tags|note|locked|favorite|graphEsc
   (graphEsc empty = keep existing/demo graph)), remove,
   duplicate(a,b), rename(a,b), move(a,num), lock/favorite(a,num),
   note(a,b), batch(a=ids csv,b=op,c=arg,num) -> counts,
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
typedef struct lumen_fxnodedepth lumen_fxnodedepth;
lumen_fxnodedepth* lumen_fxnodedepth_create(void);
void lumen_fxnodedepth_destroy(lumen_fxnodedepth* h);
int lumen_fxnodedepth_call(lumen_fxnodedepth* h, const char* op,
    const char* a, const char* b, const char* c, int num, char* out, int cap);
const char* lumen_fxnodedepth_last_error(const lumen_fxnodedepth* h);
#ifdef __cplusplus
}
#endif

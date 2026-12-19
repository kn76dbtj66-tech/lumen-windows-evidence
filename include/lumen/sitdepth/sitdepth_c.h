#pragma once
/* C ABI over lumen::sitdepth (S41.02 depth). Stateful handle.
   call(op,a,b,c,num,out,cap): ops upsert(a=pipe id|name|kind|phase|
   venue|audience|mood|section|fixtures|universes|executors|energy|
   capPct|strobeX10|bpm|audienceSize|ageS|ttlS|confidence|
   minConfidence|outputEnabled|constraints|tags|note|locked|favorite),
   remove, duplicate(a,b), rename(a,b), move(a,num),
   lock/favorite(a,num), note(a,b),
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
typedef struct lumen_sitdepth lumen_sitdepth;
lumen_sitdepth* lumen_sitdepth_create(void);
void lumen_sitdepth_destroy(lumen_sitdepth* h);
int lumen_sitdepth_call(lumen_sitdepth* h, const char* op,
    const char* a, const char* b, const char* c, int num, char* out, int cap);
const char* lumen_sitdepth_last_error(const lumen_sitdepth* h);
#ifdef __cplusplus
}
#endif

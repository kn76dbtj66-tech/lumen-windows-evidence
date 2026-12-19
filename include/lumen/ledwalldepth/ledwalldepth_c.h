#pragma once
/* C ABI over lumen::ledwalldepth (S19.01 depth CP424). Stateful handle.
   call(op,a,b,c,num,out,cap): ops upsert(a=codec wall line fields via
   pipe list id|name|cols|rows|pw|ph|pitchX100|processor|ports|cap|
   brightness|refresh|bit|serp|tags|note), remove, duplicate(a,b),
   rename(a,b), move(a,num), lock/favorite(a,num), note(a,b),
   batch(a=ids csv,b=op,c=arg,num) -> out counts, search(a=text,b=tag,
   num=sort|desc<<8|fav<<9|locked<<10) -> state json, report(num fmt),
   encode, snapshot, decode(a), import(a,num policy) -> counts,
   tpl-add(a,b,c) tpl-rename(a,b) tpl-remove(a) tpl-inst(a,b,c),
   saved-save(a,b) saved-apply(a)->query saved-delete(a),
   ai-read, propose(a=purpose,b=tags,num=energy|fav<<16) -> proposal
   codec line + score, preview(a=proposal line), apply(a=proposal line),
   teach(a=verdict,b=proposal line), explain(a=proposal line),
   stage(a), output(num) ON refused. Return 1 ok / 0 fail (last_error).
   Plan/preview only, TX OFF. */
#ifdef __cplusplus
extern "C" {
#endif
typedef struct lumen_ledwalldepth lumen_ledwalldepth;
lumen_ledwalldepth* lumen_ledwalldepth_create(void);
void lumen_ledwalldepth_destroy(lumen_ledwalldepth* h);
int lumen_ledwalldepth_call(lumen_ledwalldepth* h, const char* op,
    const char* a, const char* b, const char* c, int num, char* out, int cap);
const char* lumen_ledwalldepth_last_error(const lumen_ledwalldepth* h);
#ifdef __cplusplus
}
#endif

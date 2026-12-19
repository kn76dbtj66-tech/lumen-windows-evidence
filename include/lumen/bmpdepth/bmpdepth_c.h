#pragma once
/* C ABI over lumen::bmpdepth (S14.05 depth). Stateful handle.
   call(op,a,b,c,num,out,cap): ops upsert(a=pipe id|name|mode|policy|gridCols|gridRows|
   widthPx|heightPx|frames|paletteColors|fps|cells|thresholdPct|opacityPct|contrastPct|
   bilinearFlag|tileFlag|animateFlag|outputEnabled|tags|note|locked|favorite|textEscaped|seed|
   brightness|gamma|zoom|rotation|scroll|hue|wrap|dither), remove, duplicate(a,b), rename(a,b),
   move(a,num), lock/favorite(a,num), note(a,b),
   batch(a=ids csv,b=op,c=arg,num) -> counts,
   search(a=text,b=tag,num=sort|desc<<8|fav<<9|locked<<10) -> state json,
   report(num fmt), encode, snapshot, decode(a), import(a,num policy),
   tpl-add(a,b,c) tpl-rename(a,b) tpl-remove(a) tpl-inst(a,b,c),
   saved-save(a,b) saved-apply(a) saved-delete(a), ai-read,
   propose(a=purpose,b=tags,num=energy|fav<<16), generate(a=description IT/EN),
   preview/apply/explain(a), teach(a=verdict,b=proposal), stage(a) intent only,
   output(num) ON refused. Return 1 ok / 0 fail. TX OFF. */
#ifdef __cplusplus
extern "C" {
#endif
typedef struct lumen_bmpdepth lumen_bmpdepth;
lumen_bmpdepth* lumen_bmpdepth_create(void);
void lumen_bmpdepth_destroy(lumen_bmpdepth* h);
int lumen_bmpdepth_call(lumen_bmpdepth* h, const char* op,
    const char* a, const char* b, const char* c, int num, char* out, int cap);
const char* lumen_bmpdepth_last_error(const lumen_bmpdepth* h);
#ifdef __cplusplus
}
#endif

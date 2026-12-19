#pragma once
/* C ABI over lumen::camdepth (M8.01 depth). Stateful handle.
   call(op,a,b,c,num,out,cap): ops upsert(a=pipe id|name|scene|rig|lookMode|description|fovDeg|azimuthDeg|
   smoothingPct|keyframeCount|speedPct|durationMs|loopDelayMs|radiusMX10|
   fixtureCount|maxAngularX10|keepoutCount|qualityPct|outputEnabled|tags|note|locked|favorite),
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
typedef struct lumen_camdepth lumen_camdepth;
lumen_camdepth* lumen_camdepth_create(void);
void lumen_camdepth_destroy(lumen_camdepth* h);
int lumen_camdepth_call(lumen_camdepth* h, const char* op,
    const char* a, const char* b, const char* c, int num, char* out, int cap);
const char* lumen_camdepth_last_error(const lumen_camdepth* h);
#ifdef __cplusplus
}
#endif

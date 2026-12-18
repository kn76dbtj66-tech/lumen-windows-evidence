// S14.04 fxstop C ABI (Vega). Virtual only.
#include "lumen/fxstop/fxstop.hpp"
#include "lumen/fxstop/fxstop_c.h"
#include <cstring>
#include <string>

struct lumen_fxstop { lumen::fxstop::Engine eng; };
using lumen::fxstop::State;

static int copyOut(const std::string& s, char* buf, int cap) {
    if (!buf || cap <= 0) return -1;
    std::size_t n = s.size() < std::size_t(cap - 1) ? s.size()
                                                     : std::size_t(cap - 1);
    std::memcpy(buf, s.data(), n);
    buf[n] = '\0';
    return int(n);
}

extern "C" {
lumen_fxstop* lumen_fxstop_create(void) { return new lumen_fxstop(); }
void lumen_fxstop_destroy(lumen_fxstop* p) { delete p; }
int lumen_fxstop_seed_demo(lumen_fxstop* p) {
    if (!p) return -1;
    p->eng.seedDemo();
    return 0;
}
int lumen_fxstop_demo_step(lumen_fxstop* p) {
    return p ? p->eng.demoStep() : -1;
}
int lumen_fxstop_demo_stage(lumen_fxstop* p) {
    return p ? p->eng.demoStage() : -1;
}
int lumen_fxstop_advance(lumen_fxstop* p, int dt_ms) {
    return (p && p->eng.advance(dt_ms)) ? 0 : -1;
}
int lumen_fxstop_effect_count(lumen_fxstop* p) {
    return p ? int(p->eng.effects().size()) : -1;
}
int lumen_fxstop_count_state(lumen_fxstop* p, int state) {
    if (!p || state < 0 || state > 4) return -1;
    return p->eng.count(static_cast<State>(state));
}
int lumen_fxstop_clock_ms(lumen_fxstop* p) {
    return p ? int(p->eng.clockMs()) : -1;
}
int lumen_fxstop_summary(lumen_fxstop* p, char* buf, int cap) {
    return p ? copyOut(p->eng.summary(), buf, cap) : -1;
}
int lumen_fxstop_encode(lumen_fxstop* p, char* buf, int cap) {
    return p ? copyOut(p->eng.encode(), buf, cap) : -1;
}
int lumen_fxstop_decode(lumen_fxstop* p, const char* text) {
    return (p && text && p->eng.decode(text)) ? 0 : -1;
}
}  // extern "C"

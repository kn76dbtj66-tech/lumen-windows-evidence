#include "lumen/explain/explain.hpp"
#include "lumen/explain/explain_c.h"
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::explain;
struct lumen_explain { Journal j; explicit lumen_explain(int c) : j(c > 0 ? (std::size_t)c : 512) {} };
namespace {
int put(const std::string& s, char* buf, int cap) {
    if (buf && cap > (int)s.size()) std::memcpy(buf, s.c_str(), s.size() + 1);
    return (int)s.size();
}
}  // namespace
extern "C" {
lumen_explain* lumen_explain_create(int capacity) { return new lumen_explain(capacity); }
void lumen_explain_destroy(lumen_explain* p) { delete p; }
int lumen_explain_seed_sim(lumen_explain* p, int count) {
    return (p && count > 0 && p->j.seedSimulated((std::size_t)count) == Error::None) ? 0 : 1;
}
long long lumen_explain_size(lumen_explain* p) { return p ? (long long)p->j.size() : 0; }
long long lumen_explain_dropped(lumen_explain* p) { return p ? (long long)p->j.dropped() : 0; }
long long lumen_explain_filtered(lumen_explain* p) { return p ? (long long)p->j.filteredCount() : 0; }
long long lumen_explain_cursor_pos(lumen_explain* p) { return p ? (long long)p->j.cursorPos() : -1; }
long long lumen_explain_safety_clamps(lumen_explain* p) { return p ? (long long)p->j.stats().safetyClamps : 0; }
int lumen_explain_step(lumen_explain* p, int dir) {
    if (!p || dir == 0) return 1;
    return (dir > 0 ? p->j.stepForward() : p->j.stepBack()) == Error::None ? 0 : 1;
}
int lumen_explain_jump(lumen_explain* p, int pos) {
    return (p && pos >= 0 && p->j.jumpToFiltered((std::size_t)pos) == Error::None) ? 0 : 1;
}
int lumen_explain_jump_latest(lumen_explain* p) {
    return (p && p->j.jumpToLatest() == Error::None) ? 0 : 1;
}
int lumen_explain_set_filter(lumen_explain* p, int kind, int section, int clamps_only) {
    if (!p || kind < -1 || kind > 5 || section < -1 || section > 6) return 1;
    Filter f;
    if (kind >= 0) f.kind = (Kind)kind;
    if (section >= 0) f.section = (Section)section;
    f.safetyClampsOnly = clamps_only != 0;
    return p->j.setFilter(f) == Error::None ? 0 : 1;
}
int lumen_explain_current_json(lumen_explain* p, char* buf, int cap) {
    if (!p) return -1;
    Decision d;
    if (p->j.current(d) != Error::None) return put("{}", buf, cap);
    return put(p->j.decisionJson(d), buf, cap);
}
int lumen_explain_why_text(lumen_explain* p, char* buf, int cap) {
    if (!p) return -1;
    Explanation ex;
    if (p->j.explainCurrent(ex) != Error::None) return put("", buf, cap);
    std::string s = ex.summary + "\nTop factors:";
    for (const auto& f : ex.topFactors) {
        char b[160];
        std::snprintf(b, sizeof b, "\n  %s %+.3f (%s)", f.name.c_str(),
                      f.contribution, f.detail.c_str());
        s += b;
    }
    for (const auto& n : ex.constraintNotes) s += "\n" + n;
    s += "\nCounterfactual: " + ex.counterfactual;
    return put(s, buf, cap);
}
int lumen_explain_export_json(lumen_explain* p, char* buf, int cap) {
    return p ? put(p->j.exportJson(), buf, cap) : -1;
}
}

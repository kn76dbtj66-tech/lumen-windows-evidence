#include "lumen/annotate/annotate.hpp"
#include "lumen/annotate/annotate_c.h"
#include <cmath>
#include <cstring>
struct lumen_annotate { lumen::annotate::Store store; };
using namespace lumen::annotate;
extern "C" {
lumen_annotate* lumen_annotate_create(void) { return new lumen_annotate(); }
void lumen_annotate_destroy(lumen_annotate* p) { delete p; }
long long lumen_annotate_add(lumen_annotate* p, double start, double end, int kind,
                             const char* label, const char* author, int rating,
                             const char* color) {
    if (!p || !label || kind < 0 || kind > 1) return -15;  // InvalidArgument
    Annotation a;
    a.startSec = start; a.endSec = end;
    a.kind = kind == 1 ? Kind::Section : Kind::Look;
    a.label = label; a.author = author ? author : "";
    a.rating = rating; a.color = color ? color : "#6366f1";
    std::uint64_t id = 0;
    Error e = p->store.add(a, &id);
    return e == Error::None ? static_cast<long long>(id)
                            : -static_cast<long long>(e);
}
int lumen_annotate_remove(lumen_annotate* p, long long id) {
    return p ? static_cast<int>(p->store.remove(static_cast<std::uint64_t>(id))) : 15;
}
int lumen_annotate_undo(lumen_annotate* p) {
    return p ? static_cast<int>(p->store.undo()) : 15;
}
int lumen_annotate_redo(lumen_annotate* p) {
    return p ? static_cast<int>(p->store.redo()) : 15;
}
int lumen_annotate_clear(lumen_annotate* p) {
    return p ? static_cast<int>(p->store.clear()) : 15;
}
int lumen_annotate_set_policy(lumen_annotate* p, int policy) {
    if (!p || policy < 0 || policy > 2) return 15;
    p->store.setPolicy(static_cast<OverlapPolicy>(policy));
    return 0;
}
long long lumen_annotate_count(lumen_annotate* p) {
    return p ? static_cast<long long>(p->store.size()) : 0;
}
int lumen_annotate_snap_beat(lumen_annotate* p, long long id, double offset,
                             double period, double tolerance, int* changed) {
    if (!p || !std::isfinite(offset) || !std::isfinite(period) || period <= 0)
        return 15;
    Grid g;
    for (double t = offset; t <= 86400.0 && g.beats.size() < 100000; t += period)
        if (t >= 0) g.beats.push_back(t);
    bool ch = false;
    Error e = p->store.snapAnnotation(static_cast<std::uint64_t>(id), g,
                                      SnapMode::Beat, tolerance, ch);
    if (changed) *changed = ch ? 1 : 0;
    return static_cast<int>(e);
}
long long lumen_annotate_export_json(lumen_annotate* p, char* buf, long long cap) {
    if (!p) return 0;
    std::string s = p->store.exportJson();
    if (buf && cap > 0) {
        std::size_t n = std::min<std::size_t>(s.size(),
                                              static_cast<std::size_t>(cap - 1));
        std::memcpy(buf, s.data(), n); buf[n] = '\0';
    }
    return static_cast<long long>(s.size());
}
int lumen_annotate_import_json(lumen_annotate* p, const char* text) {
    if (!p || !text) return 15;
    return static_cast<int>(p->store.importJson(text, true));
}
}

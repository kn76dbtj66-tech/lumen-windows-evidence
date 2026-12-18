// M14.06 C ABI wrapper. Return 0 on success, negative typed-error code.
#include "lumen/suggest/suggest.hpp"
#include "lumen/suggest/suggest_c.h"
#include <cstdio>
#include <cstring>
#include <string>

namespace {
struct Handle {
    lumen::suggest::Engine eng;
    std::string lastError = "none";
};
Handle* H(void* h) { return static_cast<Handle*>(h); }
int code(Handle* h, lumen::suggest::Error e) {
    h->lastError = lumen::suggest::toString(e);
    return e == lumen::suggest::Error::None ? 0 : -static_cast<int>(e);
}
int copyOut(const std::string& s, char* buf, int len) {
    if (!buf || len <= 0) return -1;
    std::snprintf(buf, static_cast<std::size_t>(len), "%s", s.c_str());
    return static_cast<int>(s.size());
}
std::string fmt(double v) {
    char b[64]; std::snprintf(b, sizeof b, "%.2f", v); return b;
}
}  // namespace

extern "C" {
void* lumen_suggest_create(void) { return new Handle(); }
void lumen_suggest_destroy(void* h) { delete H(h); }
void lumen_suggest_seed_demo(void* h) { if (h) H(h)->eng.seedDemoState(); }
int lumen_suggest_propose_sim(void* h, double now) { return h ? H(h)->eng.proposeSim(now) : -1; }
int lumen_suggest_decide(void* h, long long id, int idx, int accept, double now) {
    if (!h || idx < 0) return -1;
    auto r = H(h)->eng.decide(static_cast<std::uint64_t>(id),
                              static_cast<std::size_t>(idx), accept != 0, now);
    return code(H(h), r.error);
}
int lumen_suggest_decide_all(void* h, long long id, int accept, double now) {
    if (!h) return -1;
    auto r = H(h)->eng.decideAll(static_cast<std::uint64_t>(id), accept != 0, now);
    return code(H(h), r.error);
}
int lumen_suggest_apply(void* h, long long id, double now) {
    if (!h) return -1;
    auto r = H(h)->eng.apply(static_cast<std::uint64_t>(id), now);
    return code(H(h), r.error);
}
int lumen_suggest_undo(void* h, double now) {
    if (!h) return -1;
    auto r = H(h)->eng.undo(now);
    return code(H(h), r.error);
}
int lumen_suggest_pending(void* h) { return h ? H(h)->eng.pendingCount() : -1; }
int lumen_suggest_audit_count(void* h) {
    return h ? static_cast<int>(H(h)->eng.audit().size()) : -1;
}
int lumen_suggest_teach_accepted(void* h) { return h ? H(h)->eng.teachAccepted() : -1; }
int lumen_suggest_teach_rejected(void* h) { return h ? H(h)->eng.teachRejected() : -1; }
int lumen_suggest_rows(void* h, char* buf, int len) {
    if (!h) return -1;
    using namespace lumen::suggest;
    std::string out;
    for (const Suggestion* s : H(h)->eng.suggestions()) {
        out += "S|" + std::to_string(s->id) + "|" + s->title + "|" + s->rationale + "|" +
               std::to_string(static_cast<int>(s->confidence * 100.0 + 0.5)) + "|" +
               toString(s->source) + "|" + toString(s->status) + "\n";
        auto d = H(h)->eng.diff(s->id);
        if (!d) continue;
        for (std::size_t i = 0; i < d.value.size(); ++i) {
            const DiffEntry& e = d.value[i];
            out += "D|" + std::to_string(s->id) + "|" + std::to_string(i) + "|" + e.key +
                   "|" + (e.oldValue ? fmt(*e.oldValue) : std::string("-")) + "|" +
                   fmt(e.newValue) + "|" + toString(e.decision) + "|" +
                   (e.conflict ? "1" : "0") + "\n";
        }
    }
    return copyOut(out, buf, len);
}
int lumen_suggest_state_text(void* h, char* buf, int len) {
    if (!h) return -1;
    std::string out;
    for (const auto& [k, v] : H(h)->eng.state()) out += k + "=" + fmt(v) + "  ";
    return copyOut(out, buf, len);
}
int lumen_suggest_last_error(void* h, char* buf, int len) {
    if (!h) return -1;
    return copyOut(H(h)->lastError, buf, len);
}
}  // extern "C"

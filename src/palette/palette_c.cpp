// S02.06 palette C ABI (Vega). Demo only, SIM intents, no output.
#include "lumen/palette/palette_c.h"
#include "lumen/palette/palette.hpp"
#include <cstring>
#include <string>

using namespace lumen::palette;
struct lumen_palette {
    Index index;
    Dispatcher dispatcher;
    Navigator nav;
    std::vector<Result> last;
    bool seeded = false;
};
namespace {
int write_buf(const std::string& s, char* buf, int cap) {
    if (!buf || cap <= 0) return 0;
    std::size_t n = std::min<std::size_t>(s.size(), static_cast<std::size_t>(cap - 1));
    std::memcpy(buf, s.data(), n); buf[n] = '\0';
    return static_cast<int>(n);
}
}  // namespace
extern "C" {
lumen_palette* lumen_palette_create(void) { return new lumen_palette(); }
void lumen_palette_destroy(lumen_palette* p) { delete p; }
int lumen_palette_seed_demo(lumen_palette* p) {
    if (!p) return -1;
    p->index = make_demo_index();
    p->dispatcher = Dispatcher{};
    Query q; q.text = "scena ritornello"; q.now_tick = 100000; q.limit = 10;
    p->last = p->index.search(q);
    p->nav.set_count(p->last.size());
    p->nav.handle(Key::Down);            // keyboard nav demo
    p->nav.handle(Key::Up);
    Intent in;
    auto rc = p->last.empty() ? DispatchError::UnknownEntry
        : p->dispatcher.dispatch(p->index, p->last.front().id, "", 100000,
                                 true, &in);
    // Physical output attempt must be blocked in demo.
    p->dispatcher.dispatch(p->index, "fix.101", "dmx_tx", 100001, true, nullptr);
    p->seeded = (rc == DispatchError::Ok);
    return p->seeded ? 0 : -2;
}
int lumen_palette_entry_count(lumen_palette* p) {
    return p ? static_cast<int>(p->index.size()) : 0;
}
int lumen_palette_kind_count(lumen_palette* p, int kind) {
    if (!p || kind < 0 || kind > 6) return 0;
    return static_cast<int>(p->index.count(static_cast<Kind>(kind)));
}
int lumen_palette_result_count(lumen_palette* p) {
    return p ? static_cast<int>(p->last.size()) : 0;
}
int lumen_palette_top_score_milli(lumen_palette* p) {
    return (p && !p->last.empty()) ? p->last.front().score_milli : 0;
}
int lumen_palette_selected_index(lumen_palette* p) {
    return p ? p->nav.selected() : -1;
}
int lumen_palette_intent_count(lumen_palette* p) {
    return p ? static_cast<int>(p->dispatcher.log().size()) : 0;
}
int lumen_palette_blocked_count(lumen_palette* p) {
    return p ? static_cast<int>(p->dispatcher.blocked_count()) : 0;
}
int lumen_palette_valid(lumen_palette* p) {
    return (p && p->seeded && !p->dispatcher.log().empty() &&
            p->dispatcher.blocked_count() >= 1) ? 1 : 0;
}
int lumen_palette_search(lumen_palette* p, const char* query, char* buf, int cap) {
    if (!p || !query) return 0;
    Query q; q.text = query; q.now_tick = 100000; q.limit = 20;
    auto res = p->index.search(q);
    std::string s;
    for (const auto& r : res) {
        s += std::to_string(r.score_milli) + "|" + kind_name(r.kind) + "|" +
             r.id + "|" + r.title + "|" + tier_name(r.tier) + "\n";
    }
    write_buf(s, buf, cap);
    return static_cast<int>(res.size());
}
int lumen_palette_summary(lumen_palette* p, char* buf, int cap) {
    if (!p) return write_buf("Palette non disponibile", buf, cap);
    std::string s = "Palette SIM: " + std::to_string(p->index.size()) +
        " voci (fari " + std::to_string(p->index.count(Kind::Fixture)) +
        ", gruppi " + std::to_string(p->index.count(Kind::Group)) +
        ", preset " + std::to_string(p->index.count(Kind::Preset)) +
        ", scene " + std::to_string(p->index.count(Kind::Cue)) +
        ", esecutori " + std::to_string(p->index.count(Kind::Executor)) +
        ", pagine " + std::to_string(p->index.count(Kind::Page)) +
        ", azioni " + std::to_string(p->index.count(Kind::Action)) + ")\n";
    for (const auto& r : p->last)
        s += "  " + std::to_string(r.score_milli) + " " + kind_name(r.kind) +
             " " + r.title + " [" + tier_name(r.tier) + " via " + r.matched + "]\n";
    for (const auto& in : p->dispatcher.log())
        s += "  " + in.explain + "\n";
    s += "  bloccati fisici: " + std::to_string(p->dispatcher.blocked_count()) +
         " (TX/RDM/laser BLOCKED, solo intenti SIM)";
    return write_buf(s, buf, cap);
}
}  // extern "C"

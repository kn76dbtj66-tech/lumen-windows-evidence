// S02.06 palette C ABI: stateful session over the core (Nova).
// Dispatch = validated undoable intents only; TX/RDM/laser BLOCKED.
#include "lumen/palette/palette_c.h"
#include "lumen/palette/palette.hpp"
#include <cstring>
#include <string>

using namespace lumen::palette;
struct lumen_palette { Session session; };
namespace {
int write_buf(const std::string& s, char* buf, int cap) {
    if (!buf || cap <= 0) return 0;
    std::size_t n = std::min<std::size_t>(s.size(), static_cast<std::size_t>(cap - 1));
    std::memcpy(buf, s.data(), n); buf[n] = '\0';
    return static_cast<int>(n);
}
std::string clean(std::string s) {
    for (char& c : s) if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    return s;
}
}  // namespace
extern "C" {
lumen_palette* lumen_palette_create(void) { return new lumen_palette(); }
void lumen_palette_destroy(lumen_palette* p) { delete p; }
int lumen_palette_seed_demo(lumen_palette* p) {
    if (!p) return -1;
    p->session.seed_demo();
    return p->session.seeded() ? 0 : -2;
}
int lumen_palette_entry_count(lumen_palette* p) {
    return p ? static_cast<int>(p->session.entry_count()) : 0;
}
int lumen_palette_kind_count(lumen_palette* p, int kind) {
    if (!p || kind < 0 || kind > 6) return 0;
    return static_cast<int>(p->session.kind_count(static_cast<Kind>(kind)));
}
int lumen_palette_result_count(lumen_palette* p) {
    return p ? static_cast<int>(p->session.results().size()) : 0;
}
int lumen_palette_top_score_milli(lumen_palette* p) {
    return (p && !p->session.results().empty())
        ? p->session.results().front().score_milli : 0;
}
int lumen_palette_selected_index(lumen_palette* p) {
    return p ? p->session.selected() : -1;
}
int lumen_palette_intent_count(lumen_palette* p) {
    return p ? static_cast<int>(p->session.intents().size()) : 0;
}
int lumen_palette_blocked_count(lumen_palette* p) {
    return p ? static_cast<int>(p->session.blocked_count()) : 0;
}
int lumen_palette_valid(lumen_palette* p) {
    return (p && p->session.seeded() && !p->session.intents().empty() &&
            p->session.blocked_count() >= 1) ? 1 : 0;
}
int lumen_palette_add_entry_ex(lumen_palette* p, const char* id, int kind,
    const char* title, const char* subtitle, const char* aliases_csv,
    int number, int enabled, int requires_confirmation,
    const char* default_verb) {
    if (!p || !id || !title || kind < 0 || kind > 6) return -1;
    Entry e;
    e.id = id; e.kind = static_cast<Kind>(kind); e.title = title;
    e.subtitle = subtitle ? subtitle : "";
    e.number = number; e.enabled = enabled != 0;
    e.requires_confirmation = requires_confirmation != 0;
    e.default_verb = default_verb ? default_verb : "";
    if (aliases_csv) {
        std::string csv = aliases_csv, cur;
        for (char c : csv) {
            if (c == ',') { if (!cur.empty()) e.aliases.push_back(cur); cur.clear(); }
            else cur += c;
        }
        if (!cur.empty()) e.aliases.push_back(cur);
    }
    return static_cast<int>(p->session.add_entry(std::move(e)));
}
int lumen_palette_add_entry(lumen_palette* p, const char* id, int kind,
    const char* title, const char* subtitle, const char* aliases_csv,
    int number, int enabled, int requires_confirmation) {
    return lumen_palette_add_entry_ex(p, id, kind, title, subtitle,
        aliases_csv, number, enabled, requires_confirmation, "");
}
int lumen_palette_remove_entry(lumen_palette* p, const char* id) {
    return (p && id && p->session.remove_entry(id)) ? 1 : 0;
}
void lumen_palette_clear_entries(lumen_palette* p) {
    if (p) p->session.clear_entries();
}
int lumen_palette_search(lumen_palette* p, const char* query, char* buf, int cap) {
    if (!p || !query) return 0;
    const auto& res = p->session.search(query, 20);
    std::string s;
    for (const auto& r : res) {
        const Entry* e = p->session.index().find(r.id);
        s += std::to_string(r.score_milli) + "\t" + kind_name(r.kind) + "\t" +
             clean(r.id) + "\t" + clean(r.title) + "\t" + clean(r.subtitle) +
             "\t" + tier_name(r.tier) + "\t" + clean(r.matched) + "\t" +
             (r.enabled ? "1" : "0") + "\t" +
             (e ? default_verb_for(*e) : "") + "\n";
    }
    write_buf(s, buf, cap);
    return static_cast<int>(res.size());
}
int lumen_palette_select(lumen_palette* p, int index) {
    return (p && p->session.select(index)) ? 1 : 0;
}
int lumen_palette_nav(lumen_palette* p, int key) {
    if (!p) return -1;
    static const Key keys[] = {Key::Up, Key::Down, Key::PageUp,
                               Key::PageDown, Key::Home, Key::End};
    if (key < 0 || key > 5) return p->session.selected();
    p->session.nav(keys[key]);
    return p->session.selected();
}
int lumen_palette_dispatch(lumen_palette* p, const char* entry_id,
                           const char* verb, int confirmed) {
    if (!p || !entry_id) return 1;
    return static_cast<int>(p->session.dispatch(entry_id, verb ? verb : "",
                                                confirmed != 0));
}
int lumen_palette_dispatch_selected(lumen_palette* p, const char* verb,
                                    int confirmed) {
    if (!p) return 1;
    return static_cast<int>(p->session.dispatch_selected(verb ? verb : "",
                                                         confirmed != 0));
}
int lumen_palette_has_pending(lumen_palette* p) {
    return (p && p->session.has_pending()) ? 1 : 0;
}
int lumen_palette_pending_text(lumen_palette* p, char* buf, int cap) {
    return write_buf(p ? p->session.pending_text() : "", buf, cap);
}
int lumen_palette_confirm_pending(lumen_palette* p) {
    return p ? static_cast<int>(p->session.confirm_pending()) : 1;
}
int lumen_palette_cancel_pending(lumen_palette* p) {
    return (p && p->session.cancel_pending()) ? 1 : 0;
}
int lumen_palette_undo(lumen_palette* p) {
    return (p && p->session.undo()) ? 1 : 0;
}
int lumen_palette_redo(lumen_palette* p) {
    return (p && p->session.redo()) ? 1 : 0;
}
int lumen_palette_retract_last(lumen_palette* p) {
    return (p && p->session.retract_last()) ? 1 : 0;
}
int lumen_palette_can_undo(lumen_palette* p) {
    return (p && p->session.can_undo()) ? 1 : 0;
}
int lumen_palette_can_redo(lumen_palette* p) {
    return (p && p->session.can_redo()) ? 1 : 0;
}
int lumen_palette_undo_label(lumen_palette* p, char* buf, int cap) {
    return write_buf(p ? p->session.undo_label() : "", buf, cap);
}
int lumen_palette_redo_label(lumen_palette* p, char* buf, int cap) {
    return write_buf(p ? p->session.redo_label() : "", buf, cap);
}
int lumen_palette_last_error(lumen_palette* p, char* buf, int cap) {
    return write_buf(p ? p->session.last_error() : "", buf, cap);
}
int lumen_palette_intent_at(lumen_palette* p, int i, char* buf, int cap) {
    if (!p || i < 0 || i >= static_cast<int>(p->session.intents().size()))
        return 0;
    const Intent& in = p->session.intents()[static_cast<std::size_t>(i)];
    write_buf(std::to_string(in.seq) + "\t" + clean(in.entry_id) + "\t" +
              kind_name(in.kind) + "\t" + clean(in.verb) + "\t" +
              clean(in.explain), buf, cap);
    return 1;
}
int lumen_palette_summary(lumen_palette* p, char* buf, int cap) {
    if (!p) return write_buf("Palette non disponibile", buf, cap);
    const Session& s = p->session;
    std::string out = "Palette " + std::string(s.seeded() ? "SIM" : "live") +
        ": " + std::to_string(s.entry_count()) + " voci (fari " +
        std::to_string(s.kind_count(Kind::Fixture)) + ", gruppi " +
        std::to_string(s.kind_count(Kind::Group)) + ", preset " +
        std::to_string(s.kind_count(Kind::Preset)) + ", scene " +
        std::to_string(s.kind_count(Kind::Cue)) + ", esecutori " +
        std::to_string(s.kind_count(Kind::Executor)) + ", pagine " +
        std::to_string(s.kind_count(Kind::Page)) + ", azioni " +
        std::to_string(s.kind_count(Kind::Action)) + ")\n";
    for (const auto& r : s.results())
        out += "  " + std::to_string(r.score_milli) + " " + kind_name(r.kind) +
               " " + r.title + " [" + tier_name(r.tier) + " via " + r.matched + "]\n";
    for (const auto& in : s.intents()) out += "  " + in.explain + "\n";
    out += "  bloccati fisici: " + std::to_string(s.blocked_count()) +
           " (TX/RDM/laser BLOCKED, solo intenti validati, TX OFF)";
    return write_buf(out, buf, cap);
}
}  // extern "C"

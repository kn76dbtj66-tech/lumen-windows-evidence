// S02.06 palette tests (Vega). CHECK PASS n/n, no framework.
#include "lumen/palette/palette.hpp"
#include "lumen/palette/palette_c.h"
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::palette;
static int total = 0, passed = 0;
#define CHECK(cond) do { ++total; if (cond) ++passed; \
    else std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); } while (0)
static std::vector<Result> findq(const Index& ix, const char* text,
                                 std::uint64_t now = 100000) {
    Query q; q.text = text; q.now_tick = now; q.limit = 20;
    return ix.search(q);
}
static bool has(const std::vector<Result>& v, const char* id) {
    for (auto& r : v) if (r.id == id) return true;
    return false;
}
int main() {
    // normalize / edit distance
    CHECK(normalize("  Città   RÒSSA! ") == "citta rossa");
    CHECK(normalize("Wash-Front_Left") == "wash front left");
    CHECK(normalize("") == "");
    CHECK(edit_distance("chorus", "chorus") == 0);
    CHECK(edit_distance("chorus", "choru") == 1);
    CHECK(edit_distance("kitten", "sitting") == 3);
    // kind words IT/EN
    CHECK(kind_from_word("faro") == Kind::Fixture);
    CHECK(kind_from_word("scena") == Kind::Cue);
    CHECK(kind_from_word("cue") == Kind::Cue);
    CHECK(kind_from_word("gruppo") == Kind::Group);
    CHECK(kind_from_word("pagina") == Kind::Page);
    CHECK(kind_from_word("comando") == Kind::Action);
    CHECK(!kind_from_word("banana").has_value());
    CHECK(std::string(kind_name(Kind::Executor)) == "executor");
    CHECK(std::string(kind_name_it(Kind::Cue)) == "scena");
    // parse_query prefixes
    auto pq = parse_query("cue: chorus");
    CHECK(pq.kind_filter == Kind::Cue && pq.text == "chorus");
    pq = parse_query("scena:ritornello");
    CHECK(pq.kind_filter == Kind::Cue && pq.text == "ritornello");
    pq = parse_query("wash front");
    CHECK(!pq.kind_filter && pq.text == "wash front");
    pq = parse_query("http: x");
    CHECK(!pq.kind_filter);
    // demo index shape: all 7 kinds present
    Index ix = make_demo_index();
    CHECK(ix.size() == 33);
    for (int k = 0; k < 7; ++k) CHECK(ix.count(static_cast<Kind>(k)) > 0);
    CHECK(ix.count(Kind::Fixture) == 6);
    CHECK(ix.count(Kind::Cue) == 6);
    CHECK(ix.find("cue.3") != nullptr);
    CHECK(ix.find("nope") == nullptr);
    // add validation
    Index small;
    Entry e; e.kind = Kind::Action; e.title = "X";
    CHECK(small.add(e) == AddError::EmptyId);
    e.id = "Bad ID!"; CHECK(small.add(e) == AddError::BadIdChars);
    e.id = "act.x"; e.title = "  "; CHECK(small.add(e) == AddError::EmptyTitle);
    e.title = "Do Thing"; e.number = -5; CHECK(small.add(e) == AddError::BadNumber);
    e.number = -1; e.aliases = {"fai", "fai", "FAI"};
    CHECK(small.add(e) == AddError::Ok);
    CHECK(small.find("act.x")->aliases.size() == 1);  // dedup
    CHECK(small.add(e) == AddError::DuplicateId);
    CHECK(small.remove("act.x") && small.size() == 0);
    CHECK(!small.remove("act.x"));
    // exact / prefix / word-prefix / substring ranking
    auto r = findq(ix, "Chorus Drop");
    CHECK(!r.empty() && r[0].id == "cue.3" && r[0].tier == Tier::Exact);
    r = findq(ix, "chor");
    CHECK(!r.empty() && r[0].id == "cue.3" && r[0].tier == Tier::Prefix);
    r = findq(ix, "drop");
    CHECK(!r.empty() && r[0].id == "cue.3" && r[0].tier == Tier::AliasExact);
    r = findq(ix, "left");
    CHECK(!r.empty() && r[0].tier == Tier::WordPrefix);
    r = findq(ix, "orus dr");
    CHECK(has(r, "cue.3"));
    // IT aliases + synonym expansion
    r = findq(ix, "ritornello");
    CHECK(!r.empty() && r[0].id == "cue.3");
    r = findq(ix, "scena ritornello");
    CHECK(!r.empty() && r[0].id == "cue.3");
    r = findq(ix, "faro wash sinistro");
    CHECK(!r.empty() && r[0].id == "fix.101");
    r = findq(ix, "colore rosso");
    CHECK(!r.empty() && r[0].id == "pre.red");
    r = findq(ix, "buio");
    CHECK(has(r, "cue.6") || has(r, "act.blackout"));
    r = findq(ix, "salva spettacolo");
    CHECK(!r.empty() && r[0].id == "act.save");
    // kind filter via prefix and explicit
    r = findq(ix, "cue: blue");
    CHECK(!r.empty() && r[0].kind == Kind::Cue);
    for (auto& x : r) CHECK(x.kind == Kind::Cue);
    Query q; q.text = "wash"; q.kind_filter = Kind::Group; q.now_tick = 100000;
    r = ix.search(q);
    CHECK(!r.empty() && r[0].id == "grp.front");
    // numeric exact
    r = findq(ix, "101");
    CHECK(!r.empty() && r[0].id == "fix.101" && r[0].tier == Tier::Exact);
    // typo + fuzzy subsequence
    r = findq(ix, "choris");
    CHECK(has(r, "cue.3"));
    r = findq(ix, "chdrp");
    CHECK(has(r, "cue.3"));
    r = findq(ix, "zzzzqq");
    CHECK(r.empty());
    // disabled excluded by default, included on request
    r = findq(ix, "export legacy");
    CHECK(!has(r, "act.disabled"));
    q = Query{}; q.text = "export legacy"; q.include_disabled = true;
    q.now_tick = 100000;
    CHECK(has(ix.search(q), "act.disabled"));
    // limit respected
    q = Query{}; q.text = "wash"; q.limit = 2; q.now_tick = 100000;
    CHECK(ix.search(q).size() <= 2);
    // empty query = recency order; recently used floats up
    Index ix2 = make_demo_index();
    ix2.record_use("pre.blue", 99900);
    r = findq(ix2, "");
    CHECK(!r.empty() && r[0].id == "pre.blue" && r[0].tier == Tier::Recent);
    CHECK(!ix2.record_use("nope", 1));
    // recency bonus cannot beat an exact match
    Index ix3 = make_demo_index();
    ix3.record_use("cue.2", 100000);
    r = findq(ix3, "Chorus Drop");
    CHECK(r[0].id == "cue.3");
    // deterministic ordering (same query twice, identical ids+scores)
    auto r1 = findq(ix, "wash"), r2 = findq(ix, "wash");
    CHECK(r1.size() == r2.size());
    bool same = r1.size() == r2.size();
    for (std::size_t i = 0; same && i < r1.size(); ++i)
        same = r1[i].id == r2[i].id && r1[i].score_milli == r2[i].score_milli;
    CHECK(same);
    // scores descending
    bool desc = true;
    for (std::size_t i = 1; i < r1.size(); ++i)
        if (r1[i].score_milli > r1[i - 1].score_milli) desc = false;
    CHECK(desc);
    // export json
    std::string js = ix.export_json();
    CHECK(js.find("\"demo\":true") != std::string::npos);
    CHECK(js.find("cue.3") != std::string::npos);
    // Navigator
    Navigator nav;
    CHECK(nav.selected() == -1);
    CHECK(nav.handle(Key::Down) == NavEvent::None);
    CHECK(nav.handle(Key::CtrlK) == NavEvent::Open);
    CHECK(nav.handle(Key::Escape) == NavEvent::Cancel);
    nav.set_count(5);
    CHECK(nav.selected() == 0);
    CHECK(nav.handle(Key::Down) == NavEvent::SelectionChanged && nav.selected() == 1);
    CHECK(nav.handle(Key::CtrlN) == NavEvent::SelectionChanged && nav.selected() == 2);
    CHECK(nav.handle(Key::Up) == NavEvent::SelectionChanged && nav.selected() == 1);
    CHECK(nav.handle(Key::CtrlP) == NavEvent::SelectionChanged && nav.selected() == 0);
    nav.handle(Key::Up); CHECK(nav.selected() == 4);       // wrap
    nav.handle(Key::Down); CHECK(nav.selected() == 0);     // wrap back
    nav.handle(Key::End); CHECK(nav.selected() == 4);
    nav.handle(Key::Home); CHECK(nav.selected() == 0);
    CHECK(nav.handle(Key::Enter) == NavEvent::Accept);
    CHECK(nav.handle(Key::Tab) == NavEvent::Complete);
    CHECK(nav.handle(Key::Other) == NavEvent::None);
    CHECK(nav.select(3) && nav.selected() == 3);
    CHECK(!nav.select(5) && !nav.select(-1));
    nav.set_count(2); CHECK(nav.selected() == 1);          // clamp on shrink
    nav.set_count(0); CHECK(nav.selected() == -1);
    Navigator big; big.set_count(50);
    big.handle(Key::PageDown); CHECK(big.selected() == 10);
    big.handle(Key::PageDown); CHECK(big.selected() == 20);
    big.handle(Key::PageUp); CHECK(big.selected() == 10);
    big.handle(Key::End); big.handle(Key::PageDown);
    CHECK(big.selected() == 49);                            // clamp at end
    // Dispatch validation
    Index ix4 = make_demo_index();
    Dispatcher d; Intent in;
    CHECK(d.dispatch(ix4, "cue.3", "", 1000, false, &in) == DispatchError::Ok);
    CHECK(in.verb == "go_sim" && in.demo_only && in.undoable && in.seq == 1);
    CHECK(in.explain.find("SIM") != std::string::npos);
    CHECK(ix4.find("cue.3")->last_used_tick == 1000);       // recency recorded
    CHECK(d.dispatch(ix4, "nope", "", 1000, false, nullptr) ==
          DispatchError::UnknownEntry);
    CHECK(d.dispatch(ix4, "act.disabled", "", 1000, true, nullptr) ==
          DispatchError::Disabled);
    CHECK(d.dispatch(ix4, "cue.3", "explode", 1000, true, nullptr) ==
          DispatchError::UnknownVerb);
    CHECK(d.dispatch(ix4, "cue.6", "", 1000, false, nullptr) ==
          DispatchError::NeedsConfirmation);
    CHECK(d.dispatch(ix4, "cue.6", "", 1000, true, nullptr) == DispatchError::Ok);
    // physical verbs blocked, every spelling
    for (const char* v : {"dmx_tx", "artnet_send", "sacn_send", "rdm_discover",
                          "laser_on", "output_enable", "transmit"})
        CHECK(d.dispatch(ix4, "fix.101", v, 1000, true, nullptr) ==
              DispatchError::BlockedPhysical);
    CHECK(d.blocked_count() == 7);
    CHECK(is_physical_verb("laser_enable") && !is_physical_verb("go_sim"));
    CHECK(d.log().size() == 2);
    CHECK(std::string(dispatch_error_name(DispatchError::BlockedPhysical)) ==
          "blocked-physical");
    CHECK(default_verb_for(*ix4.find("page.audio")) == "open");
    CHECK(allowed_verbs(Kind::Fixture).size() == 3);
    // C ABI
    lumen_palette* p = lumen_palette_create();
    CHECK(p != nullptr);
    CHECK(lumen_palette_seed_demo(p) == 0);
    CHECK(lumen_palette_entry_count(p) == 33);
    CHECK(lumen_palette_kind_count(p, 0) == 6);
    CHECK(lumen_palette_kind_count(p, 99) == 0);
    CHECK(lumen_palette_result_count(p) > 0);
    CHECK(lumen_palette_top_score_milli(p) > 0);
    CHECK(lumen_palette_selected_index(p) == 0);
    CHECK(lumen_palette_intent_count(p) == 1);
    CHECK(lumen_palette_blocked_count(p) >= 1);
    CHECK(lumen_palette_valid(p) == 1);
    char buf[8192];
    int hits = lumen_palette_search(p, "faro wash", buf, sizeof buf);
    CHECK(hits > 0 && std::strstr(buf, "fix.10") != nullptr);
    CHECK(lumen_palette_search(p, nullptr, buf, sizeof buf) == 0);
    int n = lumen_palette_summary(p, buf, sizeof buf);
    CHECK(n > 0 && std::strstr(buf, "SIM") != nullptr);
    CHECK(std::strstr(buf, "BLOCKED") != nullptr);
    lumen_palette_destroy(p);
    lumen_palette_destroy(nullptr);
    std::printf("%s %d/%d\n", passed == total ? "PASS" : "FAIL", passed, total);
    return passed == total ? 0 : 1;
}

#include "lumen/schedpl/schedpl.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
namespace { int checks = 0, passed = 0;
#define CHECK(...) do { ++checks; if ((__VA_ARGS__)) ++passed; \
    else std::cerr << "FAIL line " << __LINE__ << ": " << #__VA_ARGS__ << '\n'; } while (false)
bool near(double a, double b) { return std::abs(a - b) < 1e-9; }
} // namespace
int main() {
    using namespace lumen::schedpl;
    SchedPl p;
    CHECK(!p.position_at(0).has_value());
    CHECK(p.add_item({1, "Intro", 60}));
    CHECK(p.add_item({2, "Main|Show;1", 30}));
    CHECK(p.add_item({3, "Finale", 90}));
    CHECK(!p.add_item({1, "Dup", 10}));
    CHECK(!p.add_item({4, "", 10}));
    CHECK(!p.add_item({4, "Zero", 0}));
    CHECK(!p.add_item({0, "NoId", 10}));
    CHECK(near(p.total_duration(), 180));
    CHECK(p.move_item(2, 2));
    CHECK(!p.move_item(0, 9));

    auto pos = p.position_at(0);
    CHECK(pos && pos->item_id == 1 && near(pos->offset_sec, 0));
    pos = p.position_at(75);
    CHECK(pos && pos->item_id == 2 && near(pos->offset_sec, 15) && near(pos->remaining_sec, 15));
    pos = p.position_at(180);  // loop wraps to cycle 1
    CHECK(pos && pos->item_id == 1 && pos->cycle == 1 && !pos->finished);
    CHECK(!p.position_at(-1).has_value());
    CHECK(p.next_item(1) == std::optional<std::uint32_t>(2));
    CHECK(p.next_item(3) == std::optional<std::uint32_t>(1));  // loop wrap
    CHECK(!p.next_item(99).has_value());
    p.set_loop(false);
    CHECK(!p.next_item(3).has_value());
    pos = p.position_at(999);
    CHECK(pos && pos->finished && pos->item_id == 3);
    p.set_loop(true);

    // Deterministic shuffle: same seed/cycle same order, is a permutation.
    p.set_shuffle(true, 42);
    auto o1 = p.play_order(0), o2 = p.play_order(0);
    CHECK(o1 == o2);
    auto sorted = o1; std::sort(sorted.begin(), sorted.end());
    CHECK((sorted == std::vector<std::size_t>{0, 1, 2}));
    pos = p.position_at(0);
    CHECK(pos && pos->item_id == p.items()[o1[0]].id);
    p.set_shuffle(false);
    CHECK((p.play_order(0) == std::vector<std::size_t>{0, 1, 2}));

    // Fade model.
    FadePlan lin{1, 2, 10, FadeCurve::Linear};
    CHECK(near(lin.sample(0).from, 1) && near(lin.sample(0).to, 0));
    CHECK(near(lin.sample(5).to, 0.5));
    CHECK(near(lin.sample(99).to, 1) && near(lin.sample(-5).to, 0));
    FadePlan sm{1, 2, 10, FadeCurve::Smoothstep};
    CHECK(near(sm.sample(5).to, 0.5) && sm.sample(2.5).to < 0.25);
    FadePlan cut{1, 2, 0, FadeCurve::Linear};
    CHECK(near(cut.sample(0).to, 1));
    CHECK(p.set_fade(10));
    CHECK(!p.set_fade(-1));
    CHECK(!p.fade_at(10).has_value());            // mid-item
    auto fade = p.fade_at(55);                     // last 10s of item 1
    CHECK(fade && fade->from_id == 1 && fade->to_id == 2);
    auto fe = p.fade_elapsed_at(55);
    CHECK(fe && near(*fe, 5));
    CHECK(fade && near(fade->sample(*fe).to, 0.5));

    // Schedule entries, conflicts, active/next on virtual clock.
    CHECK(p.add_entry({10, 1, weekday_bit(Weekday::Mon), 20 * 60, 3600, 0, true}));
    CHECK(p.add_entry({11, 2, weekday_bit(Weekday::Mon), 20 * 60 + 30, 3600, 5, true}));
    CHECK(p.add_entry({12, 3, weekday_bit(Weekday::Tue), 9 * 60, 1800, 0, true}));
    CHECK(!p.add_entry({10, 1, kAllDays, 0, 60, 0, true}));       // dup id
    CHECK(!p.add_entry({13, 1, 0, 0, 60, 0, true}));              // no days
    CHECK(!p.add_entry({13, 1, kAllDays, 1440, 60, 0, true}));    // bad minute
    auto conf = p.conflicts();
    CHECK(conf.size() == 1 && conf[0].a_id == 10 && conf[0].b_id == 11);
    CHECK(near(conf[0].overlap_sec, 1800));
    VirtualClock clock{Weekday::Mon, 19 * 3600.0};
    auto nxt = p.next_scheduled(clock);
    CHECK(nxt && nxt->entry_id == 10 && near(nxt->delta_sec, 3600));
    CHECK(!p.active_at(clock).has_value());
    CHECK(clock.advance(5400));  // Mon 20:30, both active -> priority wins
    auto act = p.active_at(clock);
    CHECK(act && act->id == 11);
    nxt = p.next_scheduled(clock);
    CHECK(nxt && nxt->entry_id == 11 && near(nxt->delta_sec, 0));
    CHECK(clock.advance(3600));  // Mon 21:30
    nxt = p.next_scheduled(clock);
    CHECK(nxt && nxt->entry_id == 12 && nxt->weekday == Weekday::Tue);
    CHECK(!clock.advance(-1));

    // Midnight-crossing entry conflicts with early next-day entry.
    SchedPl q;
    q.add_item({1, "Night", 60});
    q.add_entry({1, 1, weekday_bit(Weekday::Fri), 23 * 60 + 30, 3600, 0, true});
    q.add_entry({2, 1, weekday_bit(Weekday::Sat), 15, 1800, 0, true});
    q.add_entry({3, 1, weekday_bit(Weekday::Sat), 15, 1800, 0, false});  // disabled
    auto qc = q.conflicts();
    CHECK(qc.size() == 1 && near(qc[0].overlap_sec, 900));
    VirtualClock sat{Weekday::Sat, 20 * 60.0};
    CHECK(q.active_at(sat).has_value());
    VirtualClock sun{Weekday::Sun, 23 * 3600.0};
    CHECK(sun.advance(2 * 3600) && sun.weekday == Weekday::Mon && near(sun.second_of_day, 3600));

    // Encode/decode round-trip incl. escaped name; strict rejection.
    p.set_shuffle(true, 7);
    SchedPl r;
    CHECK(SchedPl::decode(p.encode(), r));
    CHECK(r.items() == p.items() && r.entries() == p.entries());
    CHECK(r.loop() && r.shuffle() && r.seed() == 7 && near(r.fade_sec(), 10));
    CHECK(r.play_order(0) == p.play_order(0));
    CHECK(!SchedPl::decode("LSP0|1|0|1|0|0", r));
    CHECK(!SchedPl::decode("garbage", r));
    CHECK(!SchedPl::decode(p.encode() + ";X|1", r));
    CHECK(p.remove_item(3) && !p.remove_item(3));
    CHECK(p.remove_entry(12) && !p.remove_entry(12));

    std::cout << "CHECK PASS " << passed << "/" << checks << '\n';
    return passed == checks ? 0 : 1;
}

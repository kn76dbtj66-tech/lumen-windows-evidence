#include "lumen/cueedit/cueedit.hpp"
#include <cmath>
#include <string>
#include <vector>
#include <iostream>
namespace { int checks = 0, passed = 0;
#define CHECK(...) do { ++checks; if ((__VA_ARGS__)) ++passed; \
    else std::cerr << "FAIL line " << __LINE__ << ": " << #__VA_ARGS__ << '\n'; } while (false)
bool near(double a, double b) { return std::abs(a - b) < 1e-9; }
using namespace lumen::cueedit;
Cue mk(double n, const char* label) { Cue c; c.number = n; c.label = label; return c; }
}  // namespace
int main() {
    CueListEditor e;
    CHECK(e.empty() && e.validate());
    CHECK(!e.erase(0) && !e.move(0, 0) && !e.duplicate(0));
    CHECK(e.append(mk(1, "Intro")));
    CHECK(e.append(mk(2, "Verse")));
    CHECK(e.insert(1, mk(1.5, "Bridge")));
    CHECK(e.size() == 3 && e.at(1)->label == "Bridge");
    CHECK(!e.append(mk(2, "Dup number")));            // unique numbers
    CHECK(!e.append(mk(0, "Zero")) && !e.append(mk(-1, "Neg")));
    CHECK(!e.insert(9, mk(9, "Far")));
    CHECK(e.at(0)->id != 0 && e.at(0)->id != e.at(1)->id);
    CHECK(e.find_number(1.5) && e.find_number(1.5)->label == "Bridge");
    CHECK(!e.find_number(7) && !e.at(99));
    // move / duplicate / erase / renumber
    CHECK(e.move(2, 0) && e.at(0)->label == "Verse");
    CHECK(e.move(0, 0));                                // no-op ok
    CHECK(!e.move(0, 3));
    CHECK(e.duplicate(0));                              // auto number
    CHECK(e.size() == 4 && e.at(1)->label == "Verse copy");
    CHECK(e.at(1)->id != e.at(0)->id);
    CHECK(!e.duplicate(0, 1));                          // taken
    CHECK(e.duplicate(3, 50) && e.at(4)->number == 50);
    CHECK(e.erase(4) && e.size() == 4);
    CHECK(e.erase_id(e.at(1)->id) && e.size() == 3);
    CHECK(!e.erase_id(424242));
    CHECK(e.renumber(10, 5));
    CHECK(e.at(0)->number == 10 && e.at(1)->number == 15 && e.at(2)->number == 20);
    CHECK(!e.renumber(0, 1) && !e.renumber(1, 0) && !e.renumber(99999, 1));
    CHECK(e.at(0)->number == 10);                       // failed renumber intact
    CHECK(e.set_number(0, 10.5) && !e.set_number(0, 15));
    CHECK(e.set_label(0, "Opening") && !e.set_label(0, std::string(200, 'x')));
    CHECK(e.validate());

    // timing inheritance + provenance
    CueListEditor t;
    Timing def; def.fade_out = 4.0; def.delay = 0.5;
    CHECK(t.set_defaults(def));
    CHECK(!t.set_defaults(Timing{{}, {}, -1.0, {}}));
    Cue a = mk(1, "A"); a.timing.fade_in = 2.0;
    CHECK(t.append(a)); CHECK(t.append(mk(2, "B"))); CHECK(t.append(mk(3, "C")));
    auto ra = t.resolve(0), rb = t.resolve(2);
    CHECK(ra && ra->fade_in.provenance == Provenance::Explicit && near(ra->fade_in.value, 2));
    CHECK(ra->fade_out.provenance == Provenance::ListDefault && near(ra->fade_out.value, 4));
    CHECK(rb && rb->fade_in.provenance == Provenance::PreviousCue && near(rb->fade_in.value, 2));
    CHECK(rb->fade_in.source_id == t.at(0)->id);
    CHECK(rb->delay.provenance == Provenance::ListDefault && near(rb->delay.value, 0.5));
    CHECK(rb->follow.provenance == Provenance::SystemDefault && near(rb->follow.value, 0));
    CHECK(t.set_timing(1, TimingField::FadeIn, 6.0));
    CHECK(t.resolve(2)->fade_in.source_id == t.at(1)->id);
    CHECK(t.clear_timing(1, TimingField::FadeIn));
    CHECK(t.resolve(2)->fade_in.source_id == t.at(0)->id);
    CHECK(!t.set_timing(0, TimingField::Delay, -0.1));
    CHECK(!t.set_timing(0, TimingField::Delay, 99999));
    CHECK(!t.resolve(99) && !t.resolve_id(999));
    CHECK(t.resolve_id(t.at(1)->id).has_value());
    // duplicate carries explicit timing, new identity
    CHECK(t.duplicate(0, 1.5) && t.at(1)->timing.fade_in == std::optional<double>(2.0));

    // atomic batch: success = one undo step; failure = nothing changes
    CueListEditor b;
    b.append(mk(1, "One")); b.append(mk(2, "Two"));
    std::size_t depth = b.undo_depth();
    CHECK(b.apply_batch({EditOp::insert(2, mk(3, "Three")),
                         EditOp::set_label(0, "Uno"),
                         EditOp::renumber(1, 1)}, "trio"));
    CHECK(b.size() == 3 && b.at(0)->label == "Uno" && b.undo_depth() == depth + 1);
    CHECK(b.undo_label() == "trio");
    std::string before = b.encode();
    CHECK(!b.apply_batch({EditOp::insert(3, mk(4, "Four")),
                          EditOp::erase(99)}));         // second op fails
    CHECK(b.encode() == before && b.size() == 3);
    CHECK(!b.apply_batch({}));
    CHECK(b.undo() && b.size() == 2);                   // whole batch undone at once
    CHECK(b.redo() && b.size() == 3 && b.encode() == before);

    // explicit transaction commit / rollback / nesting
    CueListEditor x;
    x.append(mk(1, "Base"));
    CHECK(x.begin_transaction("edit-session"));
    CHECK(!x.begin_transaction());                      // no nesting
    CHECK(x.append(mk(2, "Temp")) && x.set_label(0, "Changed"));
    CHECK(x.transaction_ops() == 2);
    CHECK(!x.undo());                                   // blocked in tx
    CHECK(x.rollback_transaction());
    CHECK(x.size() == 1 && x.at(0)->label == "Base" && !x.in_transaction());
    CHECK(!x.rollback_transaction() && !x.commit_transaction());
    depth = x.undo_depth();
    CHECK(x.begin_transaction("commit-me"));
    CHECK(x.append(mk(2, "Kept")));
    CHECK(x.commit_transaction() && x.size() == 2);
    CHECK(x.undo_depth() == depth + 1 && x.undo_label() == "commit-me");
    CHECK(x.undo() && x.size() == 1);
    CHECK(x.redo() && x.size() == 2);

    // undo/redo stack semantics + cap
    CueListEditor u(3);
    for (int i = 1; i <= 5; ++i) u.append(mk(i, "c"));
    CHECK(u.undo_depth() == 3);                         // cap trims oldest
    CHECK(u.undo() && u.undo() && u.undo() && !u.undo());
    CHECK(u.size() == 2 && u.can_redo());
    CHECK(u.append(mk(9, "new")) && !u.can_redo());     // edit clears redo
    u.clear_history();
    CHECK(!u.can_undo() && u.undo_label().empty());
    u.set_undo_cap(0);
    CHECK(u.append(mk(10, "nocap")) && !u.can_undo());

    // encode/decode round-trip incl. escapes + inheritance state
    CueListEditor s;
    Timing sd; sd.follow = 1.25; s.set_defaults(sd);
    Cue weird = mk(2.5, "Act 1: 100% buio!"); weird.timing.delay = 0.75;
    s.append(mk(1, "plain")); s.append(weird);
    std::string enc = s.encode();
    CueListEditor back;
    CHECK(CueListEditor::decode(enc, back));
    CHECK(back.encode() == enc && back.size() == 2);
    CHECK(back.at(1)->label == "Act 1: 100% buio!");
    CHECK(back.at(1)->timing.delay == std::optional<double>(0.75));
    CHECK(!back.at(1)->timing.fade_in.has_value());
    CHECK(back.defaults().follow == std::optional<double>(1.25));
    CHECK(back.next_id() == s.next_id() && !back.can_undo());
    CHECK(back.append(mk(3, "after")) && back.at(2)->id >= s.next_id());
    // strict decode: failures leave target untouched
    std::string keep = back.encode();
    for (const std::string& bad : {std::string(""), std::string("garbage\n"),
             enc.substr(0, enc.size() - 5),
             std::string("LUMEN-CUEEDIT 2\nnext 1\ndefaults -,-,-,-\nend\n"),
             std::string("LUMEN-CUEEDIT 1\nnext 1\ndefaults -,-,-,-\ncue 5 1 -,-,-,- x\nend\n"),
             std::string("LUMEN-CUEEDIT 1\nnext 9\ndefaults -,-,-,-\ncue 5 1 -,-,-,- x\ncue 6 1 -,-,-,- y\nend\n"),
             std::string("LUMEN-CUEEDIT 1\nnext 9\ndefaults -,-,-,-\ncue 5 1 -,-,-,- %zz\nend\n")}) {
        CHECK(!CueListEditor::decode(bad, back));
        CHECK(back.encode() == keep);
    }
    CHECK(std::string(provenance_name(Provenance::PreviousCue)) == "previous-cue");
    CHECK(std::string(field_name(TimingField::FadeOut)) == "fade-out");

    // history observer: edit/undo/redo/clear events with op labels;
    // copies stay silent and decode keeps the observer
    {
        CueListEditor o;
        std::vector<std::string> events;
        o.set_history_observer([&](HistoryEvent ev, const std::string& label) {
            events.push_back(std::to_string(static_cast<int>(ev)) + ":" + label);
        });
        CHECK(o.has_history_observer());
        CHECK(o.append(mk(1, "one")));
        CHECK(o.set_label(0, "uno"));
        CHECK(o.undo() && o.redo());
        CHECK(events.size() == 4);
        CHECK(events[0] == "0:insert cue" && events[1] == "0:set cue label");
        CHECK(events[2] == "1:set cue label" && events[3] == "2:set cue label");
        CHECK(!o.append(mk(1, "dup")) && events.size() == 4);  // failure: silent
        CueListEditor copy = o;
        CHECK(!copy.has_history_observer());
        CHECK(copy.append(mk(2, "two")) && events.size() == 4);
        CHECK(o.begin_transaction("tx"));
        CHECK(o.set_label(0, "x") && events.size() == 4);      // inside tx: silent
        CHECK(o.rollback_transaction() && events.size() == 4);
        CHECK(o.begin_transaction("tx2") && o.set_label(0, "y"));
        CHECK(o.commit_transaction() && events.size() == 5 &&
              events[4] == "0:tx2");
        std::string oenc = o.encode();
        CHECK(CueListEditor::decode(oenc, o));                 // over observed editor
        CHECK(o.has_history_observer() && events.size() == 6 &&
              events[5] == "3:");
        CHECK(o.append(mk(2, "due")) && events.size() == 7);
        o.clear_history();
        CHECK(events.size() == 8 && events[7] == "3:");
        o.set_history_observer(nullptr);
        CHECK(!o.has_history_observer() && o.append(mk(3, "tre")) &&
              events.size() == 8);
    }
    std::cout << "CHECK PASS " << passed << "/" << checks << "\n";
    return passed == checks ? 0 : 1;
}

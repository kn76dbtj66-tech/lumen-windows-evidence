// LUMEN play2 cue-list editing / timing defaults / executor page tests.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/playback2/playback2.cpp
//        src/play2/play2.cpp tests/play2/main.cpp -o /tmp/play2_tests
#include "lumen/play2/play2.hpp"

#include <chrono>
#include <cmath>
#include <iostream>

using namespace lumen::play2;
namespace pb = lumen::playback2;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static CueEntry cue(double n, const std::string& name = "") {
    CueEntry e;
    e.number = n;
    e.name = name.empty() ? "Cue " + std::to_string(static_cast<int>(n)) : name;
    e.values[100] = {0.8, AttrClass::Intensity};
    e.values[101] = {0.3, AttrClass::Position};
    return e;
}
static CueList makeList() {
    CueList l(1, "Main");
    CHECK(l.add(cue(1, "Open")));
    CHECK(l.add(cue(2, "Verse")));
    CHECK(l.add(cue(3, "Chorus")));
    l.clearHistory();
    return l;
}

static void testTimingInheritance() {
    auto show = TimingDefaults::theatrical();      // fade 3/3, pos 5
    TimingDefaults list{"List", {}};
    list.timing.fadeIn = 1.5;
    TimingPatch cuePatch;
    cuePatch.fadeOut = 0.25;
    cuePatch.perClass[AttrClass::Color].fadeIn = 7;
    auto r = resolveTiming(show, list, cuePatch);
    CHECK_NEAR(r.timing.fadeIn, 1.5, 1e-9);
    CHECK(r.provenance.at("fadeIn") == TimingSource::List);
    CHECK_NEAR(r.timing.fadeOut, 0.25, 1e-9);
    CHECK(r.provenance.at("fadeOut") == TimingSource::Cue);
    CHECK_NEAR(r.timing.delayIn, 0, 1e-9);
    CHECK(r.provenance.at("delayIn") == TimingSource::Builtin);
    CHECK(r.timing.curveIn.kind == pb::CurveKind::EaseInOut);
    CHECK(r.provenance.at("curveIn") == TimingSource::Show);
    CHECK(r.provenance.at("perClass.position.fadeIn") == TimingSource::Show);
    CHECK(r.provenance.at("perClass.color.fadeIn") == TimingSource::Cue);
    CHECK(r.explain().find("fadeIn=1.5 (list)") != std::string::npos);
    // Effective per-class: position from show, colour from cue, rest cue-level.
    CHECK_NEAR(effectiveFor(r.timing, AttrClass::Position).fadeIn, 5, 1e-9);
    CHECK_NEAR(effectiveFor(r.timing, AttrClass::Color).fadeIn, 7, 1e-9);
    CHECK_NEAR(effectiveFor(r.timing, AttrClass::Intensity).fadeIn, 1.5, 1e-9);
    // Presets + validation.
    CHECK(TimingDefaults::snap().timing.curveIn->kind == pb::CurveKind::SnapStart);
    CHECK_NEAR(TimingDefaults::concert().timing.fadeIn.value(), 0.5, 1e-9);
    CHECK(TimingDefaults::followShow().timing.trigger == TriggerMode::Follow);
    TimingPatch bad; bad.fadeIn = -1;
    CHECK(!bad.validate());
    bad.fadeIn = 1e9;
    CHECK(!bad.validate());
    TimingPatch badCurve; badCurve.curveIn = Curve::bezier(2, 0, 0, 1);
    CHECK(!badCurve.validate());
    // Overlay merges per-class field by field.
    TimingPatch a; a.perClass[AttrClass::Color].fadeIn = 1;
    TimingPatch b; b.perClass[AttrClass::Color].delayIn = 2;
    a.overlay(b);
    CHECK(a.perClass[AttrClass::Color].fadeIn == 1);
    CHECK(a.perClass[AttrClass::Color].delayIn == 2);
    CHECK(TimingPatch{}.empty());
    CHECK(!(a == TimingPatch{}));
}

static void testCueEditing() {
    CueList l = makeList();
    CHECK(!l.add(cue(2)));                                    // duplicate rejected
    CHECK(l.add(cue(2, "Verse 2"), DuplicatePolicy::Replace));
    CHECK(l.find(2)->name == "Verse 2");
    CueEntry ins = cue(-1, "Inserted");
    CHECK(l.insertAfter(1, ins));                             // auto 1.5
    CHECK(l.find(1.5) && l.find(1.5)->name == "Inserted");
    CueEntry pre = cue(-1, "Pre");
    CHECK(l.insertBefore(1, pre));                            // auto 0.5
    CHECK(l.find(0.5));
    CHECK(!l.insertAfter(99, cue(-1)));
    CHECK(l.numbers() == std::vector<double>({0.5, 1, 1.5, 2, 3}));
    CHECK(l.nextNumber(1.5).value() == 2);
    CHECK(l.prevNumber(1.5).value() == 1);
    CHECK(l.duplicate(3));                                    // auto 4, " copy"
    CHECK(l.find(4) && l.find(4)->name == "Chorus copy");
    CHECK(l.duplicate(3, 3.5));
    CHECK(!l.duplicate(3, 3.5));                              // collision
    CHECK(l.move(4, 10));
    CHECK(!l.move(10, 3));                                    // collision
    CHECK(l.moveBefore(10, 1));                               // between 0.5 and 1
    CHECK(l.numbers().front() == 0.5);
    CHECK(l.indexOf(l.numbers()[1]).value() == 1);
    CHECK(l.moveAfter(l.numbers()[1], 3));
    CHECK(l.rename(1, "Opening"));
    CHECK(l.setBlock(2, true) && l.find(2)->block);
    CHECK(l.setEnabled(2, false) && !l.find(2)->enabled);
    CHECK(l.setNote(1, "LX note") && l.setColor(1, "red"));
    CHECK(!l.rename(42, "nope"));
    // Values.
    CHECK(l.setValue(1, 102, {0.5, AttrClass::Color}));
    CHECK(!l.setValue(1, 102, {1.5, AttrClass::Color}));
    CHECK(l.mergeValues(1, {{103, {0.1, AttrClass::Beam}}}));
    CHECK(l.find(1)->values.size() == 4);
    CHECK(l.removeValue(1, 103));
    CHECK(!l.removeValue(1, 103));
    CHECK(l.replaceValues(1, {{100, {1, AttrClass::Intensity}}}));
    CHECK(l.find(1)->values.size() == 1);
    // Erase range / clear.
    CHECK(l.eraseRange(3, 99) || l.size() > 0);
    std::size_t before = l.size();
    CHECK(!l.eraseRange(500, 600));
    CHECK(l.size() == before);
    CHECK(l.erase(0.5));
    CHECK(!l.erase(0.5));
    // Invalid entries.
    CueEntry bad = cue(0);
    CHECK(!l.add(bad));
    bad = cue(50); bad.values[1] = {2, AttrClass::Intensity};
    CHECK(!l.add(bad));
}

static void testBatchAndRenumber() {
    CueList l = makeList();
    CHECK(l.add(cue(4, "Bridge")));
    TimingPatch p; p.fadeIn = 2;
    CHECK(l.batchPatchTiming({1, 3}, p));
    CHECK(l.find(1)->timing.fadeIn == 2 && !l.find(2)->timing.fadeIn);
    CHECK(!l.batchPatchTiming({1, 99}, p));                   // atomic
    CHECK(l.find(1)->timing.fadeIn == 2);
    CHECK(l.batchScaleTiming({1, 3}, 0.5));
    CHECK_NEAR(l.find(1)->timing.fadeIn.value(), 1, 1e-9);
    CHECK(!l.batchScaleTiming({1}, -1));
    CHECK(!l.batchScaleTiming({1}, 1e9));                     // out of range
    CHECK_NEAR(l.find(1)->timing.fadeIn.value(), 1, 1e-9);    // unchanged
    // Scale with bake: inherited fields become explicit then scale.
    CHECK(l.setDefaults(TimingDefaults::theatrical()));
    CHECK(l.batchScaleTiming({2}, 2, /*bakeFirst=*/true));
    CHECK_NEAR(l.find(2)->timing.fadeIn.value(), 6, 1e-9);
    CHECK(l.batchClearTiming({2}));
    CHECK(l.find(2)->timing.empty());
    CHECK(l.batchBakeTiming({2}));
    CHECK_NEAR(l.find(2)->timing.fadeIn.value(), 3, 1e-9);
    CHECK(l.batchRename({1, 2, 3}, "{i}. {name} [{n}]"));
    CHECK(l.find(1)->name == "1. Open [1]");
    CHECK(l.find(3)->name == "3. Chorus [3]");
    CHECK(l.batchSetBlock({1, 2}, true));
    CHECK(l.batchSetEnabled({4}, false));
    // Shift: [1,2] +0.5 must not alias; colliding shift fails atomically.
    CHECK(l.batchShift({1, 2}, 0.5));
    CHECK(l.numbers() == std::vector<double>({1.5, 2.5, 3, 4}));
    CHECK(!l.batchShift({3}, 1));                             // hits cue 4
    CHECK(l.numbers() == std::vector<double>({1.5, 2.5, 3, 4}));
    CHECK(!l.batchShift({1.5}, -2));                          // out of range
    CHECK(l.previewRenumber(10, 10) == std::vector<double>({10, 20, 30, 40}));
    CHECK(l.renumber(1, 1));
    CHECK(l.numbers() == std::vector<double>({1, 2, 3, 4}));
    CHECK(!l.renumber(0, 1));
    CHECK(!l.renumber(1, 0));
    CHECK(l.batchErase({2, 4}));
    CHECK(l.numbers() == std::vector<double>({1, 3}));
    CHECK(!l.batchErase({}));
    CHECK(!l.batchErase({1, 1}));
}

static void testUndoTransactions() {
    CueList l = makeList();
    CHECK(!l.canUndo() && !l.undo());
    CHECK(l.rename(1, "A"));
    CHECK(l.rename(1, "B"));
    CHECK(l.undo() && l.find(1)->name == "A");
    CHECK(l.undo() && l.find(1)->name == "Open");
    CHECK(l.redo() && l.find(1)->name == "A");
    CHECK(l.rename(1, "C"));                                  // clears redo
    CHECK(!l.canRedo());
    // Failed op leaves history untouched.
    bool couldUndo = l.canUndo();
    CHECK(!l.erase(99));
    CHECK(l.canUndo() == couldUndo);
    // Transaction = one undo step.
    l.beginTransaction();
    CHECK(l.add(cue(5)));
    CHECK(l.add(cue(6)));
    CHECK(!l.undo());                                         // inside txn
    l.endTransaction();
    CHECK(l.size() == 5);
    CHECK(l.undo());
    CHECK(l.size() == 3);
    CHECK(l.redo());
    CHECK(l.size() == 5);
}

static void testMergeSplitSearchStats() {
    CueList l = makeList();
    CueList other(2, "Other");
    CHECK(other.add(cue(1, "X")));
    CHECK(other.add(cue(2, "Y")));
    CHECK(!l.merge(other));                                   // collides
    CHECK(l.size() == 3);                                     // atomic
    CHECK(l.merge(other, 10));
    CHECK(l.find(11) && l.find(12));
    CHECK(l.merge(other, 0, DuplicatePolicy::Replace));
    CHECK(l.find(1)->name == "X");
    CueList tail;
    CHECK(l.splitAt(11, 3, "Tail", tail));
    CHECK(tail.size() == 2 && tail.name == "Tail");
    CHECK(!l.find(11));
    CHECK(!l.splitAt(99, 4, "No", tail));
    CueList part = l.extractRange(2, 3, 5, "Part");
    CHECK(part.size() == 2 && l.size() == 3);
    // Search / stats / validate.
    CHECK(l.setBlock(2, true));
    CueFilter f; f.nameContains = "chor";
    CHECK(l.search(f) == std::vector<double>({3}));
    f = CueFilter{}; f.block = true;
    CHECK(l.search(f) == std::vector<double>({2}));
    f = CueFilter{}; f.hasParam = 101;
    CHECK(l.search(f).size() == 3);
    auto st = l.stats();
    CHECK(st.cues == 3 && st.blockCues == 1 && st.distinctParams == 2);
    CueEntry empty = cue(9, "Empty");
    empty.values.clear();
    CHECK(l.add(empty));
    bool warned = false;
    for (auto& w : l.validate()) if (w.find("no values") != std::string::npos) warned = true;
    CHECK(warned);
    CHECK(l.describe().find("Cue list 1") != std::string::npos);
}

static void testSequenceInteropAndEngine() {
    CueList l = makeList();
    CHECK(l.setDefaults(TimingDefaults::concert()));
    TimingPatch p; p.fadeIn = 4;
    CHECK(l.patchTiming(2, p));
    CHECK(l.setEnabled(3, false));
    auto seq = l.toSequence();
    CHECK(seq.cues.size() == 2);                              // disabled skipped
    CHECK_NEAR(seq.cues[0].timing.fadeIn, 0.5, 1e-9);         // list default
    CHECK_NEAR(seq.cues[1].timing.fadeIn, 4, 1e-9);           // cue override
    CHECK(l.toSequence({}, true).cues.size() == 3);
    // Show defaults sit below list defaults.
    auto seq2 = l.toSequence(TimingDefaults::theatrical());
    CHECK_NEAR(seq2.cues[0].timing.fadeIn, 0.5, 1e-9);
    CHECK_NEAR(seq2.cues[0].timing.perClass.at(AttrClass::Position).fadeIn.value(),
               5, 1e-9);
    // Round-trip import: timing fully explicit.
    CueList back = CueList::fromSequence(seq);
    CHECK(back.size() == 2);
    CHECK(back.find(1)->timing.fadeIn == 0.5);
    // Apply to a real engine and play it.
    pb::PlaybackEngine engine;
    CHECK(l.applyToEngine(engine));
    ExecutorConfig cfg; cfg.id = {1, 1}; cfg.sequenceId = 1; cfg.autoStop = false;
    CHECK(engine.assign(cfg));
    CHECK(engine.gotoCue({1, 1}, 1, 0));
    CHECK(engine.setFader({1, 1}, 1, 0));
    auto out = engine.evaluate(10);                           // fade done
    CHECK_NEAR(out.at(100).value, 0.8, 1e-9);
}

static void testCueListPersistence() {
    CueList l = makeList();
    CHECK(l.setDefaults(TimingDefaults::theatrical()));
    TimingPatch p;
    p.fadeIn = 1.25; p.trigger = TriggerMode::Follow; p.followTime = 2.5;
    p.curveIn = Curve::bezier(0.1, 0.2, 0.3, 0.9);
    p.perClass[AttrClass::Beam].delayOut = 0.75;
    CHECK(l.patchTiming(2, p));
    CHECK(l.setNote(1, "tab\tand\nnewline \\ slash"));
    CHECK(l.setEnabled(3, false));
    std::string text = l.serialize();
    CueList back;
    CHECK(back.deserialize(text));
    CHECK(back.name == "Main" && back.size() == 3);
    CHECK(back.defaults.name == "Theatrical");
    CHECK(back.find(2)->timing == p);
    CHECK(back.find(1)->note == "tab\tand\nnewline \\ slash");
    CHECK(!back.find(3)->enabled);
    CHECK(back.serialize() == text);
    // Strict + atomic failures.
    CueList keep = makeList();
    CHECK(!keep.deserialize("garbage"));
    CHECK(!keep.deserialize(text.substr(0, text.size() / 2)));
    CHECK(keep.size() == 3 && keep.find(1)->name == "Open");
    CHECK(!keep.canUndo());  // failed deserializes pushed no history
    // Successful deserialize is undoable.
    CHECK(keep.deserialize(text));
    CHECK(keep.find(3) && !keep.find(3)->enabled);
    CHECK(keep.undo() && keep.find(1)->name == "Open");
}

static void testPageBank() {
    PageBank bank(10, 5);
    CHECK(bank.pageCount() == 1 && bank.currentPage() == 1);
    CHECK(bank.assignSequence({1, 1}, 1, "Main"));
    CHECK(!bank.assignSequence({1, 1}, 2, "Dupe"));           // occupied
    CHECK(bank.assignSequence({1, 1}, 2, "Replaced", true));
    CHECK(bank.slot({1, 1})->exec->sequenceId == 2);
    CHECK(!bank.assignSequence({1, 11}, 1, "Too far"));      // slot range
    CHECK(!bank.assignSequence({9, 1}, 1, "No page"));
    CHECK(bank.addPage(2, "FX"));
    CHECK(!bank.addPage(2));
    CHECK(!bank.addPage(6));                                  // page range
    CHECK(bank.batchAssignSequence(2, 1, 3, 7, "FX"));
    CHECK(bank.slot({2, 3})->exec->name == "FX 3");
    CHECK(!bank.batchAssignSequence(2, 3, 3, 7, "Clash"));    // atomic
    CHECK(bank.slot({2, 4}) == nullptr || bank.slot({2, 4})->empty());
    CHECK(bank.findBySequence(7).size() == 3);
    CHECK(bank.findByName("fx").size() == 3);
    CHECK(bank.occupiedSlots(2).size() == 3);
    CHECK(bank.emptySlots(2).size() == 7);
    // Move / swap / copy.
    CHECK(bank.moveExecutor({2, 1}, {2, 5}));
    CHECK(bank.slot({2, 1})->empty() && !bank.slot({2, 5})->empty());
    CHECK(!bank.moveExecutor({2, 5}, {2, 2}));                // occupied
    CHECK(bank.swapExecutors({2, 5}, {2, 2}));
    CHECK(bank.slot({2, 2})->exec->name == "FX 1");
    CHECK(bank.copyExecutor({2, 2}, {1, 2}));
    CHECK(bank.slot({1, 2})->exec->name == "FX 1");
    // Locked slots refuse edits incl. batch.
    CHECK(bank.setSlotLocked({1, 1}, true));
    CHECK(!bank.unassign({1, 1}));
    CHECK(!bank.batchClear({{1, 1}, {1, 2}}));
    CHECK(!bank.slot({1, 2})->empty());                       // atomic
    CHECK(bank.setSlotLocked({1, 1}, false));
    CHECK(bank.batchSetPriority({{1, 1}, {1, 2}}, pb::kPriorityHigh));
    CHECK(bank.slot({1, 2})->exec->priority == pb::kPriorityHigh);
    CHECK(!bank.batchSetPriority({{1, 1}}, 500));
    CHECK(bank.batchSetFixed({{1, 1}}, true));
    CHECK(bank.fixedExecutors().size() == 1);
    // Fixed shadowing warning (slot 1 also occupied on page 2? no: empty).
    CHECK(bank.assignSequence({2, 1}, 3, "Shadowed"));
    bool warned = false;
    for (auto& w : bank.validate())
        if (w.find("shadows") != std::string::npos) warned = true;
    CHECK(warned);
    // Pages: duplicate / move / swap / remove / navigation.
    CHECK(bank.duplicatePage(2, 3));
    CHECK(bank.slot({3, 2})->exec->id.page == 3);
    CHECK(!bank.duplicatePage(2, 3));
    CHECK(bank.movePage(3, 4));
    CHECK(!bank.page(3) && bank.page(4));
    CHECK(bank.swapPages(2, 4));
    CHECK(bank.slot({2, 2})->exec->id.page == 2);
    CHECK(!bank.removePage(2));                               // not empty
    CHECK(bank.setCurrentPage(4));
    CHECK(bank.nextPage());                                   // wraps to 1
    CHECK(bank.currentPage() == 1);
    CHECK(bank.prevPage());
    CHECK(bank.currentPage() == 4);
    CHECK(!bank.nextPage(false) || bank.currentPage() != 4);
    CHECK(bank.removePage(4, true));
    CHECK(bank.describe().find("Page bank") != std::string::npos);
    // Undo.
    std::size_t pagesBefore = bank.pageCount();
    CHECK(bank.addPage(5, "Extra"));
    CHECK(bank.undo() && bank.pageCount() == pagesBefore);
    CHECK(bank.redo() && bank.page(5));
}

static void testTemplatesDefaultsEngine() {
    PageBank bank(30, 99);
    CHECK(bank.applyTemplate(concertPageTemplate(1), true));
    CHECK(bank.slot({1, 5})->displayLabel() == "Strobe");
    CHECK(bank.slot({1, 5})->exec->buttonMode == pb::ButtonMode::Flash);
    CHECK(!bank.applyTemplate(buskingPageTemplate(1)));       // occupied
    CHECK(bank.applyTemplate(buskingPageTemplate(2)));
    CHECK(bank.slot({2, 6})->exec->priority == pb::kPrioritySwap);
    CHECK(bank.slot({2, 8})->exec->faderMode == pb::FaderMode::Speed);
    CHECK(bank.applyTemplate(theatricalPageTemplate(3)));
    CHECK(bank.slot({3, 1})->exec->killProtect);
    // Executor defaults.
    CHECK(bank.setDefaults(ExecutorDefaults::busking()));
    CHECK(bank.assignSequence({1, 20}, 9, "Bump"));
    CHECK(bank.slot({1, 20})->exec->buttonMode == pb::ButtonMode::Flash);
    ExecutorDefaults bad; bad.priority = 999;
    CHECK(!bank.setDefaults(bad));
    // Apply to engine, play, read back.
    CueList l = makeList();
    pb::PlaybackEngine engine;
    CHECK(l.applyToEngine(engine));
    PageBank show(10, 9);
    CHECK(show.assignSequence({1, 1}, 1, "Main"));
    CHECK(show.addPage(2, "Second"));
    CHECK(show.assignSequence({2, 1}, 1, "Main again"));
    CHECK(show.applyToEngine(engine));
    CHECK(engine.pages().size() == 2);
    CHECK(engine.view({2, 1}, 0).has_value());
    PageBank back(10, 9);
    CHECK(back.loadFromEngine(engine, 0));
    CHECK(back.pageCount() == 2);
    CHECK(back.slot({2, 1})->exec->name == "Main again");
    // Persistence round-trip incl. chase + locked + empty labelled slot.
    ExecutorConfig cfg = ExecutorDefaults{}.makeConfig({1, 3}, 5, "Chase\texec");
    pb::ChaseConfig chase; chase.enabled = true; chase.bpm = 132;
    chase.direction = pb::ChaseDirection::Bounce; chase.seed = 42;
    cfg.chase = chase; cfg.fixed = true; cfg.exclusiveGroup = 2;
    CHECK(show.assign({1, 3}, cfg));
    CHECK(show.setSlotLocked({1, 3}, true));
    CHECK(show.setSlotLabel({1, 4}, "Spare"));
    std::string text = show.serialize();
    PageBank restored(2, 2);
    CHECK(restored.deserialize(text));
    CHECK(restored.maxSlotsPerPage() == 10);
    CHECK(restored.slot({1, 3})->exec->name == "Chase\texec");
    CHECK(restored.slot({1, 3})->locked);
    CHECK(restored.slot({1, 3})->exec->chase->bpm == 132);
    CHECK(restored.slot({1, 3})->exec->chase->direction == pb::ChaseDirection::Bounce);
    CHECK(restored.slot({1, 4})->displayLabel() == "Spare");
    CHECK(restored.serialize() == text);
    CHECK(!restored.deserialize("LUMEN_PLAY2_PAGEBANK\t9\nend\n"));
    CHECK(restored.pageCount() == 2);                         // atomic
}

static void testPerf() {
    CueList l(1, "Big");
    l.beginTransaction();
    for (int i = 1; i <= 2000; ++i) CHECK(l.add(cue(i)));
    l.endTransaction();
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 50; ++i) {
        auto seq = l.toSequence(TimingDefaults::theatrical());
        CHECK(seq.cues.size() == 2000);
    }
    double ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - t0).count();
    std::cout << "play2 perf: 50 exports x 2000 cues = " << ms << " ms\n";
    CHECK(ms < 1000);
}

int main() {
    testTimingInheritance();
    testCueEditing();
    testBatchAndRenumber();
    testUndoTransactions();
    testMergeSplitSearchStats();
    testSequenceInteropAndEngine();
    testCueListPersistence();
    testPageBank();
    testTemplatesDefaultsEngine();
    testPerf();
    std::cout << "play2: " << g_checks << " checks, " << g_failures << " failures\n";
    return g_failures ? 1 : 0;
}

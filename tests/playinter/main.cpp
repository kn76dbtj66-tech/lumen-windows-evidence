// S13.90 playinter tests (model only). CHECK PASS n/n.
#include "lumen/playinter/playinter.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace lumen::playinter;

static int g_total = 0, g_pass = 0;
#define CHECK(cond)                                                            \
    do {                                                                       \
        ++g_total;                                                             \
        if (cond) ++g_pass;                                                    \
        else std::printf("FAIL line %d: %s\n", __LINE__, #cond);               \
    } while (0)

static Entry make(const char* id, const char* name, const char* cue, Kind kind, int page,
                  int slot, std::vector<std::string> tags, bool pinned = false,
                  bool locked = false) {
    Entry e;
    e.id = id; e.name = name; e.cueList = cue; e.kind = kind;
    e.page = page; e.slot = slot; e.tags = std::move(tags);
    e.pinned = pinned; e.locked = locked;
    return e;
}
static Registry seed() {
    Registry r;
    r.add(make("main-wash", "Main | Wash, 100%", "Wash Cues", Kind::Fader, 1, 1, {"wash", "front"}));
    r.add(make("back-wash", "Back Wash", "Wash Cues", Kind::Fader, 1, 2, {"wash", "back"}));
    r.add(make("beam-fx", "Beam FX", "Beam Chase", Kind::Effect, 1, 3, {"beam"}));
    r.add(make("spot", "Spot Solo", "Solo", Kind::Button, 1, 4, {"spot"}, true));
    r.add(make("house", "House Lights", "House", Kind::Master, 1, 5, {"house"}, false, true));
    r.add(make("strobe", "Strobe", "FX", Kind::Button, 2, 1, {"fx"}));
    return r;
}

int main() {
    // Registry validation.
    Registry r = seed();
    CHECK(r.size() == 6 && !r.empty());
    CHECK(!r.add(make("main-wash", "Dup", "", Kind::Fader, 1, 9, {}))); // duplicate id
    Entry bad = make("", "No Id", "", Kind::Fader, 1, 1, {});
    CHECK(!validEntry(bad) && !r.add(bad));
    bad = make("x", "X", "", Kind::Fader, 0, 1, {});
    CHECK(!r.add(bad)); // page out of range
    bad = make("x", "X", "", Kind::Fader, 1, 1, {});
    bad.level = 101.0;
    CHECK(!r.add(bad));
    bad.level = std::nan("");
    CHECK(!r.add(bad));
    bad.level = 50.0; bad.rate = 0.0;
    CHECK(!r.add(bad));
    CHECK(r.find("missing") == nullptr);
    CHECK(kindName(Kind::GroupMaster) == "group-master");
    CHECK(parseKind("FADER") == Kind::Fader && !parseKind("nope"));
    CHECK(stateName(State::Flashing) == "flashing");
    CHECK(parseState("Paused") == State::Paused && !parseState("nope"));
    CHECK(r.ids().front() == "main-wash" && r.ids().size() == 6);

    // Search / filter.
    Filter f; f.query = "WASH";
    CHECK(r.search(f).size() == 2);
    f = Filter{}; f.tag = "Front";
    CHECK(r.search(f).size() == 1);
    f = Filter{}; f.page = 2;
    CHECK(r.search(f) == std::vector<std::string>{"strobe"});
    f = Filter{}; f.kind = Kind::Button; f.sortByName = true;
    CHECK(r.search(f) == (std::vector<std::string>{"spot", "strobe"}));
    f = Filter{}; f.pinnedOnly = true;
    CHECK(r.search(f) == std::vector<std::string>{"spot"});
    f = Filter{}; f.query = "chase"; // cue list match
    CHECK(r.search(f) == std::vector<std::string>{"beam-fx"});
    f = Filter{}; f.activeOnly = true;
    CHECK(r.search(f).empty());

    // Single playback model.
    CHECK(r.go("main-wash"));
    CHECK(r.find("main-wash")->state == State::On && r.find("main-wash")->level == 100.0);
    CHECK(r.activeCount() == 1 && r.highestLevel() == 100.0);
    CHECK(r.setLevel("main-wash", 40.0) && r.find("main-wash")->level == 40.0);
    CHECK(r.nudgeLevel("main-wash", -15.0) && r.find("main-wash")->level == 25.0);
    CHECK(r.setLevel("main-wash", 250.0) && r.find("main-wash")->level == 100.0); // clamp
    CHECK(r.pause("main-wash") && r.find("main-wash")->state == State::Paused);
    CHECK(!r.pause("main-wash")); // already paused
    CHECK(r.release("main-wash") && r.find("main-wash")->state == State::Off &&
          r.find("main-wash")->level == 0.0);
    CHECK(r.flash("spot", true) && r.find("spot")->state == State::Flashing);
    CHECK(!r.flash("spot", true)); // already flashing
    CHECK(r.flash("spot", false) && r.find("spot")->state == State::Off);
    CHECK(!r.go("house"));            // locked refuses
    CHECK(!r.setLevel("house", 50.0));
    CHECK(!r.go("missing"));
    CHECK(!r.setLevel("spot", std::nan("")));
    CHECK(r.setLevel("beam-fx", 60.0) && r.find("beam-fx")->state == State::On);
    CHECK(r.setLevel("beam-fx", 0.0) && r.find("beam-fx")->state == State::Off);

    // Selection / focus.
    CHECK(r.select("main-wash") && r.isSelected("main-wash"));
    CHECK(r.select("beam-fx", true) && r.selection().size() == 2);
    CHECK(r.toggle("main-wash") && !r.isSelected("main-wash"));
    CHECK(!r.select("missing"));
    f = Filter{}; f.query = "wash";
    CHECK(r.selectAll(f) == 2);
    CHECK(r.selectRange("back-wash", "spot") == 3);
    CHECK(r.selection() == (std::vector<std::string>{"back-wash", "beam-fx", "spot"}));
    CHECK(r.selectRange("missing", "spot") == 0);
    CHECK(r.invertSelection() == 3 && r.isSelected("house"));
    r.clearSelection();
    CHECK(r.selection().empty());
    CHECK(r.setFocus("strobe") && r.focusId() == "strobe");
    CHECK(r.moveFocus(1) == "main-wash"); // wrap
    CHECK(r.moveFocus(-1) == "strobe");
    CHECK(!r.setFocus("missing"));

    // Batch ops (locked skipped, missing counted).
    BatchResult b = r.batchSetState({"main-wash", "back-wash", "house", "missing"}, State::On);
    CHECK(b.changed == 2 && b.skippedLocked == 1 && b.missing == 1);
    CHECK(r.activeCount() == 2);
    b = r.batchNudgeLevel({"main-wash", "back-wash"}, -30.0);
    CHECK(b.changed == 2 && r.find("main-wash")->level == 70.0);
    b = r.batchSetLevel({"main-wash"}, 10.0);
    CHECK(b.changed == 1 && r.find("main-wash")->level == 10.0);
    b = r.batchSetPriority({"main-wash"}, 500);
    CHECK(b.changed == 1 && r.find("main-wash")->priority == 100); // clamp
    b = r.batchAddTag({"main-wash", "back-wash"}, "live");
    CHECK(b.changed == 2);
    b = r.batchAddTag({"main-wash"}, "LIVE"); // no duplicate tag
    CHECK(r.find("main-wash")->tags.size() == 3);
    b = r.batchRemoveTag({"main-wash", "back-wash"}, "live");
    CHECK(b.changed == 2 && r.find("main-wash")->tags.size() == 2);
    b = r.batchMovePage({"strobe"}, 3);
    CHECK(b.changed == 1 && r.find("strobe")->page == 3);
    b = r.batchMovePage({"strobe"}, 0);
    CHECK(b.changed == 0 && b.missing == 1);
    b = r.batchPrefixName({"spot"}, "★ ");
    CHECK(b.changed == 1 && r.find("spot")->name.rfind("★ ", 0) == 0);
    f = Filter{}; f.activeOnly = true;
    CHECK(r.search(f).size() == 2);
    b = r.releaseAll();
    CHECK(b.changed == 2 && r.activeCount() == 0 && r.highestLevel() == 0.0);
    b = r.batchDelete({"strobe", "house", "missing"});
    CHECK(b.changed == 1 && b.skippedLocked == 1 && b.missing == 1 && r.size() == 5);

    // Rename / duplicate / remove / reorder.
    CHECK(r.rename("spot", "Spot Solo 2") && r.find("spot")->name == "Spot Solo 2");
    CHECK(!r.rename("house", "X")); // locked
    CHECK(!r.rename("spot", ""));
    r.go("beam-fx");
    CHECK(r.duplicate("beam-fx", "beam-fx-2"));
    CHECK(r.find("beam-fx-2")->state == State::Off && r.find("beam-fx-2")->level == 0.0);
    CHECK(!r.duplicate("beam-fx", "beam-fx-2"));
    CHECK(r.move("beam-fx-2", 0) && r.ids().front() == "beam-fx-2");
    CHECK(!r.move("beam-fx-2", 99));
    CHECK(!r.remove("house")); // locked
    CHECK(r.remove("beam-fx-2") && r.size() == 5);

    // Clipboard: pasted executors start Off.
    r.select("main-wash");
    r.select("beam-fx", true); // beam-fx is On
    CHECK(r.copySelection() == 2 && r.clipboardSize() == 2);
    CHECK(r.paste() == 2 && r.size() == 7);
    CHECK(r.find("main-wash-copy") != nullptr);
    CHECK(r.find("beam-fx-copy")->state == State::Off &&
          r.find("beam-fx-copy")->level == 0.0);
    CHECK(r.selection().size() == 2 && r.isSelected("main-wash-copy"));
    CHECK(r.paste() == 2 && r.find("main-wash-copy2") != nullptr); // unique ids

    // Context menu model.
    r.clearSelection();
    CHECK(r.contextActions() == (std::vector<std::string>{"select-all", "paste"}));
    r.select("beam-fx"); // active
    auto actions = r.contextActions();
    CHECK(std::find(actions.begin(), actions.end(), "release") != actions.end());
    CHECK(std::find(actions.begin(), actions.end(), "delete") != actions.end());
    r.select("house");
    actions = r.contextActions();
    CHECK(std::find(actions.begin(), actions.end(), "delete") == actions.end());

    // Input classification.
    CHECK(Registry::keyAction("space", false, false) == KeyAction::Go);
    CHECK(Registry::keyAction("G", false, false) == KeyAction::Go);
    CHECK(Registry::keyAction("p", false, false) == KeyAction::Pause);
    CHECK(Registry::keyAction("f", false, false) == KeyAction::Flash);
    CHECK(Registry::keyAction("r", false, false) == KeyAction::Release);
    CHECK(Registry::keyAction("a", true, false) == KeyAction::SelectAll);
    CHECK(Registry::keyAction("c", true, false) == KeyAction::Copy);
    CHECK(Registry::keyAction("v", true, false) == KeyAction::Paste);
    CHECK(Registry::keyAction("tab", false, true) == KeyAction::FocusPrev);
    CHECK(Registry::keyAction("escape", false, false) == KeyAction::ClearSelection);
    CHECK(Registry::keyAction("q", false, false) == KeyAction::None);
    CHECK(Registry::classifyGesture(100, 2.0, 1) == Gesture::Tap);
    CHECK(Registry::classifyGesture(600, 2.0, 1) == Gesture::LongPress);
    CHECK(Registry::classifyGesture(100, 80.0, 1) == Gesture::Drag);
    CHECK(Registry::classifyGesture(100, 2.0, 2) == Gesture::Pinch);
    CHECK(Registry::classifyGesture(10, 2.0, 1) == Gesture::None);
    CHECK(Registry::classifyGesture(-1, 2.0, 1) == Gesture::None);
    CHECK(Registry::wheelLevelDelta(2, false) == 10.0);
    CHECK(Registry::wheelLevelDelta(-2, true) == -1.0);

    // Accessibility.
    const auto nodes = r.a11yNodes();
    CHECK(nodes.size() == r.size());
    CHECK(nodes[0].role == "slider" && nodes[0].value == r.entries()[0].level);
    CHECK(nodes[0].description.find("page 1") != std::string::npos);
    r.clearSelection();
    CHECK(r.announceSelection() == "No executor selected");
    r.select("spot");
    CHECK(r.announceSelection().find("Spot Solo 2") != std::string::npos);
    r.select("main-wash", true);
    CHECK(r.announceSelection().find("2 executors") != std::string::npos);

    // Undo / redo.
    Registry u = seed();
    Registry fresh;
    CHECK(!fresh.canUndo() && !fresh.undo());
    u.go("main-wash");
    CHECK(u.canUndo() && u.undo() && u.find("main-wash")->state == State::Off);
    CHECK(u.canRedo() && u.redo() && u.find("main-wash")->state == State::On);
    u.undo();
    u.releaseAll(); // new mutation clears redo (nothing active: no push)
    u.go("spot");
    CHECK(!u.canRedo());

    // AI intent + Teach (never direct mutation).
    const Intent ok = r.proposeGo("spot");
    CHECK(ok.valid && ok.physicalOutputBlocked && ok.requiresOutputEnable);
    CHECK(ok.confidence > 0.5 && !ok.explanation.empty());
    CHECK(!r.proposeGo("house").valid);   // locked
    CHECK(!r.proposeGo("missing").valid); // unknown
    r.teach(true);
    r.teach(false, true);
    const TeachStats ts = r.teachStats();
    CHECK(ts.accepted == 1 && ts.rejected == 1 && ts.edited == 1);

    // Codec round-trip (escaped names, selection, focus, states).
    Registry c = seed();
    c.go("main-wash");
    c.setLevel("back-wash", 33.5);
    c.select("main-wash");
    c.select("spot", true);
    c.setFocus("beam-fx");
    const std::string encoded = c.encode();
    Registry restored;
    CHECK(restored.decode(encoded));
    CHECK(restored.size() == c.size() && restored.selection() == c.selection());
    CHECK(restored.focusId() == "beam-fx" && restored.activeCount() == 2);
    CHECK(restored.find("main-wash")->name == "Main | Wash, 100%");
    CHECK(std::abs(restored.find("back-wash")->level - 33.5) < 1e-9);
    CHECK(restored.encode() == encoded); // deterministic
    CHECK(!restored.canUndo());          // history not carried over

    // Corrupt / tampered codec rejected, registry untouched.
    Registry victim = seed();
    std::string tampered = encoded;
    tampered[tampered.find("Main")] = 'X';
    CHECK(!victim.decode(tampered) && victim.size() == 6);
    CHECK(!victim.decode("not a profile"));
    CHECK(!victim.decode(""));

    // Empty registry edges.
    Registry empty;
    CHECK(empty.moveFocus(1).empty() && empty.a11yNodes().empty());
    CHECK(empty.paste() == 0 && !empty.undo() && !empty.redo());
    CHECK(empty.activeCount() == 0 && empty.highestLevel() == 0.0);
    CHECK(empty.releaseAll().changed == 0);
    Registry empty2;
    CHECK(empty2.decode(empty.encode()) && empty2.empty());

    std::printf("CHECK PASS %d/%d\n", g_pass, g_total);
    return g_pass == g_total ? 0 : 1;
}

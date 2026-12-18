// Fixture editor depth tests (lumen::fix2). Standalone build: see README.md.
#include "lumen/fix2/fix2.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace lumen::fix2;

static int g_checks = 0, g_fails = 0;
#define CHECK(...)                                                                                \
    do {                                                                                           \
        ++g_checks;                                                                                \
        if (!(__VA_ARGS__)) {                                                                             \
            ++g_fails;                                                                             \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #__VA_ARGS__);                             \
        }                                                                                          \
    } while (0)
static bool near(double a, double b, double eps = 1e-6) { return std::abs(a - b) <= eps; }
static bool hasCode(const Issues& issues, const std::string& code) {
    for (const auto& i : issues)
        if (i.code == code) return true;
    return false;
}
static bool anyContains(const std::vector<std::string>& v, const std::string& needle) {
    for (const auto& s : v)
        if (s.find(needle) != std::string::npos) return true;
    return false;
}

static void testCommon() {
    CHECK(trim("  Pan fine \t") == "Pan fine");
    CHECK(containsCi("ColorAdd_R", "coloradd"));
    auto parts = partitionRange(0, 255, 8);
    CHECK(parts.size() == 8 && parts.front() == std::make_pair(0, 31) &&
          parts.back() == std::make_pair(224, 255));
    parts = partitionRange(0, 9, 3); // 4,3,3 remainder to earlier ranges
    CHECK(parts.size() == 3 && parts[0] == std::make_pair(0, 3) &&
          parts[2] == std::make_pair(7, 9));
    CHECK(partitionRange(0, 5, 7).empty());
    CHECK(partitionRange(5, 0, 2).empty());
    CHECK(uniqueName("Pan", {"Pan", "Pan 2"}) == "Pan 3");
    CHECK(uniqueName("Tilt", {"Pan"}) == "Tilt");
}

static void testChannelFunctions() {
    using CFE = ChannelFunctionEditor;
    Channel ch = makeChannel("Shutter", CFE::makeIntensity());
    CFE ed(ch);
    std::string err;
    CHECK(ed.replaceAll(CFE::makeShutterSet(), "shutter set", &err));
    CHECK(ed.size() == 3);
    CHECK(ed.coverage().full() && ed.coverage().clean());
    CHECK(ed.functionAt(0) == std::optional<std::size_t>(0));
    CHECK(ed.functionAt(100) == std::optional<std::size_t>(1));
    CHECK(ed.functionAt(256) == std::nullopt);
    CHECK(ed.labelAt(0).find("Closed") != std::string::npos);
    CHECK(ed.validate().empty());
    // interpolation inside strobe range
    auto phys = ed.physicalAt(255);
    CHECK(phys && phys->speedHz && near(*phys->speedHz, 20.0));
    phys = ed.physicalAt(240);
    CHECK(phys && phys->speedHz && near(*phys->speedHz, 1.0));

    // invalid adds rejected without state change
    ChannelFunction bad;
    bad.type = "Intensity";
    bad.dmxRange = {200, 100};
    CHECK(!ed.addFunction(bad, &err) && !err.empty());
    CHECK(ed.size() == 3);
    bad.dmxRange = {0, 300};
    CHECK(!ed.addFunction(bad, &err));

    // split + merge round-trip, physical endpoints follow
    CFE pan(makeChannel("Pan", CFE::makePan(540.0)));
    CHECK(pan.splitFunction(0, 128, &err));
    CHECK(pan.size() == 2);
    CHECK(pan.functions()[0].dmxRange == std::array<int, 2>{0, 127});
    CHECK(pan.functions()[1].dmxRange == std::array<int, 2>{128, 255});
    CHECK(pan.functions()[1].angleStartDeg && near(*pan.functions()[1].angleStartDeg, 0.0, 2.2));
    CHECK(!pan.splitFunction(0, 0, &err)); // at start: rejected
    CHECK(pan.mergeAdjacent(0, &err));
    CHECK(pan.size() == 1 && pan.functions()[0].dmxRange == std::array<int, 2>{0, 255});
    CHECK(pan.functions()[0].angleEndDeg && near(*pan.functions()[0].angleEndDeg, 270.0));

    // resize policies
    CFE rs(makeChannel("X", CFE::makeNoFunction(0, 255)));
    CHECK(rs.replaceAll({CFE::makeNoFunction(0, 99), CFE::makeIntensity(100, 199),
                         CFE::makeNoFunction(200, 255)}));
    CHECK(!rs.resizeFunction(1, 50, 199, ResizePolicy::RejectOverlap, &err));
    CHECK(rs.resizeFunction(1, 50, 220, ResizePolicy::ClampToNeighbours, &err));
    CHECK(rs.functions()[1].dmxRange == std::array<int, 2>{100, 199}); // clamped back
    CHECK(rs.resizeFunction(1, 50, 220, ResizePolicy::PushNeighbours, &err));
    CHECK(rs.functions()[0].dmxRange == std::array<int, 2>{0, 49});
    CHECK(rs.functions()[2].dmxRange == std::array<int, 2>{221, 255});
    CHECK(rs.coverage().clean());
    CHECK(!rs.resizeFunction(1, 0, 255, ResizePolicy::PushNeighbours, &err)); // would swallow

    // coverage gaps/overlaps + validation codes
    CFE messy(makeChannel("Y", CFE::makeIntensity(0, 100)));
    CHECK(messy.addFunction(CFE::makeColor("", 50, 150))); // overlap + missing colour
    const Coverage cov = messy.coverage();
    CHECK(cov.overlaps.size() == 1 && cov.overlaps[0] == std::make_pair(50, 100));
    CHECK(cov.gaps.size() == 1 && cov.gaps[0] == std::make_pair(151, 255));
    CHECK(cov.coveredValues == 151);
    const Issues issues = messy.validate();
    CHECK(hasCode(issues, "function.overlap") && hasCode(issues, "function.gap") &&
          hasCode(issues, "function.color.missing"));
    CHECK(hasErrors(issues));

    // normalize: clamp, sort, trim overlap, fill gap
    CFE norm(makeChannel("Z", CFE::makeIntensity(0, 255)));
    norm.apply("mess", [](Channel& c) {
        c.functions = {ChannelFunctionEditor::makeIntensity(100, 400),
                       ChannelFunctionEditor::makeNoFunction(-5, 120)};
    });
    const auto fixes = norm.normalize(true);
    CHECK(fixes.size() >= 3);
    CHECK(norm.coverage().full() && norm.coverage().clean());
    CHECK(norm.functions().front().dmxRange[0] == 0);
    CHECK(norm.normalize(true).empty()); // idempotent, no extra checkpoint
    CHECK(norm.undo());                  // back to messy
    CHECK(norm.coverage().overlaps.size() == 1);
    CHECK(norm.redo());
    CHECK(norm.coverage().clean());

    // wheel slots preset + search + duplicate/move/remove
    CFE gobo(makeChannel("Gobo", CFE::makeNoFunction(0, 255)));
    CHECK(gobo.replaceAll(CFE::makeWheelSlots("Gobo", {"Open", "Dots", "Star", "Lines"})));
    CHECK(gobo.size() == 4 && gobo.coverage().full());
    CHECK(gobo.functions()[2].slotNumber == std::optional<int>(3));
    CHECK(gobo.search("star").size() == 1);
    CHECK(gobo.duplicateFunction(0) && gobo.size() == 5);
    CHECK(gobo.removeFunction(1) && gobo.size() == 4);
    CHECK(gobo.moveFunction(3, 0));
    CHECK(gobo.functions()[0].comment == "Lines");
    gobo.sortByRange();
    CHECK(gobo.functions()[0].dmxRange[0] == 0);
    CHECK(describeFunction(gobo.functions()[0]).find("Gobo") != std::string::npos);
}

static void testModeEditor() {
    Mode mode = modeFromChannels("Standard", "5ch", {"Pan", "Pan fine", "Tilt", "Dimmer"});
    ModeEditor ed(mode, {"Pan", "Pan fine", "Tilt", "Dimmer", "Shutter"});
    CHECK(ed.footprint() == 4);
    CHECK(ed.appendSlot(std::nullopt));
    CHECK(ed.appendSlot("Shutter"));
    CHECK(ed.footprint() == 6);
    CHECK(ed.emptySlots() == std::vector<std::size_t>{4});
    CHECK(ed.indexOf("Tilt") == std::optional<std::size_t>(2));
    CHECK(ed.trimTrailingNulls() == 0); // null is not trailing
    CHECK(ed.compactNulls() == 1);
    CHECK(ed.footprint() == 5);
    CHECK(ed.moveSlot(4, 3)); // Shutter before Dimmer
    CHECK(ed.mode().channels[3] == std::optional<std::string>("Shutter"));
    CHECK(ed.swapSlots(3, 4));
    CHECK(ed.duplicateSlot(0));
    CHECK(ed.duplicateKeys() == std::vector<std::string>{"Pan"});
    CHECK(hasCode(ed.validate(), "mode.slot.duplicate"));
    CHECK(!hasCode(ed.validate(true), "mode.slot.duplicate"));
    CHECK(ed.removeSlots({0, 1, 99})); // batch, out-of-range ignored
    CHECK(ed.footprint() == 4);
    CHECK(ed.undo() && ed.footprint() == 6);
    CHECK(ed.redo() && ed.footprint() == 4);
    CHECK(ed.insertSlots(4, {"Pan", "Pan fine"}));
    CHECK(ed.unknownKeys().empty());
    CHECK(ed.setSlot(0, "Nope"));
    CHECK(ed.unknownKeys() == std::vector<std::string>{"Nope"});
    CHECK(hasCode(ed.validate(), "mode.slot.unknownChannel"));
    std::string err;
    CHECK(!ed.rename("  ", "", &err));
    CHECK(ed.rename("Extended", "6ch", &err));

    // patch preview incl. universe spill (virtual only)
    Mode big = modeFromChannels("Big", "", {"A", "B", "C", "D"});
    ModeEditor bigEd(big);
    auto pv = bigEd.patchPreview(2, 510);
    CHECK(pv && pv->slots.size() == 4);
    CHECK(pv && pv->slots[0].universe == 2 && pv->slots[0].address == 510);
    CHECK(pv && pv->slots[2].universe == 2 && pv->slots[2].address == 512);
    CHECK(pv && pv->slots[3].universe == 3 && pv->slots[3].address == 1);
    CHECK(pv && pv->endUniverse == 3 && pv->endAddress == 1);
    CHECK(pv && pv->universesSpanned == 2 && !pv->fitsOneUniverse);
    pv = bigEd.patchPreview(1, 1);
    CHECK(pv && pv->fitsOneUniverse && pv->endAddress == 4);
    CHECK(!bigEd.patchPreview(0, 1));
    CHECK(!bigEd.patchPreview(1, 513));

    // compare
    ModeEditor a(modeFromChannels("A", "", {"Pan", "Tilt", "Dimmer"}));
    const ModeDiff d = a.compare(modeFromChannels("B", "", {"Pan", "Dimmer", "Shutter"}));
    CHECK(!d.identical && d.commonPrefix == 1 && d.footprintDelta == 0);
    CHECK(d.added == std::vector<std::string>{"Shutter"});
    CHECK(d.removed == std::vector<std::string>{"Tilt"});
    CHECK(d.moved.size() == 1 && d.moved[0].first == "Dimmer");

    // fine adjacency warning needs channel info
    auto spot = FixtureEditor::movingHeadSpot("Acme", "Spot 1");
    auto med = spot.modeEditor(0);
    CHECK(med && med->validate().empty());
    CHECK(med && med->moveSlot(1, 4)); // Pan fine away from Pan
    CHECK(med && hasCode(med->validate(), "mode.fine.notAdjacent"));

    // derived modes
    const auto& def = spot.definition();
    const Mode basic = coarseOnlyMode(def, def.modes[0]);
    CHECK(basic.footprint() == 7); // 9 - 2 fine
    CHECK(basic.name.find("basic") != std::string::npos);
    Mode shuffled = modeFromChannels("S", "", {"Zoom", "Dimmer", "Pan", "Pan fine", "Shutter"});
    const Mode canon = canonicalOrderMode(def, shuffled);
    CHECK(canon.channels[0] == std::optional<std::string>("Dimmer"));
    CHECK(canon.channels[1] == std::optional<std::string>("Shutter"));
    CHECK(canon.channels[2] == std::optional<std::string>("Pan"));
    CHECK(canon.channels[3] == std::optional<std::string>("Pan fine"));
    const Mode noZoom = modeWithoutAttributes(def, def.modes[0], {"Zoom", "Focus"});
    CHECK(noZoom.footprint() == 7);
    CHECK(attributeRank("Dimmer") < attributeRank("Pan"));
    CHECK(attributeRank("Whatever") == 100);
}

static void testFixtureEditor() {
    std::string err;
    auto ed = FixtureEditor::rgbPar("Acme", "Par 64", true);
    CHECK(ed.valid());
    CHECK(ed.definition().modes[0].footprint() == 6);
    CHECK(!ed.dirty());
    const FixtureStats st = ed.stats();
    CHECK(st.channels == 6 && st.modes == 1 && st.maxFootprint == 6);
    CHECK(near(st.averageFunctionCoveragePercent, 100.0));
    CHECK(ed.searchChannels("coloradd").size() == 4);
    CHECK(ed.channelsByAttribute("Dimmer").size() == 1);
    CHECK(ed.unusedChannels().empty());
    CHECK(ed.channelUsageCount("Red") == 1);

    // identity/categories/links/physical validation
    CHECK(!ed.setIdentity("", "Par", "", &err));
    CHECK(ed.setIdentity(" Acme ", "Par 64 Pro", "P64", &err));
    CHECK(ed.definition().manufacturer == "Acme");
    CHECK(ed.setCategories({"Color Changer", " Color Changer ", "", "LED"}));
    CHECK(ed.definition().categories.size() == 2);
    CHECK(!ed.addCategory("LED"));
    CHECK(ed.addCategory("Par"));
    CHECK(ed.removeCategory("Par"));
    CHECK(ed.setLink("manual", "https://example.invalid/manual.pdf", &err));
    CHECK(!ed.setLink("manual", " ", &err));
    lumen::fixtures::Physical phys;
    phys.weightKg = -1.0;
    CHECK(!ed.setPhysical(phys, &err));
    phys.weightKg = 3.5;
    phys.powerW = 120.0;
    phys.lensDegreesMin = 40.0;
    phys.lensDegreesMax = 20.0;
    CHECK(!ed.setPhysical(phys, &err)); // min > max
    phys.lensDegreesMax = 60.0;
    CHECK(ed.setPhysical(phys, &err));

    // channel CRUD + referential integrity
    CHECK(!ed.addChannel(makeChannel("Red", ChannelFunctionEditor::makeColor("Red")), &err));
    auto preset = FixtureEditor::channelPreset("uv");
    CHECK(preset && preset->attribute == "ColorAdd_UV");
    CHECK(ed.addChannel(*preset, &err));
    CHECK(ed.unusedChannels() == std::vector<std::string>{"UV"});
    CHECK(hasCode(ed.validate(), "channel.unused"));
    CHECK(ed.renameChannel("UV", "Ultraviolet", &err));
    CHECK(!ed.renameChannel("Ultraviolet", "Red", &err));
    auto dup = ed.duplicateChannel("Red");
    CHECK(dup && *dup == "Red 2");
    CHECK(ed.definition().channels.at("Red 2").attribute == "ColorAdd_R");
    CHECK(ed.setChannelDefaults("Red 2", 10, 255, true, false, &err));
    CHECK(!ed.setChannelDefaults("Red 2", 300, std::nullopt, false, false, &err));

    // modes: uniqueness, duplicate, move, sub-editor commit
    CHECK(!ed.addMode(modeFromChannels("Standard", "", {"Dimmer"}), &err));
    CHECK(ed.addMode(modeFromChannels("Basic", "3ch", {"Red", "Green", "Blue"}), &err));
    auto dupMode = ed.duplicateMode(1);
    CHECK(dupMode && *dupMode == 2);
    CHECK(ed.definition().modes[2].name == "Basic copy");
    CHECK(ed.definition().modes[2].shortName.empty());
    CHECK(ed.moveMode(2, 1));
    CHECK(ed.removeMode(1));
    auto med = ed.modeEditor(1);
    CHECK(med && med->appendSlot("Ultraviolet"));
    CHECK(ed.commitModeEditor(1, *med, &err));
    CHECK(ed.definition().modes[1].footprint() == 4);
    CHECK(ed.unusedChannels() == std::vector<std::string>{"Red 2"});

    // channel-function sub-editor commit recomputes attribute
    auto cfe = ed.channelFunctionEditor("Red 2");
    CHECK(cfe && cfe->replaceAll({ChannelFunctionEditor::makeColor("Amber")}));
    CHECK(ed.commitChannelFunctionEditor("Red 2", *cfe, &err));
    CHECK(ed.definition().channels.at("Red 2").attribute == "ColorAdd_A");

    // remove with null-slot policy keeps footprint
    const int before = ed.definition().modes[0].footprint();
    CHECK(ed.removeChannel("Shutter", RemoveChannelPolicy::NullSlots));
    CHECK(ed.definition().modes[0].footprint() == before);
    CHECK(hasCode(ed.validate(), "mode.slot.empty"));
    CHECK(ed.undo());
    CHECK(ed.definition().channels.count("Shutter") == 1);
    CHECK(ed.redo());
    CHECK(ed.definition().channels.count("Shutter") == 0);
    CHECK(ed.undo());

    // selection + batch
    ed.clearSelection();
    ed.selectAll("coloradd");
    CHECK(ed.selection().size() == 6); // R,G,B,W,UV + Red 2 (amber, still ColorAdd_A)
    CHECK(ed.batchSetDefault(0) == 6);
    CHECK(ed.definition().channels.at("Red").defaultValue == std::optional<int>(0));
    CHECK(ed.batchSetInvert(true) == 6);
    auto copies = ed.batchDuplicate();
    CHECK(copies.size() == 6);
    CHECK(ed.selection().size() == 6);
    CHECK(ed.batchRemove(RemoveChannelPolicy::CompactSlots) == 6);
    CHECK(ed.selection().empty());

    // diff + finalize + JSON round-trip
    const auto diff = ed.diffSummary();
    CHECK(anyContains(diff, "model:"));
    CHECK(anyContains(diff, "channel added: Ultraviolet"));
    CHECK(anyContains(diff, "mode added: Basic"));
    std::string jsonErr;
    auto json = ed.exportJson(&jsonErr);
    CHECK(json.has_value());
    if (!json) std::printf("export error: %s\n", jsonErr.c_str());
    auto reopened = json ? FixtureEditor::fromJson(*json, &jsonErr) : std::nullopt;
    CHECK(reopened.has_value());
    if (reopened) {
        CHECK(reopened->definition().model == "Par 64 Pro");
        CHECK(reopened->definition().channels.size() == ed.definition().channels.size());
        CHECK(reopened->definition().modes.size() == ed.definition().modes.size());
        CHECK(reopened->diffSummary().empty());
    }
    CHECK(!FixtureEditor::fromJson("{not json", &jsonErr));

    // invalid fixture cannot finalize/export
    auto blank = FixtureEditor::blank("", "");
    Issues issues;
    CHECK(!blank.finalize(&issues));
    CHECK(hasCode(issues, "fixture.manufacturer.empty"));
    CHECK(hasCode(issues, "fixture.channels.empty"));
    CHECK(hasCode(issues, "fixture.modes.empty"));
    CHECK(!blank.exportJson(&jsonErr));
    CHECK(anyContains(blank.suggestImprovements(), "at least one mode"));
}

static void testFineAndTemplates() {
    std::string err;
    auto spot = FixtureEditor::movingHeadSpot("Acme", "Spot 1");
    CHECK(spot.valid());
    CHECK(spot.definition().modes[0].footprint() == 9);
    CHECK(spot.definition().channels.at("Pan").resolutionBits == 16);
    CHECK(spot.definition().channels.at("Pan fine").fineOf == "Pan");
    CHECK(spot.definition().modes[0].channels[1] == std::optional<std::string>("Pan fine"));
    CHECK(spot.stats().fineChannels == 2);
    // rename coarse rewrites fineOf + mode slots
    CHECK(spot.renameChannel("Pan", "Pan Axis", &err));
    CHECK(spot.definition().channels.at("Pan fine").fineOf == "Pan Axis");
    CHECK(spot.definition().modes[0].channels[0] == std::optional<std::string>("Pan Axis"));
    // removing coarse removes its fine channel and compacts slots
    CHECK(spot.removeChannel("Pan Axis", RemoveChannelPolicy::CompactSlots));
    CHECK(spot.definition().channels.count("Pan fine") == 0);
    CHECK(spot.definition().modes[0].footprint() == 7);
    CHECK(spot.undo() && spot.undo());
    CHECK(spot.definition().channels.count("Pan") == 1);
    // removing fine updates coarse
    CHECK(spot.removeChannel("Tilt fine", RemoveChannelPolicy::CompactSlots));
    CHECK(spot.definition().channels.at("Tilt").fineChannelAliases.empty());
    CHECK(spot.definition().channels.at("Tilt").resolutionBits == 8);
    CHECK(!spot.addFineChannel("Tilt fine", "", true, &err)); // gone / not coarse
    auto fine = spot.addFineChannel("Tilt", "", true, &err);
    CHECK(fine && *fine == "Tilt fine");
    CHECK(spot.definition().modes[0].footprint() == 9);
    CHECK(spot.valid());

    auto dim = FixtureEditor::dimmer("Acme", "Dim 1");
    CHECK(dim.valid() && dim.definition().modes[0].footprint() == 1);
    auto strobe = FixtureEditor::strobe("Acme", "Strobe 1");
    CHECK(strobe.valid() && strobe.definition().modes[0].footprint() == 2);
    CHECK(FixtureEditor::channelPreset("gobo")->attribute == "Gobo");
    CHECK(FixtureEditor::channelPreset("color-wheel")->attribute == "ColorWheel");
    CHECK(!FixtureEditor::channelPreset("nope"));
    // suggestions: dimmer template lacks physical data / manual
    CHECK(anyContains(dim.suggestImprovements(), "weight/power"));
    // spot already has fine pan/tilt: no such suggestion
    CHECK(!anyContains(spot.suggestImprovements(), "fine channel for Pan"));
}

static void testAutoFix() {
    auto ed = FixtureEditor::rgbPar("Acme", "Par");
    ed.apply("mess it up", [](FixtureDefinition& def) {
        def.manufacturer = "  Acme  ";
        def.categories = {"LED", "LED", " "};
        def.channels["Red"].defaultValue = 999;
        def.channels["Red"].attribute = "Wrong";
        def.channels["Green"].functions = {
            ChannelFunctionEditor::makeColor("Green", 100, 255),
            ChannelFunctionEditor::makeColor("Green", 0, 150)}; // overlap, unsorted
        def.modes[0].channels.push_back(std::nullopt);
    });
    CHECK(hasErrors(ed.validate()));
    const auto fixes = ed.autoFix();
    CHECK(fixes.size() >= 4);
    CHECK(ed.definition().manufacturer == "Acme");
    CHECK(ed.definition().categories.size() == 1);
    CHECK(ed.definition().channels.at("Red").defaultValue == std::optional<int>(255));
    CHECK(ed.definition().channels.at("Red").attribute == "ColorAdd_R");
    CHECK(ed.definition().modes[0].channels.back().has_value());
    CHECK(!hasCode(ed.validate(), "function.overlap"));
    CHECK(ed.autoFix().empty()); // clean now
    CHECK(ed.undo());            // one checkpoint undoes every fix
    CHECK(hasCode(ed.validate(), "function.overlap"));
}

int main() {
    testCommon();
    testChannelFunctions();
    testModeEditor();
    testFixtureEditor();
    testFineAndTemplates();
    testAutoFix();
    std::printf("fix2: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}

// Fixture depth-5 tests (lumen::fix5). Standalone build: see README.md.
#include "lumen/fix5/fix5.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

using namespace lumen::fix5;
namespace fixtures = lumen::fixtures;

static int g_checks = 0, g_fails = 0;
#define CHECK(...)                                                        \
    do {                                                                  \
        ++g_checks;                                                       \
        if (!(__VA_ARGS__)) {                                             \
            ++g_fails;                                                    \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #__VA_ARGS__); \
        }                                                                 \
    } while (0)
static bool near(double a, double b, double eps = 1e-6) { return std::abs(a - b) <= eps; }
template <typename T>
static bool contains(const std::vector<T>& v, const T& x) {
    return std::find(v.begin(), v.end(), x) != v.end();
}
static bool anyContains(const std::vector<std::string>& v, const std::string& sub) {
    for (const auto& s : v)
        if (s.find(sub) != std::string::npos) return true;
    return false;
}

// Definition from a slot layout; "<Attr>Fine" makes a fine channel.
static fixtures::FixtureDefinition makeDef(const std::string& mfr, const std::string& model,
                                           std::vector<std::string> layout) {
    fixtures::FixtureDefinition def;
    def.manufacturer = mfr;
    def.model = model;
    fixtures::Mode mode;
    mode.name = "Standard";
    std::map<std::string, int> seen;
    for (const std::string& slot : layout) {
        const bool fine = slot.size() > 4 && slot.substr(slot.size() - 4) == "Fine";
        const std::string attr = fine ? slot.substr(0, slot.size() - 4) : slot;
        const int n = ++seen[slot];
        const std::string key = n > 1 ? slot + " " + std::to_string(n) : slot;
        fixtures::Channel ch;
        ch.key = key;
        ch.attribute = attr;
        fixtures::ChannelFunction fn;
        if (attr == "Dimmer") fn.type = "Intensity";
        else if (attr.rfind("ColorAdd_", 0) == 0) {
            fn.type = "ColorIntensity";
            fn.color = attr == "ColorAdd_R" ? "Red" : attr == "ColorAdd_G" ? "Green"
                       : attr == "ColorAdd_B" ? "Blue" : "White";
        } else if (attr == "Shutter") {
            fn.type = "ShutterStrobe"; fn.dmxRange = {0, 15}; fn.shutterClosed = true;
            ch.functions.push_back(fn);
            fn = {}; fn.type = "ShutterStrobe"; fn.dmxRange = {16, 31}; fn.shutterOpen = true;
            ch.functions.push_back(fn);
            fn = {}; fn.type = "ShutterStrobe"; fn.dmxRange = {32, 255};
        } else if (attr == "ColorWheel") {
            fn.type = "WheelSlot"; fn.wheel = "Color"; fn.slotNumber = 1;
            fn.dmxRange = {0, 15}; fn.comment = "Open";
            ch.functions.push_back(fn);
            fn = {}; fn.type = "WheelSlot"; fn.wheel = "Color"; fn.slotNumber = 2;
            fn.dmxRange = {16, 31}; fn.color = "Red";
            ch.functions.push_back(fn);
            fn = {}; fn.type = "WheelSlot"; fn.wheel = "Color"; fn.slotNumber = 4;
            fn.dmxRange = {48, 63}; fn.color = "Blue";
        } else if (attr == "Maintenance") {
            fn.type = "NoFunction"; fn.dmxRange = {0, 99};
            ch.functions.push_back(fn);
            fn = {}; fn.type = "Maintenance"; fn.dmxRange = {100, 149};
            fn.comment = "Reset all";
            ch.functions.push_back(fn);
            fn = {}; fn.type = "Maintenance"; fn.dmxRange = {200, 255};
            fn.comment = "Lamp off";
        } else fn.type = attr;
        ch.functions.push_back(fn);
        if (fine) {
            ch.fineOf = attr;
            auto& coarse = def.channels[attr];
            coarse.fineChannelAliases.push_back(key);
            coarse.resolutionBits = 16;
        }
        def.channels[key] = ch;
        mode.channels.push_back(key);
    }
    def.modes.push_back(mode);
    return def;
}

static fixtures::FixtureDefinition spot(const std::string& mfr, const std::string& model) {
    auto def = makeDef(mfr, model,
                       {"Dimmer", "Shutter", "Pan", "PanFine", "Tilt", "TiltFine",
                        "ColorWheel", "Gobo", "Zoom", "Maintenance"});
    def.categories = {"Moving Head", "Spot"};
    def.physical.weightKg = 15.0;
    def.physical.powerW = 300.0;
    def.physical.dimensionsMm = std::array<double, 3>{300, 500, 300};
    def.physical.dmxConnector = "5-pin";
    def.links["manual"] = "https://example.invalid/manual";
    def.provenance.source = "LUMEN originals";
    return def;
}

// ------------------------------------------------------------- substitution
static void testCanonical() {
    CHECK(canonicalAttribute("Intensity") == "Dimmer");
    CHECK(canonicalAttribute("ColorAdd_White") == "ColorAdd_W");
    CHECK(canonicalAttribute("Pan") == "Pan");
    CHECK(canonicalAttribute("Whatever") == "Whatever");
    CHECK(std::string(toString(MapKind::Family)) == "family");
    CHECK(std::string(toString(SubstitutionVerdict::DropIn)) == "drop-in");
}

static void testDropInAndLoss() {
    auto src = spot("Acme", "Spot 200");
    auto same = spot("Other", "Spot 200 clone");
    auto rep = compareSubstitution(src, 0, same, 0);
    CHECK(rep.has_value());
    CHECK(rep->verdict == SubstitutionVerdict::DropIn);
    CHECK(near(rep->coveragePercent, 100.0) && near(rep->exactPercent, 100.0));
    CHECK(rep->score > 95.0);
    CHECK(rep->footprintDelta == 0 && rep->fitsAtStartAddress);
    CHECK(rep->lostAttributes.empty() && rep->gainedAttributes.empty());
    CHECK(rep->mappings.size() == 8); // coarse only: fine channels not mapped
    CHECK(!compareSubstitution(src, 9, same, 0).has_value());
    CHECK(!compareSubstitution(src, 0, same, 9).has_value());

    // Smaller target: loses Gobo/Zoom/Maintenance, pan/tilt drop to 8-bit.
    auto small = makeDef("Other", "Mini", {"Dimmer", "Shutter", "Pan", "Tilt", "ColorWheel"});
    rep = compareSubstitution(src, 0, small, 0);
    CHECK(rep->verdict == SubstitutionVerdict::Risky); // 5/8 = 62.5% coverage
    CHECK(near(rep->coveragePercent, 62.5));
    CHECK(contains(rep->lostAttributes, std::string("Gobo")));
    CHECK(contains(rep->lostAttributes, std::string("Zoom")));
    CHECK(rep->footprintDelta == -5);
    int downgrades = 0;
    for (const auto& m : rep->mappings) downgrades += m.resolutionDowngrade ? 1 : 0;
    CHECK(downgrades == 2);
    CHECK(anyContains(rep->warnings, "attribute lost: Gobo"));
    CHECK(anyContains(rep->migrationSteps, "drop programming for Gobo"));
    CHECK(anyContains(rep->migrationSteps, "patch Other Mini"));

    // Required attribute missing -> incompatible, score capped.
    SubstitutionOptions opt;
    opt.requiredAttributes = {"Gobo"};
    rep = compareSubstitution(src, 0, small, 0, opt);
    CHECK(rep->verdict == SubstitutionVerdict::Incompatible);
    CHECK(contains(rep->missingRequired, std::string("Gobo")));
    CHECK(rep->score <= 49.0);

    // No dimmer on target -> incompatible even with decent coverage.
    auto noDim = makeDef("Other", "NoDim",
                         {"Shutter", "Pan", "Tilt", "ColorWheel", "Gobo", "Zoom", "Maintenance"});
    rep = compareSubstitution(src, 0, noDim, 0);
    CHECK(rep->verdict == SubstitutionVerdict::Incompatible);

    // Patch fit: start near the end of the universe.
    opt = {};
    opt.startAddress = 508;
    rep = compareSubstitution(src, 0, same, 0, opt);
    CHECK(!rep->fitsAtStartAddress);
    CHECK(rep->endAddress == 517);
    CHECK(rep->verdict != SubstitutionVerdict::DropIn);
    CHECK(anyContains(rep->warnings, "past universe size"));
}

static void testAliasFamily() {
    auto src = makeDef("Acme", "Par", {"Dimmer", "ColorAdd_R", "ColorAdd_G",
                                       "ColorAdd_B", "ColorAdd_UV", "Shutter"});
    auto tgt = makeDef("Other", "Par2", {"Intensity", "ColorAdd_Red", "ColorAdd_G",
                                         "ColorAdd_B", "ColorAdd_W", "Shutter"});
    // makeDef gives attribute "Intensity"/"ColorAdd_Red" verbatim: alias map.
    auto rep = compareSubstitution(src, 0, tgt, 0);
    CHECK(rep.has_value());
    CHECK(near(rep->coveragePercent, 100.0)); // UV -> W via family
    CHECK(rep->exactPercent < 100.0);
    bool sawAlias = false, sawFamily = false;
    for (const auto& m : rep->mappings) {
        sawAlias = sawAlias || m.kind == MapKind::Alias;
        sawFamily = sawFamily || m.kind == MapKind::Family;
    }
    CHECK(sawAlias && sawFamily);
    CHECK(rep->verdict == SubstitutionVerdict::CompatibleWithLoss);

    SubstitutionOptions opt;
    opt.allowFamilyMapping = false;
    rep = compareSubstitution(src, 0, tgt, 0, opt);
    CHECK(contains(rep->lostAttributes, std::string("ColorAdd_UV")));
    CHECK(rep->coveragePercent < 100.0);
}

static void testRank() {
    auto src = spot("Acme", "Spot 200");
    std::vector<FixtureDefinition> lib;
    lib.push_back(src); // same identity: excluded
    lib.push_back(makeDef("Other", "Mini", {"Dimmer", "Shutter", "Pan", "Tilt"}));
    lib.push_back(spot("Other", "Spot clone"));
    auto ranked = rankSubstitutes(src, 0, lib);
    CHECK(ranked.size() == 2);
    CHECK(ranked[0].targetName.find("Spot clone") != std::string::npos);
    CHECK(ranked[0].score > ranked[1].score);
    CHECK(rankSubstitutes(src, 0, lib, {}, 1).size() == 1);
    CHECK(rankSubstitutes(src, 99, lib).empty());
}

static void testTranslate() {
    auto src = spot("Acme", "Spot 200");
    auto tgt = spot("Other", "Clone");
    // Wheel slot 2 (16..31) value 20 -> same slot on target, re-centred.
    auto tr = translateValue(src, "ColorWheel", 20, tgt, "ColorWheel");
    CHECK(tr.targetValue && *tr.targetValue == 20 && tr.exact);
    // Shutter open (16..31) -> open range.
    tr = translateValue(src, "Shutter", 24, tgt, "Shutter");
    CHECK(tr.targetValue && *tr.targetValue == 24 && tr.exact);
    // Dimmer continuous same type -> exact proportion.
    tr = translateValue(src, "Dimmer", 200, tgt, "Dimmer");
    CHECK(tr.targetValue && *tr.targetValue == 200 && tr.exact);
    // Maintenance range (100..149 reset) must never translate.
    tr = translateValue(src, "Maintenance", 120, tgt, "Maintenance");
    CHECK(!tr.targetValue.has_value());
    // NoFunction range likewise.
    tr = translateValue(src, "Maintenance", 50, tgt, "Maintenance");
    CHECK(!tr.targetValue.has_value());
    // Unknown channel.
    tr = translateValue(src, "Nope", 10, tgt, "Dimmer");
    CHECK(!tr.targetValue.has_value());
    // Cross-attribute with no matching function: proportional, not exact.
    tr = translateValue(src, "Zoom", 90, tgt, "Gobo");
    CHECK(tr.targetValue && *tr.targetValue == 90 && !tr.exact);
    // Out-of-range input is clamped, not wrapped.
    tr = translateValue(src, "Dimmer", 999, tgt, "Dimmer");
    CHECK(tr.targetValue && *tr.targetValue == 255);
}

// -------------------------------------------------------------------- audit
static void testAudit() {
    CHECK(normalizeIdentity("Acme ", "Spot-200!") == "acme spot 200");
    CHECK(normalizeIdentity("ACME", "spot  200") == "acme spot 200");
    CHECK(normalizeIdentity("", "").empty());

    auto empty = auditLibrary({});
    CHECK(empty.fixtureCount == 0);
    CHECK(!empty.healthScorePercent.has_value()); // no fake 100
    CHECK(!empty.meanCompletenessPercent.has_value());
    CHECK(anyContains(empty.summaryLines(), "empty library"));

    std::vector<FixtureDefinition> lib;
    lib.push_back(spot("Acme", "Spot 200"));       // complete
    lib.push_back(spot("acme", "Spot-200"));       // duplicate identity
    auto broken = makeDef("", "", {"Dimmer"});
    broken.modes[0].channels.push_back(std::string("Ghost")); // missing ref
    broken.channels["Orphan"] = fixtures::Channel{};
    broken.channels["Orphan"].key = "Orphan";
    broken.channels["Orphan"].attribute = "Zoom";
    lib.push_back(broken);

    auto audit = auditLibrary(lib);
    CHECK(audit.fixtureCount == 3);
    CHECK(audit.manufacturerCount == 1); // Acme/acme, empty excluded
    CHECK(audit.duplicateIdentityGroups == 1);
    CHECK(audit.fixturesInDuplicateGroups == 2);
    CHECK(audit.categoryCounts["Moving Head"] == 2);
    CHECK(audit.manufacturerCounts["Acme"] == 2);
    CHECK(audit.fieldCompletenessPercent["weight"] > 66.0);
    CHECK(audit.fieldCompletenessPercent["weight"] < 67.0);
    CHECK(audit.meanCompletenessPercent.has_value());
    CHECK(audit.healthScorePercent.has_value());
    CHECK(*audit.healthScorePercent < *audit.meanCompletenessPercent);
    CHECK(audit.minFootprint == 2 && audit.maxFootprint == 10);
    // Worst first: the broken fixture leads.
    CHECK(audit.health.front().errors >= 2);
    CHECK(contains(audit.health.front().issueCodes,
                   std::string("structure.missing_channel_ref")));
    CHECK(contains(audit.health.front().issueCodes,
                   std::string("structure.orphan_channels")));
    CHECK(audit.health.front().missingRefs == 1);
    CHECK(audit.health.front().orphanChannels == 1);
    // Remediation queue: highest priority first, structural before cosmetic.
    CHECK(!audit.remediation.empty());
    CHECK(audit.remediation.front().priority >= audit.remediation.back().priority);
    CHECK(audit.remediation.front().severity == lumen::fix2::Severity::Error);
    CHECK(audit.issueCounts["identity.duplicate"] == 2);
    CHECK(anyContains(audit.summaryLines(), "duplicate identity"));

    // Fine channels of a referenced coarse channel are not orphans.
    auto fineOnly = auditLibrary({spot("Acme", "Spot 200")});
    CHECK(fineOnly.health[0].orphanChannels == 0);
    CHECK(near(fineOnly.health[0].completenessPercent, 100.0));
    CHECK(fineOnly.healthScorePercent && near(*fineOnly.healthScorePercent, 100.0));

    // Delta: fixing the broken fixture improves the audit.
    std::vector<FixtureDefinition> fixed;
    fixed.push_back(spot("Acme", "Spot 200"));
    fixed.push_back(spot("Beta", "Wash 100"));
    fixed.push_back(spot("Gamma", "Beam 50"));
    auto after = auditLibrary(fixed);
    auto delta = compareAudits(audit, after);
    CHECK(delta.fixtureDelta == 0);
    CHECK(delta.healthDelta && *delta.healthDelta > 0);
    CHECK(delta.netImproved());
    CHECK(contains(delta.improved, std::string("identity.duplicate")));
    CHECK(delta.regressed.empty());
    auto reverse = compareAudits(after, audit);
    CHECK(!reverse.netImproved());
    CHECK(contains(reverse.regressed, std::string("identity.duplicate")));
}

// ------------------------------------------------------------------ profile
static void testWheels() {
    auto def = spot("Acme", "Spot 200");
    auto wheels = wheelInventory(def);
    CHECK(wheels.size() == 1);
    CHECK(wheels[0].wheel == "Color");
    CHECK(wheels[0].slots.size() == 3);
    CHECK(wheels[0].slots[0].slotNumber == 1 && wheels[0].slots[0].isOpen);
    CHECK(wheels[0].hasOpenSlot);
    CHECK(contains(wheels[0].missingSlotNumbers, 3));
    CHECK(wheels[0].slots[1].midValue() == 23);
    auto red = wheelSlotForColor(def, "color", "RED");
    CHECK(red && red->slotNumber == 2);
    CHECK(!wheelSlotForColor(def, "Color", "Magenta").has_value()); // no guessing
    CHECK(!wheelSlotForColor(def, "Gobo", "Red").has_value());
    CHECK(wheelInventory(makeDef("A", "B", {"Dimmer"})).empty());
}

static const SlotValue* slotFor(const ValuePlan& plan, const std::string& key) {
    for (const auto& v : plan.values)
        if (v.channelKey == key) return &v;
    return nullptr;
}

static void testValuePlans() {
    auto def = spot("Acme", "Spot 200");
    auto home = valuePlan(def, 0, PresetKind::Home);
    CHECK(home.has_value());
    CHECK(home->values.size() == 10);
    CHECK(slotFor(*home, "Dimmer")->value == 0);
    CHECK(slotFor(*home, "Shutter")->value == 23); // open range 16..31 mid
    CHECK(slotFor(*home, "Pan")->value == 128);
    CHECK(slotFor(*home, "PanFine")->value == 0); // exact 16-bit centre
    CHECK(slotFor(*home, "Maintenance")->value == 49); // NoFunction 0..99 mid
    CHECK(slotFor(*home, "Maintenance")->known);

    auto blackout = valuePlan(def, 0, PresetKind::Blackout);
    CHECK(slotFor(*blackout, "Dimmer")->value == 0);
    CHECK(slotFor(*blackout, "Shutter")->value == 7); // closed 0..15 mid
    CHECK(slotFor(*blackout, "Pan")->value == 128);   // blackout does not move

    auto highlight = valuePlan(def, 0, PresetKind::Highlight);
    CHECK(slotFor(*highlight, "Dimmer")->value == 255);
    CHECK(slotFor(*highlight, "Shutter")->value == 23);

    CHECK(!valuePlan(def, 9, PresetKind::Home).has_value());
    CHECK(std::string(toString(PresetKind::Blackout)) == "blackout");

    // Additive colour: highlight full, home 0.
    auto par = makeDef("Acme", "Par", {"Dimmer", "ColorAdd_R", "ColorAdd_G"});
    auto parHi = valuePlan(par, 0, PresetKind::Highlight);
    CHECK(slotFor(*parHi, "ColorAdd_R")->value == 255);
    auto parHome = valuePlan(par, 0, PresetKind::Home);
    CHECK(slotFor(*parHome, "ColorAdd_R")->value == 0);

    // Declared default wins for ordinary channels.
    par.channels["ColorAdd_R"].defaultValue = 42;
    parHome = valuePlan(par, 0, PresetKind::Home);
    CHECK(slotFor(*parHome, "ColorAdd_R")->value == 42);

    // Maintenance channel with no safe range: placeholder + caution, known=false.
    auto risky = makeDef("Acme", "Risky", {"Dimmer", "Maintenance"});
    risky.channels["Maintenance"].functions.clear();
    fixtures::ChannelFunction fn;
    fn.type = "Maintenance"; fn.dmxRange = {200, 255}; fn.comment = "Reset";
    risky.channels["Maintenance"].functions.push_back(fn);
    auto riskyHome = valuePlan(risky, 0, PresetKind::Home);
    CHECK(!slotFor(*riskyHome, "Maintenance")->known);
    CHECK(!riskyHome->cautions.empty());

    // Undefined mode slot: caution, no invented value.
    auto ghost = makeDef("Acme", "Ghost", {"Dimmer"});
    ghost.modes[0].channels.push_back(std::string("Nope"));
    auto ghostHome = valuePlan(ghost, 0, PresetKind::Home);
    CHECK(ghostHome->values.size() == 1);
    CHECK(anyContains(ghostHome->cautions, "undefined channel"));
}

static void testCommandsAndProfile() {
    auto def = spot("Acme", "Spot 200");
    auto cmds = maintenanceCommands(def);
    CHECK(cmds.size() == 2); // reset + lamp; NoFunction excluded
    CHECK(cmds[0].label == "Reset all");
    CHECK(cmds[0].safety == CommandSafety::Caution);
    CHECK(cmds[0].midValue == 124);
    CHECK(cmds[0].suggestedHoldMs == 3000);
    CHECK(cmds[1].safety == CommandSafety::Hazardous);
    CHECK(cmds[1].suggestedHoldMs == 5000);
    CHECK(std::string(toString(CommandSafety::Hazardous)) == "hazardous");
    CHECK(maintenanceCommands(makeDef("A", "B", {"Dimmer"})).empty());

    auto profile = operationalProfile(def);
    CHECK(profile.hasDimmer && profile.hasShutter && profile.hasPanTilt);
    CHECK(profile.hasColorWheel && !profile.hasAdditiveColor);
    CHECK(profile.modeCount == 1);
    CHECK(profile.minFootprint == 10 && profile.maxFootprint == 10);
    CHECK(contains(profile.distinctAttributes, std::string("Pan")));
    CHECK(anyContains(profile.cautions, "missing slot")); // colour wheel gap

    auto par = operationalProfile(makeDef("Acme", "Par", {"ColorAdd_R", "ColorAdd_G"}));
    CHECK(par.hasAdditiveColor && !par.hasDimmer);
    CHECK(anyContains(par.cautions, "no Dimmer"));
}

int main() {
    testCanonical();
    testDropInAndLoss();
    testAliasFamily();
    testRank();
    testTranslate();
    testAudit();
    testWheels();
    testValuePlans();
    testCommandsAndProfile();
    std::printf("fix5: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}

// LUMEN core2 tests: attribute registry, value scaling, fixture type library.
// Build from project root:
//   g++ -std=c++20 -Wall -Wextra -Iinclude src/core/json.cpp src/core2/*.cpp
//       tests/core2/main.cpp -o /tmp/core2_tests && /tmp/core2_tests
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

#include "lumen/core2/attribute_registry.hpp"
#include "lumen/core2/fixture_library.hpp"
#include "lumen/core2/scaling.hpp"
#include "lumen/core2/pan_tilt.hpp"
#include "lumen/core2/pan_tilt_c_api.h"

using namespace lumen::core2;
namespace sc = lumen::core2::scaling;
namespace pt = lumen::core2::pantilt;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond)                                                                            \
    do {                                                                                       \
        ++g_checks;                                                                            \
        if (!(cond)) {                                                                         \
            ++g_failures;                                                                      \
            std::cerr << "FAIL " << __LINE__ << ": " #cond "\n";                               \
        }                                                                                      \
    } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))
static bool contains(const std::vector<std::string>& v, const std::string& s) {
    return std::find(v.begin(), v.end(), s) != v.end();
}

// ------------------------------------------------------------------ registry
static void testRegistry() {
    auto reg = makeDefaultRegistry();
    CHECK(reg.size() >= 45);
    CHECK(reg.contains("Dimmer"));
    CHECK(reg.contains("dimmer"));
    CHECK(reg.contains("intensity"));          // alias
    CHECK(reg.contains("ColorAdd_R"));
    CHECK(reg.contains("color-add r"));        // separators/case forgiven
    CHECK(reg.contains("COLORADD_R"));
    CHECK(reg.contains("red"));                // alias
    CHECK(reg.canonicalName("colour wheel").value_or("") == "ColorWheel");
    CHECK(reg.canonicalName("gobo1").value_or("") == "Gobo");
    CHECK(!reg.canonicalName("flux-capacitor").has_value());
    CHECK(!reg.contains(""));
    CHECK(!reg.contains("   "));

    const AttributeDef* dimmer = reg.find("Dimmer");
    CHECK(dimmer && dimmer->merge == MergeMode::Htp);
    CHECK(dimmer && dimmer->family == AttributeFamily::Intensity);
    const AttributeDef* pan = reg.find("Pan");
    CHECK(pan && pan->bipolar && pan->defaultNormalized == 0.5);
    CHECK(pan && pan->hasPhysicalRange && pan->physicalMin == -270 && pan->physicalMax == 270);
    const AttributeDef* goboRot = reg.find("GoboRot");
    CHECK(goboRot && goboRot->wrap);
    CHECK(reg.find("Shutter")->defaultNormalized == 1.0);

    // Encoder order: Intensity family first, Generic last.
    auto all = reg.all();
    CHECK(all.front().family == AttributeFamily::Intensity);
    CHECK(all.back().family == AttributeFamily::Generic);
    CHECK(reg.byFamily(AttributeFamily::Color).size() >= 15);
    CHECK(contains([&] {
        std::vector<std::string> names;
        for (auto f : reg.familiesPresent()) names.push_back(toString(f));
        return names;
    }(), "Beam"));
    CHECK(familyFromString("colour") == AttributeFamily::Color);
    CHECK(!familyFromString("banana").has_value());
    CHECK(unitFromString("Hz") == AttributeUnit::Hertz);
    CHECK(unitFromString("%") == AttributeUnit::Percent);
    CHECK(toString(MergeMode::Htp) == "HTP");

    // Search + suggest
    CHECK(!reg.search("gobo").empty());
    CHECK(reg.search("").size() == reg.size());
    CHECK(reg.search("zzzznope").empty());
    CHECK(contains(reg.suggest("Dimer"), "Dimmer"));
    CHECK(contains(reg.suggest("pna"), "Pan"));
    CHECK(reg.suggest("Dimmer").empty()); // exact match needs no suggestion
    CHECK(reg.suggest("xyzzyplugh").empty());

    // Registration strictness
    AttributeRegistry empty;
    AttributeDef custom;
    custom.name = "LaserPower";
    custom.family = AttributeFamily::Beam;
    custom.aliases = {"laser"};
    CHECK(empty.registerAttribute(custom).ok);
    CHECK(empty.find("laser") && empty.find("laser")->displayName == "LaserPower");
    CHECK(!empty.registerAttribute(custom).ok); // duplicate name
    AttributeDef clash = custom;
    clash.name = "Other";
    clash.aliases = {"LASER"};
    CHECK(!empty.registerAttribute(clash).ok); // alias stolen
    AttributeDef badName = custom;
    badName.name = "9lives";
    badName.aliases = {};
    CHECK(!empty.registerAttribute(badName).ok);
    AttributeDef badDefault = custom;
    badDefault.name = "BadDefault";
    badDefault.aliases = {};
    badDefault.defaultNormalized = 1.5;
    CHECK(!empty.registerAttribute(badDefault).ok);
    AttributeDef badBipolar = custom;
    badBipolar.name = "BadBipolar";
    badBipolar.aliases = {};
    badBipolar.bipolar = true;
    badBipolar.defaultNormalized = 0.0;
    CHECK(!empty.registerAttribute(badBipolar).ok);
    AttributeDef badRange = custom;
    badRange.name = "BadRange";
    badRange.aliases = {};
    badRange.hasPhysicalRange = true;
    badRange.physicalMin = 10;
    badRange.physicalMax = 10;
    CHECK(!empty.registerAttribute(badRange).ok);

    // Replace keeps builtin protection; removal rules.
    AttributeDef dimmer2 = *reg.find("Dimmer");
    dimmer2.description = "updated";
    dimmer2.builtin = false;
    CHECK(reg.registerAttribute(dimmer2, true).ok);
    CHECK(reg.find("Dimmer")->builtin);
    CHECK(reg.find("Dimmer")->description == "updated");
    CHECK(!reg.unregisterAttribute("Dimmer").ok);        // builtin protected
    CHECK(reg.unregisterAttribute("Dimmer", true).ok);   // forced
    CHECK(!reg.contains("intensity"));                   // aliases go with it
    AttributeDef mine;
    mine.name = "MyAttr";
    CHECK(reg.registerAttribute(mine).ok);
    reg.clearUserAttributes();
    CHECK(!reg.contains("MyAttr"));
    CHECK(reg.contains("Pan")); // builtins survive

    CHECK(attributeKey("Color-Add_R!") == "coloraddr");
    CHECK(normalizeAttributeName(" color-add  r ") == "color_add_r");
    CHECK(isValidAttributeName("ColorAdd_R"));
    CHECK(!isValidAttributeName("_Pan"));
    CHECK(!isValidAttributeName("Pan Tilt"));
}

// ------------------------------------------------------------------- scaling
static void testScaling() {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    CHECK(sc::clampNormalized(nan) == 0.0);
    CHECK(sc::clampNormalized(inf) == 1.0);
    CHECK(sc::clampNormalized(-inf) == 0.0);
    CHECK_NEAR(sc::wrapNormalized(1.25), 0.25, 1e-12);
    CHECK_NEAR(sc::wrapNormalized(-0.1), 0.9, 1e-12);
    CHECK(sc::wrapNormalized(1.0) == 0.0);
    CHECK(sc::wrapNormalized(nan) == 0.0);

    CHECK(sc::percentToNormalized(50) == 0.5);
    CHECK(sc::percentToNormalized(250) == 1.0);
    CHECK(sc::normalizedToPercent(0.25) == 25.0);
    CHECK(sc::formatPercent(0.5) == "50%");
    CHECK(sc::formatPercent(0.505, 1) == "50.5%");
    CHECK_NEAR(sc::parseValue("50%").value_or(-1), 0.5, 1e-12);
    CHECK_NEAR(sc::parseValue("0.25").value_or(-1), 0.25, 1e-12);
    CHECK_NEAR(sc::parseValue("75").value_or(-1), 0.75, 1e-12); // bare >1 = percent
    CHECK_NEAR(sc::parseValue("128/255").value_or(-1), 128.0 / 255.0, 1e-12);
    CHECK_NEAR(sc::parseValue(" 100% ").value_or(-1), 1.0, 1e-12);
    CHECK(!sc::parseValue("banana").has_value());
    CHECK(!sc::parseValue("").has_value());
    CHECK(!sc::parseValue("1/0").has_value());
    CHECK(!sc::parseValue("50%%").has_value());

    CHECK(sc::isValidBits(16) && !sc::isValidBits(12));
    CHECK(sc::maxForBits(8) == 255 && sc::maxForBits(16) == 65535);
    CHECK(sc::maxForBits(32) == 0xFFFFFFFFu && sc::maxForBits(12) == 0);
    CHECK(sc::normalizedToDmx(0.5, 8) == 128); // round-to-nearest
    CHECK(sc::normalizedToDmx(0.5, 8, sc::Rounding::Floor) == 127);
    CHECK(sc::normalizedToDmx(0.5, 8, sc::Rounding::Ceil) == 128);
    CHECK(sc::normalizedToDmx(1.0, 16) == 65535);
    CHECK(sc::normalizedToDmx(nan, 8) == 0);
    CHECK(sc::normalizedToDmx(0.5, 12) == 0); // invalid bits
    CHECK_NEAR(sc::dmxToNormalized(128, 8), 128.0 / 255.0, 1e-12);
    CHECK(sc::dmxToNormalized(99999, 8) == 1.0); // clamped above max
    for (int bits : {8, 16, 24, 32}) {
        for (double v : {0.0, 0.1, 0.333, 0.5, 0.999, 1.0}) {
            auto bytes = sc::normalizedToBytes(v, bits);
            CHECK(bytes.size() == static_cast<std::size_t>(bits / 8));
            auto back = sc::bytesToNormalized(bytes.data(), bytes.size(), bits);
            CHECK(back.has_value());
            CHECK_NEAR(*back, v, 1.0 / static_cast<double>(sc::maxForBits(bits)) + 1e-12);
        }
    }
    CHECK(sc::normalizedToBytes(1.0, 16) == std::vector<std::uint8_t>({0xFF, 0xFF}));
    CHECK(sc::dmxToBytes(0x1234, 16) == std::vector<std::uint8_t>({0x12, 0x34}));
    std::uint8_t one = 7;
    CHECK(!sc::bytesToDmx(&one, 1, 16).has_value()); // wrong count
    CHECK(!sc::bytesToDmx(nullptr, 2, 16).has_value());
    auto cf = sc::normalizedToCoarseFine(0.5);
    CHECK(cf.coarse == 0x80 && cf.fine == 0x00);
    CHECK_NEAR(sc::coarseFineToNormalized(0xFF, 0xFF), 1.0, 1e-12);

    // Physical: pan -270..270, centre = 0deg
    CHECK_NEAR(sc::normalizedToPhysical(0.5, -270, 270), 0.0, 1e-12);
    CHECK_NEAR(sc::normalizedToPhysical(1.0, -270, 270), 270.0, 1e-12);
    CHECK_NEAR(sc::physicalToNormalized(135, -270, 270), 0.75, 1e-12);
    CHECK_NEAR(sc::physicalToNormalized(9999, -270, 270), 1.0, 1e-12); // clamped
    CHECK_NEAR(sc::normalizedToPhysical(0.0, -270, 270, true), 270.0, 1e-12); // inverted
    CHECK_NEAR(sc::physicalToNormalized(270, -270, 270, true), 0.0, 1e-12);
    CHECK(sc::physicalToNormalized(5, 5, 5) == 0.0); // degenerate, never NaN
    CHECK(sc::physicalToDmx(0, -270, 270, 16) == 32768);
    CHECK_NEAR(sc::dmxToPhysical(65535, 16, -270, 270), 270.0, 1e-9);
    CHECK_NEAR(sc::mapRange(5, 0, 10, 100, 200), 150.0, 1e-12);
    CHECK_NEAR(sc::mapRange(50, 0, 10, 100, 200), 200.0, 1e-12);          // clamped
    CHECK_NEAR(sc::mapRange(50, 0, 10, 100, 200, false), 600.0, 1e-12);   // unclamped
    CHECK(sc::formatPhysical(12.34, AttributeUnit::Degree) == "12.3 deg");
    CHECK(sc::formatPhysical(50, AttributeUnit::Percent, 0) == "50%");

    // Curves fix endpoints, monotonic, invertible
    for (auto kind : {sc::Curve::Linear, sc::Curve::Square, sc::Curve::Sqrt, sc::Curve::Gamma,
                      sc::Curve::SCurve, sc::Curve::Exponential}) {
        sc::CurveSpec curve{kind, 2.2};
        CHECK_NEAR(sc::applyCurve(0.0, curve), 0.0, 1e-12);
        CHECK_NEAR(sc::applyCurve(1.0, curve), 1.0, 1e-12);
        double prev = -1;
        for (int i = 0; i <= 20; ++i) {
            const double v = i / 20.0;
            const double y = sc::applyCurve(v, curve);
            CHECK(y >= prev);
            prev = y;
            CHECK_NEAR(sc::inverseCurve(y, curve), v, 1e-9);
        }
    }
    CHECK_NEAR(sc::applyCurve(0.5, {sc::Curve::Square, 2.2}), 0.25, 1e-12);
    CHECK_NEAR(sc::applyCurve(0.5, {sc::Curve::Gamma, 0.0}), 0.5, 1e-12); // bad gamma -> linear

    // Limits / snap / encoders / merge / fade
    CHECK_NEAR(sc::applyLimit(0.5, 0.2, 0.8), 0.5, 1e-12);
    CHECK_NEAR(sc::applyLimit(1.0, 0.2, 0.8), 0.8, 1e-12);
    CHECK_NEAR(sc::removeLimit(0.8, 0.2, 0.8), 1.0, 1e-12);
    CHECK(sc::removeLimit(0.5, 0.5, 0.5) == 0.0);
    CHECK_NEAR(sc::snap(0.53, 0.1), 0.5, 1e-12);
    CHECK_NEAR(sc::quantizeLevels(0.53, 11), 0.5, 1e-12);
    CHECK_NEAR(sc::encoderDelta(255), 1.0, 1e-12);
    CHECK_NEAR(sc::encoderDelta(255, true), 0.1, 1e-12);
    CHECK(sc::applyDelta(0.99, 0.1, false) == 1.0);
    CHECK_NEAR(sc::applyDelta(0.99, 0.1, true), 0.09, 1e-12);
    CHECK(sc::mergeValues(0.3, 0.8, MergeMode::Htp) == 0.8);
    CHECK(sc::mergeValues(0.8, 0.3, MergeMode::Htp) == 0.8);
    CHECK(sc::mergeValues(0.8, 0.3, MergeMode::Ltp) == 0.3);
    CHECK_NEAR(sc::lerp(0.0, 1.0, 0.25), 0.25, 1e-12);
    CHECK_NEAR(sc::crossfade(0.0, 1.0, 0.5, {sc::Curve::Square, 2.2}), 0.25, 1e-12);

    // ValueScale pipeline + reversibility
    sc::ValueScale scale;
    scale.bits = 16;
    scale.invert = true;
    scale.limitMin = 0.1;
    scale.limitMax = 0.9;
    scale.curve = {sc::Curve::Gamma, 2.2};
    CHECK(scale.valid());
    for (double v : {0.0, 0.25, 0.5, 0.75, 1.0}) {
        CHECK_NEAR(scale.removeNormalized(scale.applyNormalized(v)), v, 1e-9);
        CHECK_NEAR(scale.fromDmx(scale.toDmx(v)), v, 0.01);
        auto bytes = scale.toBytes(v);
        CHECK(bytes.size() == 2);
        CHECK_NEAR(scale.fromBytes(bytes.data(), bytes.size()).value_or(-1), v, 0.01);
    }
    CHECK(scale.toDmx(0.0) > scale.toDmx(1.0)); // inverted
    sc::ValueScale bad;
    bad.bits = 12;
    CHECK(!bad.valid());
    bad.bits = 8;
    bad.limitMin = bad.limitMax = 0.5;
    CHECK(!bad.valid());
    sc::ValueScale physical;
    physical.bits = 16;
    physical.hasPhysicalRange = true;
    physical.physicalMin = -270;
    physical.physicalMax = 270;
    CHECK_NEAR(physical.normalizedToPhysical(0.5), 0.0, 1e-12);
    CHECK(physical.physicalToDmx(270) == 65535);
    CHECK_NEAR(physical.dmxToPhysical(0), -270.0, 1e-9);
}

// ------------------------------------------------------------------- library
static FixtureLibrary sampleLibrary() {
    FixtureLibrary lib;
    lib.add(makeGenericDimmerType());
    lib.add(makeGenericRgbwType());
    lib.add(makeGenericMovingHeadType());
    return lib;
}

static void testLibraryBasics() {
    FixtureLibrary lib;
    CHECK(lib.empty());
    CHECK(lib.add(makeGenericDimmerType()).ok);
    CHECK(!lib.add(makeGenericDimmerType()).ok);          // duplicate id
    CHECK(lib.add(makeGenericDimmerType(), true).ok);     // replace
    CHECK(lib.add(makeGenericRgbwType()).ok);
    CHECK(lib.add(makeGenericMovingHeadType()).ok);
    CHECK(lib.size() == 3);
    CHECK(lib.contains("generic-rgbw"));
    CHECK(lib.get("nope") == nullptr);

    const FixtureType* mover = lib.get("generic-moving-head");
    CHECK(mover && mover->displayName() == "Generic Moving Head Spot");
    CHECK(mover->mode("STANDARD") != nullptr); // case-insensitive
    CHECK(mover->mode("standard")->footprint() == 15); // 11x8bit + pan/tilt 16bit... counted below
    CHECK(mover->minFootprint() == 5);
    CHECK(mover->maxFootprint() == mover->mode("standard")->footprint());
    auto panOffsets = mover->mode("standard")->attributeOffsets("pan");
    CHECK(panOffsets.size() == 1 && panOffsets[0] == 3);
    CHECK(mover->mode("standard")->firstChannel("Tilt")->bits == 16);
    CHECK(contains(mover->distinctAttributes(), "GoboRot"));
    CHECK(mover->hasCategory("moving head"));

    // Browser order + search/filter/stats
    CHECK(lib.list().front().manufacturer == "Generic");
    CHECK(contains(lib.search("rgbw"), "generic-rgbw"));
    CHECK(lib.search("zzzz").empty());
    LibraryFilter byAttr;
    byAttr.attribute = "coloradd_r"; // key-matched
    CHECK(lib.filter(byAttr) == std::vector<std::string>{"generic-rgbw"});
    LibraryFilter byFamily;
    byFamily.family = AttributeFamily::Position;
    CHECK(lib.filter(byFamily) == std::vector<std::string>{"generic-moving-head"});
    LibraryFilter small;
    small.maxFootprint = 5;
    CHECK(contains(lib.filter(small), "generic-dimmer"));
    CHECK(!contains(lib.filter(small), "generic-moving-head"));
    LibraryFilter byCat;
    byCat.category = "LED";
    CHECK(lib.filter(byCat) == std::vector<std::string>{"generic-rgbw"});
    CHECK(lib.manufacturers() == std::vector<std::string>{"Generic"});
    CHECK(contains(lib.categories(), "Moving Head"));
    auto stats = lib.stats();
    CHECK(stats.typeCount == 3 && stats.modeCount == 6);
    CHECK(stats.largestFootprint == mover->maxFootprint());
    CHECK_NEAR(stats.averageModesPerType, 2.0, 1e-12);
    CHECK(lib.validateAll().empty() ||
          !hasErrors(lib.validateAll().front().second)); // warnings allowed, errors not

    // Clone / rename / remove / update
    CHECK(lib.cloneType("generic-dimmer", "dimmer-copy").ok);
    CHECK(!lib.cloneType("generic-dimmer", "dimmer-copy").ok);
    CHECK(!lib.cloneType("nope", "x").ok);
    CHECK(lib.renameId("dimmer-copy", "dimmer-2").ok);
    CHECK(!lib.renameId("dimmer-2", "generic-rgbw").ok);
    CHECK(!lib.renameId("dimmer-2", "bad id!").ok);
    FixtureType edited = *lib.get("dimmer-2");
    edited.model = "Dimmer Mk2";
    CHECK(lib.update(edited).ok);
    CHECK(lib.get("dimmer-2")->model == "Dimmer Mk2");
    edited.id = "ghost";
    CHECK(!lib.update(edited).ok);
    CHECK(lib.remove("dimmer-2").ok);
    CHECK(!lib.remove("dimmer-2").ok);
}

static void testValidation() {
    auto reg = makeDefaultRegistry();
    FixtureType bad;
    bad.id = "bad id!";
    bad.modes = {{"m", {{"Dimmer", 12, 2.0}}}}; // bits + default wrong too
    auto issues = validateFixtureType(bad, reg);
    CHECK(hasErrors(issues));
    auto hasCode = [&](const std::string& code) {
        return std::any_of(issues.begin(), issues.end(),
                           [&](const ValidationIssue& i) { return i.code == code; });
    };
    CHECK(hasCode("invalid-id"));
    CHECK(hasCode("invalid-bits"));
    CHECK(hasCode("invalid-default"));

    FixtureType unknown;
    unknown.id = "unknown-attr";
    unknown.manufacturer = "Acme";
    unknown.model = "X";
    unknown.modes = {{"m", {{"Dimer", 8, 0.0}}}}; // typo
    issues = validateFixtureType(unknown, reg, true);
    CHECK(hasErrors(issues));
    CHECK(issues.front().message.find("Dimmer") != std::string::npos); // suggestion
    issues = validateFixtureType(unknown, reg, false);                 // lenient import
    CHECK(!hasErrors(issues));

    FixtureType warnings;
    warnings.id = "warn-me";
    warnings.manufacturer = "Acme";
    warnings.model = "Y";
    warnings.modes = {{"m", {{"Pan", 16, 0.5}, {"ColorAdd_R", 8, 0.0}, {"ColorAdd_R", 8, 0.0}}}};
    issues = validateFixtureType(warnings, reg);
    CHECK(!hasErrors(issues));
    auto warnCode = [&](const std::string& code) {
        return std::any_of(issues.begin(), issues.end(),
                           [&](const ValidationIssue& i) { return i.code == code; });
    };
    CHECK(warnCode("pan-tilt-mismatch"));
    CHECK(warnCode("color-without-dimmer"));
    CHECK(warnCode("duplicate-attribute"));

    FixtureType huge;
    huge.id = "huge";
    huge.manufacturer = "Acme";
    huge.model = "Matrix";
    ModeSpec mode{"big", {}};
    for (int i = 0; i < 513; ++i) mode.channels.push_back({"Dimmer", 8, 0.0});
    huge.modes = {mode};
    CHECK(hasErrors(validateFixtureType(huge, reg))); // >512 footprint

    FixtureType dupModes = makeGenericDimmerType();
    dupModes.modes.push_back(dupModes.modes.front());
    CHECK(hasErrors(validateFixtureType(dupModes, reg)));

    // Library admission enforces validation; strictness is switchable.
    FixtureLibrary strictLib;
    CHECK(!strictLib.add(unknown).ok);
    FixtureLibrary lenientLib(makeDefaultRegistry(), false);
    CHECK(lenientLib.add(unknown).ok);

    // channelScale: registry range narrowed by fixture
    ChannelSpec pan{"Pan", 16, 0.5};
    auto scale = channelScale(pan, reg);
    CHECK(scale.hasPhysicalRange && scale.physicalMin == -270);
    pan.physicalMin = -315;
    pan.physicalMax = 315;
    pan.invert = true;
    scale = channelScale(pan, reg);
    CHECK(scale.physicalMax == 315 && scale.invert && scale.bits == 16);
}

static void testEditing() {
    FixtureLibrary lib = sampleLibrary();
    CHECK(lib.addMode("generic-dimmer", {"4ch", {{"Dimmer", 8, 0}, {"Dimmer", 8, 0},
                                                  {"Dimmer", 8, 0}, {"Dimmer", 8, 0}}})
              .ok);
    CHECK(lib.get("generic-dimmer")->modes.size() == 3);
    CHECK(!lib.addMode("generic-dimmer", {"4CH", {{"Dimmer", 8, 0}}}).ok); // dup name, any case
    CHECK(!lib.addMode("ghost", {"x", {{"Dimmer", 8, 0}}}).ok);
    CHECK(lib.duplicateMode("generic-dimmer", "1ch", "1ch-copy").ok);
    CHECK(lib.renameMode("generic-dimmer", "1ch-copy", "single").ok);
    CHECK(lib.removeMode("generic-dimmer", "single").ok);
    CHECK(!lib.removeMode("generic-dimmer", "single").ok);

    // Channel ops, all atomic: a rejected edit leaves the type untouched.
    const std::size_t before = lib.get("generic-rgbw")->mode("5ch")->channels.size();
    CHECK(lib.appendChannel("generic-rgbw", "5ch", {"Strobe", 8, 0}).ok);
    CHECK(lib.get("generic-rgbw")->mode("5ch")->channels.size() == before + 1);
    CHECK(!lib.appendChannel("generic-rgbw", "5ch", {"NoSuchAttr", 8, 0}).ok);
    CHECK(lib.get("generic-rgbw")->mode("5ch")->channels.size() == before + 1);
    CHECK(lib.insertChannel("generic-rgbw", "5ch", 0, {"Shutter", 8, 1}).ok);
    CHECK(lib.get("generic-rgbw")->mode("5ch")->channels.front().attribute == "Shutter");
    CHECK(!lib.insertChannel("generic-rgbw", "5ch", 99, {"Shutter", 8, 1}).ok);
    CHECK(lib.moveChannel("generic-rgbw", "5ch", 0, 2).ok);
    CHECK(lib.get("generic-rgbw")->mode("5ch")->channels[2].attribute == "Shutter");
    CHECK(!lib.moveChannel("generic-rgbw", "5ch", 0, 99).ok);
    CHECK(lib.setChannel("generic-rgbw", "5ch", 0, {"Dimmer", 16, 0}).ok);
    CHECK(lib.get("generic-rgbw")->mode("5ch")->channels[0].bits == 16);
    CHECK(!lib.setChannel("generic-rgbw", "5ch", 0, {"Dimmer", 12, 0}).ok); // invalid bits
    CHECK(lib.get("generic-rgbw")->mode("5ch")->channels[0].bits == 16);   // unchanged
    CHECK(lib.removeChannel("generic-rgbw", "5ch", 0).ok);
    CHECK(!lib.removeChannel("generic-rgbw", "no-mode", 0).ok);

    // Removing the last mode / last channel is refused by validation.
    FixtureLibrary single;
    FixtureType one = makeGenericDimmerType();
    one.modes = {one.modes.front()};
    CHECK(single.add(one).ok);
    CHECK(!single.removeMode(one.id, "1ch").ok);
    CHECK(!single.removeChannel(one.id, "1ch", 0).ok);
    CHECK(single.get(one.id)->modes.size() == 1);
}

static void testDiffCompatMergeJson() {
    FixtureType before = makeGenericMovingHeadType();
    FixtureType after = before;
    CHECK(diffTypes(before, after).identical());
    after.modes[0].channels.push_back({"Frost", 8, 0});        // added (2nd frost)
    after.modes[0].channels[0].bits = 16;                      // dimmer resolution up
    after.modes.erase(after.modes.begin() + 1);                // basic mode gone
    after.modes.push_back({"extended", {{"Dimmer", 8, 0}}});   // new mode
    auto diff = diffTypes(before, after);
    CHECK(!diff.identical());
    CHECK(contains(diff.removedModes, "basic"));
    CHECK(contains(diff.addedModes, "extended"));
    CHECK(diff.modeDiffs.size() == 1);
    CHECK(contains(diff.modeDiffs[0].addedChannels, "Frost"));
    CHECK(diff.modeDiffs[0].footprintAfter == diff.modeDiffs[0].footprintBefore + 2);
    CHECK(!diff.modeDiffs[0].changedChannels.empty());
    CHECK(diff.modeDiffs[0].changedChannels[0].detail.find("bits 8 -> 16") != std::string::npos);

    FixtureType reordered = before;
    std::swap(reordered.modes[0].channels[0], reordered.modes[0].channels[1]);
    auto reorderDiff = diffTypes(before, reordered);
    CHECK(!reorderDiff.identical()); // offsets moved even though multiset is equal

    auto compat = compatibility(makeGenericRgbwType(), makeGenericDimmerType());
    CHECK(contains(compat.common, "Dimmer"));
    CHECK(contains(compat.missing, "ColorAdd_R"));
    CHECK(compat.coverage < 1.0 && compat.coverage > 0.0);
    auto self = compatibility(makeGenericRgbwType(), makeGenericRgbwType(), "5ch", "5ch");
    CHECK(self.coverage == 1.0 && self.missing.empty());

    // Merge policies
    FixtureLibrary lib = sampleLibrary();
    FixtureLibrary other;
    FixtureType changed = makeGenericDimmerType();
    changed.model = "Dimmer Changed";
    CHECK(other.add(changed).ok);
    FixtureType fresh = makeGenericDimmerType();
    fresh.id = "fresh-dimmer";
    CHECK(other.add(fresh).ok);

    auto report = lib.merge(other, ConflictPolicy::Skip);
    CHECK(report.added == 1 && report.skipped == 1 && report.clean());
    CHECK(lib.get("generic-dimmer")->model == "Dimmer"); // untouched
    report = lib.merge(other, ConflictPolicy::Replace);
    CHECK(report.replaced == 2); // both ids exist by now
    CHECK(lib.get("generic-dimmer")->model == "Dimmer Changed");
    report = lib.merge(other, ConflictPolicy::Rename);
    CHECK(report.renamed == 2);
    CHECK(lib.contains("generic-dimmer-2") && lib.contains("fresh-dimmer-2"));

    // Atomic merge with a broken incoming type applies nothing.
    FixtureLibrary broken(makeDefaultRegistry(), false);
    FixtureType badType;
    badType.id = "broken";
    badType.modes = {{"m", {{"NoSuchAttr", 8, 0}}}};
    CHECK(broken.add(badType).ok); // lenient there, strict here
    const std::size_t sizeBefore = lib.size();
    report = lib.merge(broken, ConflictPolicy::Skip, true);
    CHECK(!report.clean() && report.added == 0);
    CHECK(lib.size() == sizeBefore);
    report = lib.merge(broken, ConflictPolicy::Skip, false);
    CHECK(!report.clean());
    CHECK(lib.size() == sizeBefore); // the only incoming type was invalid

    // JSON round-trip is lossless and stable.
    FixtureLibrary original = sampleLibrary();
    const std::string json = original.exportJson();
    CHECK(json.find("lumen-core2-library/1") != std::string::npos);
    FixtureLibrary restored;
    report = restored.importJson(json, ConflictPolicy::Skip);
    CHECK(report.clean() && report.added == 3);
    CHECK(restored.list() == original.list());
    CHECK(restored.exportJson() == json);
    report = restored.importJson(json, ConflictPolicy::Skip);
    CHECK(report.skipped == 3 && report.added == 0);
    CHECK(!restored.importJson("{not json", ConflictPolicy::Skip).clean());
    CHECK(!restored.importJson(R"({"format":"other/9","types":[]})", ConflictPolicy::Skip).clean());
    // Atomic import with one bad entry imports none.
    const std::string mixed =
        R"({"format":"lumen-core2-library/1","types":[
             {"id":"ok-one","manufacturer":"A","model":"B","modes":[{"name":"m","channels":[{"attribute":"Dimmer"}]}]},
             {"id":"bad-one","modes":[{"name":"m","channels":[{"attribute":"NoSuchAttr"}]}]}]})";
    FixtureLibrary atomicLib;
    report = atomicLib.importJson(mixed, ConflictPolicy::Skip, true);
    CHECK(!report.clean() && atomicLib.empty());
    report = atomicLib.importJson(mixed, ConflictPolicy::Skip, false);
    CHECK(!report.clean() && atomicLib.contains("ok-one") && !atomicLib.contains("bad-one"));
}

static void testPerfSanity() {
    // Not a budget gate (that lives in the perf suite); just proves the
    // registry/library paths are not accidentally quadratic at catalog scale.
    FixtureLibrary lib;
    for (int i = 0; i < 500; ++i) {
        FixtureType t = makeGenericMovingHeadType();
        t.id = "mover-" + std::to_string(i);
        t.model = "Mover " + std::to_string(i);
        CHECK(lib.add(t).ok);
    }
    const auto start = std::chrono::steady_clock::now();
    std::size_t hits = 0;
    for (int i = 0; i < 200; ++i) hits += lib.search("mover 42").size();
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - start)
                        .count();
    std::cout << "core2 perf sanity: 200 searches over 500 types in " << ms << " ms (" << hits
              << " hits)\n";
    CHECK(hits > 0);
    CHECK(ms < 5000);
}


static void testPanTiltCalibration() {
    pt::Calibration id;
    CHECK(id.valid());
    CHECK(id.apply({270, 135}) == pt::Position({270, 135}));
    CHECK(id.homeOutput() == pt::Position({270, 135}));
    // Limits + invert + offset + swap, exact inverse over a grid.
    pt::Calibration c;
    c.pan.limitMinDeg = 90; c.pan.limitMaxDeg = 450; c.pan.invert = true;
    c.pan.offsetDeg = 10; c.pan.homeDeg = 300;
    c.tilt.limitMinDeg = 30; c.tilt.limitMaxDeg = 240; c.tilt.offsetDeg = -10;
    c.tilt.homeDeg = 100; c.swap = true;
    CHECK(c.valid());
    for (double p : {0.0, 135.0, 270.0, 405.0, 540.0})
        for (double t : {0.0, 67.5, 135.0, 270.0}) {
            const auto out = c.apply({p, t});
            CHECK(out.panDeg >= 100 && out.panDeg <= 460);
            CHECK(out.tiltDeg >= 20 && out.tiltDeg <= 230);
            const auto back = c.inverse(out);
            CHECK_NEAR(back.panDeg, p, 1e-9); CHECK_NEAR(back.tiltDeg, t, 1e-9);
        }
    // Swap semantics: logical pan full -> tilt axis full (pre-invert).
    pt::Calibration sw; sw.swap = true;
    CHECK(sw.apply({540, 0}) == pt::Position({0, 270}));
    // Invert alone mirrors inside the limit window.
    pt::Calibration inv; inv.pan.invert = true;
    inv.pan.limitMinDeg = 90; inv.pan.limitMaxDeg = 450;
    CHECK_NEAR(inv.apply({0, 135}).panDeg, 450, 1e-9);
    CHECK_NEAR(inv.apply({540, 135}).panDeg, 90, 1e-9);
    // XY pad: corners/centre + round-trip; pad top = tilt high.
    CHECK(c.padToLogical({0, 0}) == pt::Position({0, 270}));
    CHECK(c.padToLogical({1, 1}) == pt::Position({540, 0}));
    CHECK(c.padToLogical({0.5, 0.5}) == pt::Position({270, 135}));
    const auto pad = c.logicalToPad({405, 67.5});
    CHECK_NEAR(pad.x, 0.75, 1e-9); CHECK_NEAR(pad.y, 0.75, 1e-9);
    CHECK(c.padToOutput({0.5, 0.5}) == c.apply({270, 135}));
    // Home goes through the same pipeline.
    CHECK(c.homeLogical() == pt::Position({300, 100}));
    CHECK(c.homeOutput() == c.apply({300, 100}));
    // DMX16 round-trip within one 16-bit step of travel.
    const auto dmx = c.toDmx16({123, 45});
    const auto rt = c.fromDmx16(dmx);
    CHECK_NEAR(rt.panDeg, 123, 540.0 / 65535 * 4);
    CHECK_NEAR(rt.tiltDeg, 45, 270.0 / 65535 * 4);
    // Invalid calibrations rejected with reasons.
    pt::Calibration bad = c; bad.pan.limitMinDeg = 500; CHECK(!bad.valid());
    bad = c; bad.tilt.offsetDeg = 100; CHECK(!bad.valid()); // window exits range
    bad = c; bad.pan.homeDeg = 999; CHECK(!bad.valid());
    bad = c; bad.pan.rangeDeg = std::numeric_limits<double>::quiet_NaN();
    CHECK(!bad.valid());
    // NaN logical input falls back to home, never propagates.
    const double nan = std::numeric_limits<double>::quiet_NaN();
    CHECK(c.apply({nan, nan}) == c.homeOutput());
    // JSON strict round-trip + atomic refusal.
    const std::string json = c.toJson();
    CHECK(json.find("lumen-pantilt-calibration/1") != std::string::npos);
    const auto restored = pt::Calibration::fromJson(json);
    CHECK(restored && *restored == c);
    CHECK(!pt::Calibration::fromJson("{nope"));
    CHECK(!pt::Calibration::fromJson(R"({"format":"other/1"})"));
    // History: undo/redo, redo cleared by new edit, invalid/no-op refused.
    pt::CalibrationHistory h;
    CHECK(!h.canUndo() && !h.set(pt::Calibration{}));
    CHECK(h.set(c) && h.current() == c && h.canUndo());
    CHECK(!h.set(bad));
    CHECK(h.undo() && h.current() == pt::Calibration{} && h.canRedo());
    CHECK(h.redo() && h.current() == c);
    CHECK(h.undo() && h.set(inv) && !h.canRedo());
    // C ABI used by the app bridge.
    LumenPanTilt* handle = lumen_pantilt_create();
    CHECK(handle && lumen_pantilt_set_json(handle, json.c_str()));
    CHECK(!lumen_pantilt_set_json(handle, "{bad"));
    double op = 0, ot = 0, lp = 0, lt = 0;
    CHECK(lumen_pantilt_apply(handle, 270, 135, &op, &ot));
    CHECK_NEAR(op, c.apply({270, 135}).panDeg, 1e-9);
    CHECK(lumen_pantilt_pad(handle, 0, 0, &lp, &lt, &op, &ot) && lp == 0 && lt == 270);
    CHECK(lumen_pantilt_home(handle, &lp, &lt, &op, &ot) && lp == 300 && lt == 100);
    char buf[1024];
    CHECK(lumen_pantilt_get_json(handle, buf, sizeof buf) > 0);
    CHECK(pt::Calibration::fromJson(buf) == c);
    CHECK(lumen_pantilt_can_undo(handle) && lumen_pantilt_undo(handle));
    CHECK(lumen_pantilt_can_redo(handle) && lumen_pantilt_redo(handle));
    lumen_pantilt_destroy(handle);
}

int main() {
    testRegistry();
    testScaling();
    testLibraryBasics();
    testValidation();
    testEditing();
    testDiffCompatMergeJson();
    testPerfSanity();
    testPanTiltCalibration();
    std::cout << "core2 tests: " << g_checks << " checks, " << g_failures << " failures\n";
    return g_failures == 0 ? 0 : 1;
}

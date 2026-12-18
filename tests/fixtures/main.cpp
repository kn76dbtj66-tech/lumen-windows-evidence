// Fixture library tests. Build from the project root:
//   g++ -std=c++20 -Iinclude src/fixtures/*.cpp tests/fixtures/main.cpp -o /tmp/fixtures-test
// Run from the project root (or pass the data/fixtures directory as argv[1]).
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "lumen/fixtures/browser.hpp"
#include "lumen/fixtures/finder.hpp"
#include "lumen/fixtures/json.hpp"
#include "lumen/fixtures/matching.hpp"
#include "lumen/fixtures/ofl.hpp"

using namespace lumen::fixtures;

namespace {
int g_checks = 0;
int g_failures = 0;
void check(bool condition, const std::string& what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::cout << "FAIL: " << what << "\n";
    }
}
bool near(double a, double b, double eps = 1e-6) { return std::abs(a - b) <= eps; }
bool contains(const std::vector<std::string>& v, const std::string& s) {
    return std::find(v.begin(), v.end(), s) != v.end();
}
std::string readFile(const std::filesystem::path& path) {
    std::ifstream in(path);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}
const FixtureDefinition* byModel(const std::vector<FixtureDefinition>& lib,
                                 const std::string& model) {
    for (const auto& f : lib)
        if (f.model == model) return &f;
    return nullptr;
}

void testJson() {
    const auto parsed = json::parse(
        R"({"a":[1,-2.5e2,true,null,"x\né😀"],"b":{"c":"d"}})");
    check(parsed.ok(), "json: nested document parses");
    if (parsed.ok()) {
        const json::Value* a = parsed.value->find("a");
        check(a && a->asArray().size() == 5, "json: array size");
        check(a && near(a->asArray()[1].asNumber(), -250.0), "json: exponent number");
        check(a && a->asArray()[4].asString().size() == 8, "json: escapes + UTF-8 surrogate pair");
        const std::string out = json::stringify(*parsed.value);
        const auto reparsed = json::parse(out);
        check(reparsed.ok() && *reparsed.value == *parsed.value, "json: stringify round-trip");
    }
    check(!json::parse(R"({"a":1,})").ok(), "json: trailing comma rejected");
    check(!json::parse("[1,2] extra").ok(), "json: trailing content rejected");
    check(!json::parse(R"({"a":01})").ok(), "json: leading zero rejected");
    check(!json::parse("\"unterminated").ok(), "json: unterminated string rejected");
    const auto err = json::parse("{\n  \"a\": tru\n}");
    check(!err.ok() && err.line == 2, "json: error carries line number");
}

void testOflInline() {
    // Real OFL schema shapes: meta, physical units, capabilities with
    // dmxRange, fineChannelAliases, percent defaults, nested pixelKeys,
    // matrixChannels insert (XYZ + perChannel), null channel slot.
    const char* text = R"({
      "name": "Example Matrix", "shortName": "ExMat", "categories": ["Matrix"],
      "meta": {"authors": ["A. Tester"], "createDate": "2024-01-01",
               "lastModifyDate": "2024-06-01"},
      "physical": {"dimensions": [400, 400, 100], "weight": 8.5, "power": 200,
                   "DMXconnector": "5-pin",
                   "bulb": {"type": "LED", "colorTemperature": 6500, "lumens": 8000},
                   "lens": {"name": "Wide", "degreesMinMax": [20, 40]}},
      "matrix": {"pixelCount": [2, 2, 1], "pixelKeys": [["1","2"],["3","4"]],
                 "pixelGroups": {"All": ["1","2","3","4"]}},
      "availableChannels": {
        "Pan": {"capability": {"type": "Pan", "angleStart": "-270deg", "angleEnd": "270deg"},
                "fineChannelAliases": ["Pan fine"], "defaultValue": "50%"},
        "Dimmer": {"capability": {"type": "Intensity", "brightnessStart": "0%",
                                  "brightnessEnd": "100%"}, "highlightValue": 255},
        "Shutter": {"capabilities": [
          {"type": "ShutterStrobe", "dmxRange": [0, 15], "shutterEffect": "Closed"},
          {"type": "ShutterStrobe", "dmxRange": [16, 255], "shutterEffect": "Open"}]}
      },
      "templateChannels": {
        "Red $pixelKey": {"capability": {"type": "ColorIntensity", "color": "Red"}}
      },
      "modes": [
        {"name": "Full", "shortName": "9ch", "channels": [
          "Pan", "Pan fine", "Dimmer", "Shutter", null,
          {"insert": "matrixChannels", "repeatFor": "eachPixelXYZ",
           "channelOrder": "perChannel"}]},
        {"name": "Group", "channels": [
          {"insert": "matrixChannels", "repeatFor": "eachPixelGroup",
           "channelOrder": "perPixel"}]}
      ]
    })";
    const auto result = parseOflJson(text, "ExampleCo");
    check(result.ok(), "ofl: inline fixture parses");
    if (!result.ok()) {
        for (const auto& e : result.errors) std::cout << "  error: " << e << "\n";
        return;
    }
    const FixtureDefinition& f = *result.fixture;
    check(f.manufacturer == "ExampleCo" && f.model == "Example Matrix", "ofl: identity");
    check(f.provenance.authors.size() == 1 && f.provenance.created == "2024-01-01",
          "ofl: meta provenance");
    check(f.physical.lumens && near(*f.physical.lumens, 8000), "ofl: physical lumens");
    check(f.physical.lensDegreesMax && near(*f.physical.lensDegreesMax, 40), "ofl: lens degrees");
    const Channel* pan = f.channel("Pan");
    check(pan && pan->resolutionBits == 16, "ofl: fine alias gives 16-bit resolution");
    check(pan && pan->defaultValue && *pan->defaultValue == 128, "ofl: percent default value");
    const Channel* fine = f.channel("Pan fine");
    check(fine && fine->isFine() && fine->fineOf == "Pan", "ofl: fine channel materialised");
    check(f.optics.panRangeDeg && near(*f.optics.panRangeDeg, 540), "ofl: pan range derived");
    const Channel* shutter = f.channel("Shutter");
    check(shutter && shutter->functions.size() == 2 &&
              shutter->functions[0].shutterClosed && shutter->functions[1].shutterOpen,
          "ofl: shutter channel functions with ranges");
    const Mode* full = f.mode("9ch");
    check(full && full->footprint() == 9, "ofl: matrix insert expands footprint");
    // XYZ order over [["1","2"],["3","4"]] is 1,3,2,4.
    check(full && full->channels[5] && *full->channels[5] == "Red 1" &&
              full->channels[6] && *full->channels[6] == "Red 3",
          "ofl: eachPixelXYZ ordering");
    check(full && !full->channels[4].has_value(), "ofl: null channel slot kept");
    const Mode* group = f.mode("Group");
    check(group && group->footprint() == 1 && group->channels[0] &&
              *group->channels[0] == "Red All",
          "ofl: eachPixelGroup expansion");
    check(f.matrix && f.matrix->pixelTotal() == 4, "ofl: pixel total");
    check(f.emitters.size() == 4, "ofl: one emitter per pixel");

    const auto bad = parseOflJson(R"({"name":"X","categories":["Bogus"],
        "availableChannels":{},
        "modes":[{"name":"M","channels":["Nope"]}]})", "Co");
    check(bad.ok() && bad.warnings.size() >= 2,
          "ofl: unknown category + undefined channel are warnings, not fatal");
    check(!parseOflJson(R"({"categories":[]})").ok(), "ofl: missing name/modes is fatal");
    check(!parseOflJson("{not json").ok(), "ofl: malformed JSON is fatal");
}

std::vector<FixtureDefinition> loadLibrary(const std::filesystem::path& dir) {
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(dir))
        if (entry.path().extension() == ".json") files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    std::vector<FixtureDefinition> library;
    for (const auto& file : files) {
        const auto result = parseOflJson(readFile(file));
        check(result.ok(), "data: " + file.filename().string() + " parses");
        if (!result.ok()) continue;
        const FixtureDefinition& f = *result.fixture;
        check(f.provenance.original && f.provenance.license == "CC0-1.0",
              "data: " + f.model + " is an original CC0 definition");
        check(f.manufacturer == "LUMEN Originals", "data: " + f.model + " generic manufacturer");
        check(!f.modes.empty() && f.maxFootprint() <= 512,
              "data: " + f.model + " modes within one universe");
        for (const auto& c : f.categories)
            check(isKnownOflCategory(c), "data: " + f.model + " category '" + c + "' is OFL");
        library.push_back(*result.fixture);
    }
    return library;
}

void testModel(const std::vector<FixtureDefinition>& lib) {
    check(lib.size() == 15, "data: 15 original generic fixtures");
    const FixtureDefinition* beam = byModel(lib, "Generic Beam Moving Head");
    check(beam && beam->isMovingHead(), "model: beam is a moving head");
    check(beam && beam->optics.panRangeDeg && near(*beam->optics.panRangeDeg, 540) &&
              beam->optics.tiltRangeDeg && near(*beam->optics.tiltRangeDeg, 270),
          "model: beam pan/tilt ranges");
    check(beam && beam->optics.hasPrism && beam->optics.hasGoboWheel &&
              beam->optics.hasColorWheel && beam->optics.hasStrobe,
          "model: beam optics flags");
    const FixtureDefinition* wash = byModel(lib, "Generic Wash Moving Head");
    check(wash && wash->optics.beamAngleMaxDeg && near(*wash->optics.beamAngleMaxDeg, 50),
          "model: wash beam angle from zoom/lens");
    const FixtureDefinition* matrix = byModel(lib, "Generic LED Matrix Panel 5x5");
    check(matrix && matrix->matrix && matrix->matrix->pixelTotal() == 25,
          "model: matrix 5x5 pixels");
    check(matrix && matrix->maxFootprint() == 79, "model: matrix full mode 79ch");
    check(matrix && matrix->emitters.size() == 25, "model: matrix emitters");
    const Channel* red13 = matrix ? matrix->channel("Red 13") : nullptr;
    check(red13 && red13->attribute == "ColorAdd_R" && red13->pixelKey &&
              *red13->pixelKey == "13",
          "model: expanded pixel channel attribute/pixelKey");
    const FixtureDefinition* bar = byModel(lib, "Generic LED Pixel Bar");
    check(bar && bar->maxFootprint() == 36, "model: LED bar full mode 36ch");
    const FixtureDefinition* blinder = byModel(lib, "Generic LED Blinder 4-Cell");
    check(blinder && blinder->maxFootprint() == 6 && blinder->matrix &&
              blinder->matrix->pixelTotal() == 4,
          "model: blinder cells");
    const FixtureDefinition* hazer = byModel(lib, "Generic Hazer");
    check(hazer && contains(hazer->distinctAttributes(), "FogOutput"),
          "model: hazer fog attribute");
    check(hazer && !hazer->physical.lumens.has_value(),
          "model: hazer lumens honestly unknown");
}

void testUniversalRoundTrip(const std::vector<FixtureDefinition>& lib) {
    for (const auto& f : lib) {
        const std::string exported = exportUniversalJson(f);
        const auto back = importUniversalJson(exported);
        check(back.ok(), "universal: " + f.model + " re-imports");
        if (!back.ok()) continue;
        const FixtureDefinition& g = *back.fixture;
        check(g.manufacturer == f.manufacturer && g.model == f.model &&
                  g.categories == f.categories,
              "universal: " + f.model + " identity round-trips");
        check(g.modes.size() == f.modes.size() && g.maxFootprint() == f.maxFootprint() &&
                  g.channels.size() == f.channels.size(),
              "universal: " + f.model + " modes/channels round-trip");
        check(g.provenance.license == f.provenance.license &&
                  g.provenance.original == f.provenance.original,
              "universal: " + f.model + " provenance round-trips");
        check((g.matrix.has_value() == f.matrix.has_value()) &&
                  (!f.matrix || g.matrix->pixelTotal() == f.matrix->pixelTotal()),
              "universal: " + f.model + " matrix round-trips");
    }
}

void testBrowser(const std::vector<FixtureDefinition>& lib) {
    FixtureBrowser browser(&lib);
    BrowserQuery q;
    q.text = "movng wash"; // typo tolerated
    auto r = browser.search(q);
    check(r.total >= 1 && r.hits[0].fixture->model == "Generic Wash Moving Head",
          "browser: fuzzy typo search finds wash first");

    q = BrowserQuery{};
    q.text = "par rgbw";
    r = browser.search(q);
    check(r.total >= 1 && r.hits[0].fixture->model == "Generic LED Par RGBW",
          "browser: multi-token search ranks RGBW par first");

    q = BrowserQuery{};
    q.categories = {"Moving Head"};
    q.attributes = {"Gobo"};
    r = browser.search(q);
    check(r.total == 3, "browser: category+attribute filters combine (beam/spot/hybrid)");
    for (const auto& hit : r.hits)
        check(hit.fixture->model != "Generic Wash Moving Head",
              "browser: wash excluded by Gobo filter");

    q = BrowserQuery{};
    q.movingHeadsOnly = true;
    q.minChannels = 18;
    r = browser.search(q);
    check(r.total == 1 && r.hits[0].fixture->model == "Generic Hybrid Moving Head",
          "browser: moving-head + min footprint filter");

    q = BrowserQuery{};
    q.pixelFixturesOnly = true;
    r = browser.search(q);
    check(r.total == 3, "browser: pixel fixtures are bar, matrix, blinder");

    q = BrowserQuery{};
    q.minLumens = 20000;
    r = browser.search(q);
    bool hazerPresent = false;
    for (const auto& hit : r.hits) hazerPresent |= hit.fixture->model == "Generic Hazer";
    check(!hazerPresent && r.total >= 2,
          "browser: unknown lumens never satisfies a lumens bound");

    q = BrowserQuery{};
    q.pageSize = 4;
    q.page = 99; // clamped
    r = browser.search(q);
    check(r.total == 15 && r.pageCount == 4 && r.page == 3 && r.hits.size() == 3,
          "browser: pagination totals and page clamping");
    q.page = 0;
    const auto firstPage = browser.search(q);
    check(firstPage.hits.size() == 4 && firstPage.hits[0].fixture != r.hits[0].fixture,
          "browser: pages are disjoint");

    q = BrowserQuery{};
    q.sort = BrowserSort::FootprintDesc;
    r = browser.search(q);
    check(r.hits[0].fixture->model == "Generic LED Matrix Panel 5x5",
          "browser: footprint-descending sort");
    check(contains(browser.categories(), "Moving Head") &&
              contains(browser.attributes(), "ColorAdd_R") &&
              contains(browser.manufacturers(), "LUMEN Originals"),
          "browser: facets");
    check(fuzzyTokenScore("wash", "wash") == 1.0 && fuzzyTokenScore("wash", "strobe") < 0.3,
          "browser: fuzzy token scoring bounds");
}

void testFinder(const std::vector<FixtureDefinition>& lib) {
    // Exact: complete description of the wash standard mode.
    UnknownFixture u;
    u.channelCount = 12;
    u.channelFunctions = {"Pan", "Pan fine", "Tilt", "Tilt fine", "PanTiltSpeed", "Dimmer",
                          "Shutter", "Red", "Green", "Blue", "White", "Zoom"};
    u.resolutionBits = {{"Pan", 16}, {"Tilt", 16}};
    u.category = "Moving Head";
    auto r = findFixture(lib, u);
    check(r.overall == FinderClass::Exact, "finder: complete description is Exact");
    check(!r.candidates.empty() &&
              r.candidates[0].fixture->model == "Generic Wash Moving Head" &&
              r.candidates[0].modeName == "Standard 12ch",
          "finder: exact candidate is the wash standard mode");
    check(!r.candidates.empty() && r.candidates[0].confidence > 0.7,
          "finder: exact confidence is high");
    check(contains(r.missingData, "pixel count/layout"),
          "finder: undescribed fields reported as missing, not matched");

    // Equivalent: same functions, different order.
    u = UnknownFixture{};
    u.channelCount = 3;
    u.channelFunctions = {"Green", "Red", "Blue"};
    r = findFixture(lib, u);
    check(r.overall == FinderClass::Equivalent &&
              r.candidates[0].fixture->model == "Generic LED Par RGB",
          "finder: reordered RGB is Equivalent to the RGB par");

    // Ambiguous: several fixtures are a bare 1ch dimmer.
    u = UnknownFixture{};
    u.channelCount = 1;
    u.channelFunctions = {"Dimmer"};
    r = findFixture(lib, u);
    check(r.overall == FinderClass::Ambiguous && r.candidates.size() >= 2,
          "finder: bare 1ch dimmer is Ambiguous");

    // Similar: wash layout with one function wrong.
    u = UnknownFixture{};
    u.channelCount = 12;
    u.channelFunctions = {"Pan", "Pan fine", "Tilt", "Tilt fine", "PanTiltSpeed", "Dimmer",
                          "Shutter", "Red", "Green", "Blue", "White", "Frost"};
    u.category = "Moving Head";
    r = findFixture(lib, u);
    check(r.overall == FinderClass::Similar &&
              r.candidates[0].fixture->model == "Generic Wash Moving Head",
          "finder: one wrong function demotes Exact to Similar");
    check(!r.candidates[0].mismatches.empty(), "finder: mismatch explained");

    // Missing data is not a match: category alone cannot be Exact/Equivalent.
    u = UnknownFixture{};
    u.category = "Strobe";
    r = findFixture(lib, u);
    check(!r.candidates.empty() && r.candidates[0].fixture->model == "Generic LED Strobe",
          "finder: category-only description still ranks the strobe first");
    check(r.overall != FinderClass::Exact && r.overall != FinderClass::Equivalent,
          "finder: category-only description is not Exact/Equivalent");
    check(contains(r.missingData, "channel count") &&
              r.candidates[0].confidence < 0.3,
          "finder: sparse description caps confidence");

    // Partial channel knowledge: unknown slots match nothing.
    u = UnknownFixture{};
    u.channelCount = 4;
    u.channelFunctions = {"Dimmer", "?", "?", "?"};
    r = findFixture(lib, u);
    check(r.overall != FinderClass::Exact, "finder: unknown slots prevent Exact");

    // Pixels discriminate the bar.
    u = UnknownFixture{};
    u.channelCount = 36;
    u.pixelCount = 8;
    u.category = "Pixel Bar";
    r = findFixture(lib, u);
    check(!r.candidates.empty() && r.candidates[0].fixture->model == "Generic LED Pixel Bar",
          "finder: pixel count + footprint finds the LED bar");

    // No match at all.
    u = UnknownFixture{};
    u.channelCount = 200;
    u.channelFunctions = {"Laser", "Laser", "Laser"};
    u.category = "Laser";
    r = findFixture(lib, u);
    check(r.overall == FinderClass::NoMatch, "finder: laser description has NoMatch");
    for (const auto& c : r.candidates)
        check(c.classification == FinderClass::NoMatch,
              "finder: NoMatch candidates are labelled as such");

    check(normaliseFunctionWord("red") == "ColorAdd_R" &&
              normaliseFunctionWord("Intensity") == "Dimmer" &&
              normaliseFunctionWord("?").empty(),
          "finder: function word normalisation");
}

void testMatching(const std::vector<FixtureDefinition>& lib) {
    MatchRequest req;
    req.manufacturer = "LUMEN Originals";
    req.model = "Generic Beam Moving Head";
    auto m = matchModel(lib, req);
    check(m.kind == MatchKind::Exact && !m.isApproximate && m.approximation.empty(),
          "matching: exact model");
    check(m.fixture && m.fixture->model == "Generic Beam Moving Head", "matching: exact fixture");

    // Equivalent: unknown brand, layout identical to the RGB par full mode.
    req = MatchRequest{};
    req.manufacturer = "UnknownBrand";
    req.model = "Par 64 LED";
    req.footprint = 6;
    req.attributes = {"Dimmer", "ColorAdd_R", "ColorAdd_G", "ColorAdd_B", "Shutter",
                      "ColorPreset"};
    m = matchModel(lib, req);
    check(m.kind == MatchKind::Equivalent && m.isApproximate && !m.approximation.empty(),
          "matching: identical layout under another name is Equivalent, declared");
    check(m.fixture && m.fixture->model == "Generic LED Par RGB",
          "matching: equivalent fixture is the RGB par");

    // Similar: typo'd model name.
    req = MatchRequest{};
    req.manufacturer = "LUMEN Originals";
    req.model = "Generic Wash Moving Hed";
    m = matchModel(lib, req);
    check(m.kind == MatchKind::Similar && m.isApproximate,
          "matching: typo model name is Similar, not Exact");
    check(m.fixture && m.fixture->model == "Generic Wash Moving Head",
          "matching: similar fixture is the wash");

    // Parametric: nothing close; synthesise from parameters.
    req = MatchRequest{};
    req.manufacturer = "UnknownBrand";
    req.model = "Mystery Mover 9000";
    req.category = "Moving Head";
    req.footprint = 20;
    req.attributes = {"Pan", "Tilt", "Dimmer", "ColorAdd_R", "ColorAdd_G", "ColorAdd_B", "Zoom"};
    m = matchModel(lib, req);
    check(m.kind == MatchKind::Parametric && m.generated.has_value(),
          "matching: unknown mover falls back to Parametric");
    check(m.isApproximate && m.approximation.find("NOT manufacturer data") != std::string::npos,
          "matching: parametric approximation is declared");
    check(m.definition() && m.definition()->maxFootprint() == 20,
          "matching: parametric footprint padded to request");
    check(m.definition() && m.definition()->channel("Pan fine") != nullptr,
          "matching: parametric pan is 16-bit by convention");

    // Parametric pixels.
    req = MatchRequest{};
    req.model = "Pixel Thing";
    req.pixelCount = 4;
    req.attributes = {"ColorAdd_R", "ColorAdd_G", "ColorAdd_B"};
    const FixtureDefinition parametric = buildParametricFixture(req);
    check(parametric.matrix && parametric.matrix->pixelTotal() == 4 &&
              parametric.maxFootprint() == 12,
          "matching: parametric pixel layout");

    // Generic fallback when parametric is disabled.
    req = MatchRequest{};
    req.manufacturer = "UnknownBrand";
    req.model = "Fog Machine X";
    req.category = "Hazer";
    req.allowParametric = false;
    m = matchModel(lib, req);
    check(m.kind == MatchKind::GenericFallback && m.isApproximate,
          "matching: generic fallback declared");
    check(m.fixture && m.fixture->model == "Generic Hazer",
          "matching: generic fallback picks the family generic");

    // No fallbacks allowed -> honest None.
    req.allowGenericFallback = false;
    m = matchModel(lib, req);
    check(m.kind == MatchKind::None && m.definition() == nullptr,
          "matching: fallbacks disabled yields None");
}

} // namespace

int main(int argc, char** argv) {
    std::filesystem::path dataDir = argc > 1 ? argv[1] : "data/fixtures";
    if (!std::filesystem::exists(dataDir)) {
        for (const char* candidate : {"data/fixtures", "../data/fixtures",
                                      "projects/lumen-muse/data/fixtures"}) {
            if (std::filesystem::exists(candidate)) { dataDir = candidate; break; }
        }
    }
    testJson();
    testOflInline();
    const auto library = loadLibrary(dataDir);
    if (library.empty()) {
        std::cout << "FAIL: no fixtures loaded from " << dataDir << "\n";
        return 1;
    }
    testModel(library);
    testUniversalRoundTrip(library);
    testBrowser(library);
    testFinder(library);
    testMatching(library);
    std::cout << g_checks << " checks, " << g_failures << " failures, " << library.size()
              << " fixtures loaded\n";
    return g_failures == 0 ? 0 : 1;
}

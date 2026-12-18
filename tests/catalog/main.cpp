// Catalog scale + performance suite.
//
// Correctness: every generated fixture under data/fixtures/catalog/ is
// parsed with the existing lumen::fixtures OFL parser (zero errors, zero
// warnings), cross-checked against catalog/index.json (counts, paths,
// mode names/footprints, provenance), and searched through the real
// FixtureBrowser and Fixture Finder over the full library.
//
// Performance (reported, NOT correctness-gated by default): catalog parse
// time, browser query latency (mean/p95/max), finder latency, and a frame
// benchmark -- DMX engine writes + effects evaluation + optics evaluation
// + snapshot -- at 24/100/250/500/1000 fixtures, reporting ms/frame and
// heap allocations/frame (global operator new is instrumented in this
// binary only). Correctness checks above always gate the exit code.
// Perf budgets only warn (PERF-WARN) unless a value exceeds a generous
// catastrophic gate (load on a shared VM inflates even best-of-N timings
// several-fold -- observed snapshot stage 2.4 ms clean vs 82 ms under
// parallel ctest load -- so tight timing gates flake). Allocation counts
// are exact and load-independent, so their catastrophic gate is tighter
// (2x budget) and does catch real regressions. Env LUMEN_CATALOG_PERF:
//   report (default)  warn over budget, fail only past catastrophic gate
//   strict            fail over budget (use on an idle/Release machine)
//   off               skip perf sampling entirely (correctness only)
//
// Run from the project root (CMake does); argv[1] may override the
// catalog directory.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <new>
#include <numeric>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "lumen/core/dmx_engine.hpp"
#include "lumen/core/effects.hpp"
#include "lumen/fixtures/browser.hpp"
#include "lumen/fixtures/finder.hpp"
#include "lumen/fixtures/json.hpp"
#include "lumen/fixtures/ofl.hpp"
#include "lumen/modules/optical_engine.hpp"

using namespace lumen::fixtures;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

// ------------------------------------------------------- allocation counting
namespace {
std::atomic<long long> g_allocCount{0};
std::atomic<long long> g_allocBytes{0};
std::atomic<bool> g_counting{false};
void noteAlloc(std::size_t n) {
    if (g_counting.load(std::memory_order_relaxed)) {
        g_allocCount.fetch_add(1, std::memory_order_relaxed);
        g_allocBytes.fetch_add(static_cast<long long>(n), std::memory_order_relaxed);
    }
}
int g_checks = 0;    // correctness checks (always gate)
int g_failures = 0;  // correctness failures
enum class PerfMode { Report, Strict, Off };
PerfMode g_perfMode = PerfMode::Report;
int g_perfChecks = 0;
int g_perfWarnings = 0;
int g_perfFailures = 0; // over budget in strict mode, or past catastrophic gate
void check(bool condition, const std::string& what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::cout << "FAIL: " << what << "\n";
    }
}
// Perf budget check, kept separate from correctness: over `budget` warns
// in report mode; only over `catastrophic` (or over budget in strict
// mode) does it gate the exit code.
void checkPerf(const std::string& what, double value, double budget,
               double catastrophic, const char* unit) {
    ++g_perfChecks;
    if (value <= budget) return;
    if (g_perfMode == PerfMode::Strict || value > catastrophic) {
        ++g_perfFailures;
        std::cout << "PERF-FAIL: " << what << " = " << value << ' ' << unit
                  << " (budget " << budget << ", catastrophic gate "
                  << catastrophic << ")\n";
    } else {
        ++g_perfWarnings;
        std::cout << "PERF-WARN: " << what << " = " << value << ' ' << unit
                  << " (budget " << budget << "; report-only, catastrophic gate "
                  << catastrophic << ")\n";
    }
}
std::string readFile(const fs::path& path) {
    std::ifstream in(path);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}
double msSince(Clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}
struct Latency { double mean = 0, p95 = 0, max = 0, min = 0; };
Latency latencyOf(std::vector<double> samples) {
    std::sort(samples.begin(), samples.end());
    Latency l;
    l.mean = std::accumulate(samples.begin(), samples.end(), 0.0) /
             static_cast<double>(samples.size());
    l.p95 = samples[static_cast<std::size_t>(0.95 * (samples.size() - 1))];
    l.max = samples.back();
    l.min = samples.front();
    return l;
}
} // namespace

void* operator new(std::size_t n) {
    noteAlloc(n);
    void* p = std::malloc(n ? n : 1);
    if (!p) throw std::bad_alloc();
    return p;
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

// ------------------------------------------------------------------- catalog
int main(int argc, char** argv) {
    if (const char* perf = std::getenv("LUMEN_CATALOG_PERF")) {
        const std::string mode = perf;
        if (mode == "strict") g_perfMode = PerfMode::Strict;
        else if (mode == "off") g_perfMode = PerfMode::Off;
        else if (mode != "report")
            std::cout << "note: unknown LUMEN_CATALOG_PERF='" << mode
                      << "', using report\n";
    }
    std::cout << "perf mode: "
              << (g_perfMode == PerfMode::Strict ? "strict (budgets gate)"
                  : g_perfMode == PerfMode::Off ? "off (correctness only)"
                                                 : "report (warn-only budgets)")
              << "\n";
    const fs::path catalogDir = argc > 1 ? argv[1] : "data/fixtures/catalog";
    const auto indexParsed = json::parse(readFile(catalogDir / "index.json"));
    check(indexParsed.ok(), "catalog index.json parses");
    if (!indexParsed.ok()) return 1;
    const json::Value& index = *indexParsed.value;
    const json::Value* counts = index.find("counts");
    const json::Value* entries = index.find("fixtures");
    check(counts && entries && entries->isArray(), "index has counts + fixtures");
    if (!counts || !entries) return 1;
    const int declaredFixtures = static_cast<int>(counts->find("fixtures")->asNumber());
    const int declaredModes = static_cast<int>(counts->find("modes")->asNumber());
    check(declaredFixtures >= 650, "catalog declares >=650 fixtures");
    check(declaredModes >= 2900, "catalog declares >=2900 modes");
    check(static_cast<int>(entries->asArray().size()) == declaredFixtures,
          "index entry count matches declared fixtures");

    // Parse every fixture with the existing OFL parser.
    std::vector<FixtureDefinition> library;
    library.reserve(entries->asArray().size());
    std::set<std::string> seenNames, seenPaths;
    std::map<std::string, int> familyCounts;
    int totalModes = 0, parseErrors = 0, parseWarnings = 0;
    const auto parseStart = Clock::now();
    for (const auto& entry : entries->asArray()) {
        const std::string path = entry.find("path")->asString();
        check(seenPaths.insert(path).second, "unique catalog path: " + path);
        const auto result = parseOflJson(readFile(catalogDir / path));
        parseErrors += static_cast<int>(result.errors.size());
        parseWarnings += static_cast<int>(result.warnings.size());
        if (!result.ok()) {
            check(false, "parses: " + path + " (" +
                             (result.errors.empty() ? "?" : result.errors.front()) + ")");
            continue;
        }
        const FixtureDefinition& f = *result.fixture;
        check(f.manufacturer == entry.find("manufacturer")->asString() &&
                  f.model == entry.find("model")->asString(),
              "index identity matches file: " + path);
        check(seenNames.insert(f.displayName()).second,
              "unique display name: " + f.displayName());
        check(f.provenance.original && f.provenance.license == "CC0-1.0",
              "original CC0 provenance: " + path);
        for (const auto& c : f.categories)
            check(isKnownOflCategory(c), "known OFL category '" + c + "': " + path);
        check(!f.modes.empty(), "has modes: " + path);
        check(f.physical.powerW && *f.physical.powerW > 0 &&
                  f.physical.weightKg && *f.physical.weightKg > 0 &&
                  f.physical.dimensionsMm.has_value(),
              "physical data present: " + path);
        const json::Value* modes = entry.find("modes");
        check(modes && modes->asArray().size() == f.modes.size(),
              "index mode count matches: " + path);
        if (modes && modes->asArray().size() == f.modes.size()) {
            for (std::size_t i = 0; i < f.modes.size(); ++i) {
                check(modes->asArray()[i].find("name")->asString() == f.modes[i].name &&
                          static_cast<int>(modes->asArray()[i].find("footprint")->asNumber()) ==
                              f.modes[i].footprint(),
                      "index mode name/footprint matches: " + path);
                check(f.modes[i].footprint() >= 1 && f.modes[i].footprint() <= 512,
                      "mode footprint in 1..512: " + path);
            }
        }
        totalModes += static_cast<int>(f.modes.size());
        familyCounts[entry.find("family")->asString()]++;
        library.push_back(std::move(*result.fixture));
    }
    const double parseMs = msSince(parseStart);
    check(parseErrors == 0, "zero parse errors across catalog");
    check(parseWarnings == 0, "zero parse warnings across catalog");
    check(static_cast<int>(library.size()) == declaredFixtures, "all fixtures parsed");
    check(totalModes == declaredModes, "parsed mode total matches index");
    check(familyCounts.size() == 18, "all 18 families present");
    std::cout << "catalog: " << library.size() << " fixtures, " << totalModes
              << " modes, " << familyCounts.size() << " families, parse "
              << parseMs << " ms total (" << parseMs / library.size()
              << " ms/fixture)\n";
    for (const auto& [family, n] : familyCounts)
        std::cout << "  family " << family << ": " << n << "\n";

    // ------------------------------------------------------------ browser
    FixtureBrowser browser(&library);
    check(browser.size() == library.size(), "browser sees full catalog");
    check(browser.manufacturers().size() >= 20, "browser facets: >=20 brands");
    {
        BrowserQuery q;
        q.categories = {"Moving Head"};
        q.pageSize = 500;
        check(browser.search(q).total ==
                  familyCounts["beam"] + familyCounts["spot"] +
                      familyCounts["wash"] + familyCounts["hybrid"],
              "browser category filter counts all moving heads");
        q = BrowserQuery{};
        q.originalsOnly = true;
        check(browser.search(q).total == declaredFixtures,
              "browser originalsOnly matches whole catalog");
        q = BrowserQuery{};
        q.pixelFixturesOnly = true;
        check(browser.search(q).total > 100, "browser pixel filter finds >100");
        q = BrowserQuery{};
        q.text = "wash";
        check(browser.search(q).total >= familyCounts["wash"],
              "browser fuzzy text 'wash' finds the wash family");
        q = BrowserQuery{};
        q.attributes = {"Pan", "Tilt", "Zoom"};
        check(browser.search(q).total > 50, "browser attribute filter hits");
    }
    struct NamedQuery { std::string name; BrowserQuery query; };
    std::vector<NamedQuery> queries;
    {
        BrowserQuery q; q.text = "wash"; queries.push_back({"text 'wash'", q});
        q = BrowserQuery{}; q.text = "moving head"; queries.push_back({"text 'moving head'", q});
        q = BrowserQuery{}; q.text = "zzqqx"; queries.push_back({"text no-hit", q});
        q = BrowserQuery{}; q.categories = {"Moving Head"}; q.movingHeadsOnly = true;
        queries.push_back({"category moving-head", q});
        q = BrowserQuery{}; q.manufacturers = {browser.manufacturers().front()};
        queries.push_back({"manufacturer filter", q});
        q = BrowserQuery{}; q.attributes = {"Pan", "Tilt", "ColorAdd_R"};
        queries.push_back({"attributes pan/tilt/red", q});
        q = BrowserQuery{}; q.minChannels = 20; q.maxChannels = 40;
        q.minLumens = 5000; q.maxPowerW = 600; q.sort = BrowserSort::LumensDesc;
        queries.push_back({"footprint+lumens+power", q});
        q = BrowserQuery{}; q.pixelFixturesOnly = true; q.sort = BrowserSort::FootprintDesc;
        queries.push_back({"pixel fixtures sorted", q});
        q = BrowserQuery{}; queries.push_back({"match-all page", q});
    }
    std::cout << "browser search over " << library.size() << " fixtures:\n";
    if (g_perfMode == PerfMode::Off)
        std::cout << "  (latency sampling skipped, LUMEN_CATALOG_PERF=off)\n";
    for (const auto& nq : queries) {
        if (g_perfMode == PerfMode::Off) break;
        std::vector<double> samples;
        int total = -1;
        // Adaptive sampling: enough samples for a stable best/p95 on an
        // idle machine, but stop early under load instead of adding to it.
        double sampledMs = 0.0;
        for (int i = 0; i < 60 && (i < 5 || sampledMs < 150.0); ++i) {
            const auto t0 = Clock::now();
            total = browser.search(nq.query).total;
            samples.push_back(msSince(t0));
            sampledMs += samples.back();
        }
        const Latency l = latencyOf(samples);
        std::cout << "  " << nq.name << ": total=" << total << " n=" << samples.size()
                  << " mean=" << l.mean << " ms p95=" << l.p95 << " ms max=" << l.max
                  << " ms best=" << l.min << " ms\n";
        checkPerf("browser query best: " + nq.name, l.min, 25.0, 2500.0, "ms");
    }

    // ------------------------------------------------------------- finder
    std::vector<std::pair<std::string, UnknownFixture>> unknowns;
    {
        UnknownFixture u;
        u.channelCount = 24;
        u.channelFunctions = {"Pan", "Pan fine", "Tilt", "Tilt fine", "Dimmer",
                              "Shutter", "Red", "Green", "Blue", "White", "Zoom"};
        u.category = "Moving Head";
        unknowns.push_back({"24ch wash-like", u});
        u = UnknownFixture{};
        u.channelCount = 8;
        u.channelFunctions = {"Dimmer", "Red", "Green", "Blue", "White", "Shutter"};
        unknowns.push_back({"8ch par-like", u});
        u = UnknownFixture{};
        u.pixelCount = 8;
        u.category = "Pixel Bar";
        unknowns.push_back({"8-pixel bar", u});
        u = UnknownFixture{}; // exact description of a real catalog mode
        const FixtureDefinition* wash = nullptr;
        for (const auto& f : library)
            if (f.isMovingHead() && f.optics.hasZoom && f.maxFootprint() >= 16) {
                wash = &f;
                break;
            }
        check(wash != nullptr, "finder fixture source exists");
        if (wash) {
            const Mode& mode = wash->modes[1];
            u.channelCount = mode.footprint();
            u.channelFunctions = wash->modeAttributes(mode);
            u.category = wash->categories.front();
            unknowns.push_back({"exact catalog mode (" + wash->displayName() + ")", u});
        }
    }
    std::cout << "finder over " << library.size() << " fixtures:\n";
    for (const auto& [name, unknown] : unknowns) {
        std::vector<double> samples;
        FinderResult result;
        // Correctness (candidates returned) always runs at least once;
        // extra samples are perf-only and adaptive (see browser above).
        const int maxSamples = g_perfMode == PerfMode::Off ? 1 : 25;
        double sampledMs = 0.0;
        for (int i = 0; i < maxSamples && (i < 3 || sampledMs < 250.0); ++i) {
            const auto t0 = Clock::now();
            result = findFixture(library, unknown, 10);
            samples.push_back(msSince(t0));
            sampledMs += samples.back();
        }
        const Latency l = latencyOf(samples);
        const double top = result.candidates.empty() ? 0.0 : result.candidates.front().score;
        std::cout << "  " << name << ": overall=" << toString(result.overall)
                  << " candidates=" << result.candidates.size() << " topScore=" << top
                  << " n=" << samples.size() << " mean=" << l.mean << " ms p95=" << l.p95
                  << " ms max=" << l.max << " ms best=" << l.min << " ms\n";
        check(!result.candidates.empty(), "finder returns candidates: " + name);
        if (g_perfMode != PerfMode::Off)
            checkPerf("finder best: " + name, l.min, 100.0, 10000.0, "ms");
    }
    check(findFixture(library, unknowns.back().second, 10).candidates.front().score >= 0.8,
          "finder ranks exact catalog mode description >= 0.8");

    // ------------------------------------------------------- frame benchmark
    // One frame = effects evaluation (8 phasers over the rig) + DMX writes
    // for every fixture (dimmer/colour/pan/tilt/zoom/shutter, 24ch patch
    // footprint across as many universes as needed) + optics evaluation
    // per fixture + immutable snapshot. Allocations counted per frame.
    std::cout << "frame benchmark (effects + DMX writes + optics + snapshot):\n";
    if (g_perfMode == PerfMode::Off)
        std::cout << "  (skipped, LUMEN_CATALOG_PERF=off)\n";
    std::cout << "  fixtures  universes  frames  ms/frame (best)  allocs/frame  "
                 "KB/frame  checksum\n";
    for (const int fixtureCount : {24, 100, 250, 500, 1000}) {
        if (g_perfMode == PerfMode::Off) break;
        constexpr int kFootprint = 24;
        constexpr int kPerUniverse = 512 / kFootprint; // no boundary crossing
        const int universes = (fixtureCount + kPerUniverse - 1) / kPerUniverse;
        lumen::core::DmxEngine engine;
        for (int u = 1; u <= universes; ++u) engine.addUniverse(u);
        engine.addLayer("base", 0);
        engine.addLayer("fx", 10);
        lumen::core::EffectEngine effects;
        const char* attrs[] = {"DIMMER", "PAN", "TILT", "RED",
                               "GREEN", "BLUE", "ZOOM", "SHUTTER"};
        for (int e = 0; e < 8; ++e) {
            lumen::core::EffectInstance inst;
            inst.id = e + 1;
            inst.name = "fx" + std::to_string(e);
            inst.attribute = attrs[e];
            inst.phaser.waveform = static_cast<lumen::core::Waveform>(e % 5);
            inst.phaser.speedHz = 0.25 + e * 0.13;
            inst.phaser.phaseSpread = 1.0 + e * 0.5;
            for (int i = 0; i < fixtureCount; ++i) inst.fixtureIds.push_back(i);
            effects.addEffect(inst);
        }
        std::vector<lumen::modules::OpticalFixture> optics(fixtureCount);
        for (int i = 0; i < fixtureCount; ++i)
            optics[i] = lumen::modules::OpticalEngine::preset(
                static_cast<lumen::modules::BeamClass>(i % 7));
        auto runFrame = [&](double t) {
            const auto values = effects.valuesAt(t);
            double checksum = 0.0;
            // Iterate the ordered map instead of values.at(i) tree lookups,
            // and extract each attribute once (harness overhead only; the
            // engine/effects/optics/snapshot work measured is unchanged).
            auto vit = values.begin();
            for (int i = 0; i < fixtureCount; ++i, ++vit) {
                const int universe = i / kPerUniverse + 1;
                const int channel = (i % kPerUniverse) * kFootprint + 1;
                const auto& v = vit->second;
                const double dimmer = v.at("DIMMER"), pan = v.at("PAN"),
                             tilt = v.at("TILT"), red = v.at("RED"),
                             green = v.at("GREEN"), blue = v.at("BLUE"),
                             zoom = v.at("ZOOM");
                engine.setChannel("fx", universe, channel,
                                  static_cast<std::uint8_t>(dimmer * 255));
                engine.setAttributeNormalized("fx", universe, channel + 1, 16, pan);
                engine.setAttributeNormalized("fx", universe, channel + 3, 16, tilt);
                engine.setChannel("fx", universe, channel + 5,
                                  static_cast<std::uint8_t>(red * 255));
                engine.setChannel("fx", universe, channel + 6,
                                  static_cast<std::uint8_t>(green * 255));
                engine.setChannel("fx", universe, channel + 7,
                                  static_cast<std::uint8_t>(blue * 255));
                engine.setChannel("fx", universe, channel + 8,
                                  static_cast<std::uint8_t>(zoom * 255));
                engine.setChannel("base", universe, channel + 9, 255); // shutter open
                lumen::modules::OpticalState state;
                state.dimmer = dimmer;
                state.zoom = zoom;
                state.color = {red, green, blue};
                const auto cone = lumen::modules::OpticalEngine::evaluate(
                    optics[i], state, 12.0);
                checksum += cone.peakIntensityRel + cone.radiusAtDistanceM +
                            lumen::modules::OpticalEngine::intensityAt(
                                optics[i], state, 5.0, 12.0);
            }
            engine.advanceTime(1.0 / 60.0);
            const auto snap = engine.snapshot();
            checksum += snap.value(1, 1) + snap.universes.size();
            return checksum;
        };
        double checksum = 0.0;
        for (int f = 0; f < 5; ++f) checksum += runFrame(f / 60.0); // warmup
        const int frames = std::clamp(6000 / fixtureCount, 20, 250);
        g_allocCount = 0;
        g_allocBytes = 0;
        g_counting = true;
        double bestFrameMs = 1e30;
        int framesDone = 0;
        const auto t0 = Clock::now();
        // Adaptive: cap wall time per scale so a loaded machine is not
        // made worse; best-of and per-frame allocs stay meaningful.
        for (int f = 0; f < frames && (f < 5 || msSince(t0) < 1000.0); ++f) {
            const auto f0 = Clock::now();
            checksum += runFrame(1.0 + f / 60.0);
            bestFrameMs = std::min(bestFrameMs, msSince(f0));
            ++framesDone;
        }
        const double totalMs = msSince(t0);
        g_counting = false;
        const double msPerFrame = totalMs / framesDone;
        const double allocsPerFrame =
            static_cast<double>(g_allocCount.load()) / framesDone;
        const double kbPerFrame =
            static_cast<double>(g_allocBytes.load()) / framesDone / 1024.0;
        std::cout << "  " << fixtureCount << "  " << universes << "  " << framesDone
                  << "  " << msPerFrame << " (" << bestFrameMs << ")  "
                  << allocsPerFrame << "  "
                  << kbPerFrame << "  " << checksum << "\n";
        check(std::isfinite(checksum) && checksum > 0, "frame checksum sane");
        // Timing: warn over the 50 ms budget, gate only at 100x. A 10x
        // gate still flaked: under parallel load best-of-N inflated
        // 8-46x (snapshot stage 2.4 ms clean, 82-112 ms loaded; browser
        // text best 587 ms vs 25 ms budget). 100x catches hangs and
        // pathological regressions only; allocs below are the real gate.
        checkPerf("best frame at " + std::to_string(fixtureCount) + " fixtures",
                  bestFrameMs, 50.0, 5000.0, "ms");
        // Allocations are exact/load-independent: budget ~15% over the
        // measured baseline (62,248/frame at 1,000 fixtures), gate at 2x.
        const double allocBudget = 1500.0 + 70.0 * fixtureCount;
        checkPerf("allocs/frame at " + std::to_string(fixtureCount) + " fixtures",
                  allocsPerFrame, allocBudget, 2.0 * allocBudget, "allocs/frame");

        if (fixtureCount == 1000) {
            // Where do the ms/allocations go? Each stage in isolation.
            const auto values = effects.valuesAt(2.0);
            // Best-of-N timing (mean is reported too): a single preemption
            // must not fail the suite. Alloc budget ~15% over baseline,
            // gated at 2x (exact counts, load-independent).
            auto stage = [&](const char* name, double msBudget,
                             double allocBudget, auto&& fn) {
                double acc = 0.0;
                for (int f = 0; f < 3; ++f) acc += fn(f);
                g_allocCount = 0;
                g_allocBytes = 0;
                g_counting = true;
                double bestMs = 1e30;
                int done = 0;
                const auto s0 = Clock::now();
                for (int f = 0; f < 20 && (f < 3 || msSince(s0) < 500.0); ++f) {
                    const auto f0 = Clock::now();
                    acc += fn(f);
                    bestMs = std::min(bestMs, msSince(f0));
                    ++done;
                }
                const double meanMs = msSince(s0) / done;
                g_counting = false;
                const double allocs = g_allocCount.load() / static_cast<double>(done);
                std::cout << "    stage " << name << ": best " << bestMs
                          << " ms, mean " << meanMs << " ms, n=" << done << ", "
                          << allocs << " allocs, "
                          << g_allocBytes.load() / static_cast<double>(done) / 1024.0
                          << " KB per frame (acc " << acc << ")\n";
                checkPerf(std::string("stage best: ") + name, bestMs, msBudget,
                          std::max(2500.0, 100.0 * msBudget), "ms");
                checkPerf(std::string("stage allocs: ") + name, allocs, allocBudget,
                          2.0 * allocBudget + 1000.0, "allocs/frame");
            };
            stage("effects valuesAt", 25.0, 11000.0, [&](int f) {
                return static_cast<double>(effects.valuesAt(2.0 + f / 60.0).size());
            });
            stage("dmx writes only", 10.0, 7500.0, [&](int) {
                double acc = 0.0;
                auto vit = values.begin();
                for (int i = 0; i < fixtureCount; ++i, ++vit) {
                    const int universe = i / kPerUniverse + 1;
                    const int channel = (i % kPerUniverse) * kFootprint + 1;
                    const auto& v = vit->second;
                    engine.setChannel("fx", universe, channel,
                                      static_cast<std::uint8_t>(v.at("DIMMER") * 255));
                    engine.setAttributeNormalized("fx", universe, channel + 1, 16,
                                                  v.at("PAN"));
                    engine.setAttributeNormalized("fx", universe, channel + 3, 16,
                                                  v.at("TILT"));
                    acc += engine.requestedValue(universe, channel);
                }
                return acc;
            });
            stage("optics only", 10.0, 100.0, [&](int) {
                double acc = 0.0;
                auto vit = values.begin();
                for (int i = 0; i < fixtureCount; ++i, ++vit) {
                    lumen::modules::OpticalState state;
                    state.dimmer = vit->second.at("DIMMER");
                    state.zoom = vit->second.at("ZOOM");
                    acc += lumen::modules::OpticalEngine::evaluate(
                               optics[i], state, 12.0)
                               .peakIntensityRel;
                }
                return acc;
            });
            stage("snapshot only", 25.0, 55000.0, [&](int) {
                const auto snap = engine.snapshot();
                return static_cast<double>(snap.universes.size() + snap.value(1, 1));
            });
        }
    }

    const bool pass = g_failures == 0 && g_perfFailures == 0;
    std::cout << (pass ? "ALL PASS" : "FAILURES") << ": correctness "
              << (g_checks - g_failures) << "/" << g_checks << " checks; perf "
              << g_perfChecks << " budgets, " << g_perfWarnings
              << " warnings (report-only), " << g_perfFailures << " failures\n";
    return pass ? 0 : 1;
}

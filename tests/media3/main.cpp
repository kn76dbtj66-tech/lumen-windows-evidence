// LUMEN media3 tests: tiny self-contained harness (no gtest dependency).
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/ledvideo/*.cpp
//        src/media2/*.cpp src/media3/*.cpp tests/media3/main.cpp
//        -o /tmp/media3_tests && /tmp/media3_tests
#include "lumen/media3/media3.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <set>

using namespace lumen::media3;
using lumen::media2::MediaAsset;
using lumen::media2::MediaKind;
static int g_checks = 0, g_failures = 0;
#define CHECK(...) do { ++g_checks; if (!(__VA_ARGS__)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #__VA_ARGS__ "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static MediaAsset asset(const std::string& id, const std::string& path,
                        MediaKind kind = MediaKind::Video, double dur = 20) {
    MediaAsset a; a.id = id; a.path = path; a.kind = kind;
    a.width = 3840; a.height = 2160; a.durationSec = dur; a.fps = 25;
    a.fileSizeBytes = 500'000'000;
    return a;
}
static ContentLibrary sampleLib() {
    ContentLibrary lib;
    auto intro = asset("intro", "show/opening/intro_loop.mp4");
    intro.folder = "show/opening"; intro.tags = {"blue", "ambient"};
    intro.rating = 5; intro.playCount = 40; intro.codec = "hap";
    intro.colorLabel = "blue"; intro.checksum = 111;
    lib.add(intro);
    auto intro2 = asset("intro-v2", "show/opening/intro_loop_v2.mp4");
    intro2.folder = "show/opening"; intro2.tags = {"blue"}; intro2.rating = 3;
    intro2.checksum = 222;
    lib.add(intro2);
    auto logo = asset("logo", "brand/logo.png", MediaKind::Image, 0);
    logo.width = 1024; logo.height = 1024; logo.folder = "brand";
    logo.tags = {"brand"}; logo.rating = 4; logo.fileSizeBytes = 200000;
    lib.add(logo);
    auto sting = asset("sting", "audio/sting.wav", MediaKind::Audio, 3);
    sting.width = sting.height = 0; sting.tags = {"fx"};
    lib.add(sting);
    auto lost = asset("lost", "show/lost_clip.mov");
    lost.missing = true; lost.folder = "show";
    lib.add(lost);
    return lib;
}

// ---------------------------------------------------------------- library
static void testTextHelpers() {
    CHECK(slugify("Intro Loop (Final).MP4") == "intro-loop-final-mp4");
    CHECK(slugify("!!!") == "asset");
    CHECK(tokenize("Blue_Ambient-01 loop") ==
          std::vector<std::string>({"blue", "ambient", "01", "loop"}));
    CHECK(levenshtein("kitten", "sitting") == 3);
    CHECK_NEAR(similarity01("intro", "intro"), 1, 1e-9);
    CHECK(similarity01("intro", "xyzzy") < 0.4);
    auto id1 = stableAssetId("show/Intro Loop.mp4", 42);
    CHECK(id1 == stableAssetId("show/Intro Loop.mp4", 42));
    CHECK(id1 != stableAssetId("show/Intro Loop.mp4", 43));
    CHECK(id1.rfind("intro-loop-", 0) == 0);
}

static void testSearch() {
    auto lib = sampleLib();
    SearchIndex index; index.build(lib);
    CHECK(index.size() == 5);
    CHECK(index.query("").size() == 5);
    CHECK(index.query("intro").size() == 2);
    CHECK(index.query("tag:blue").size() == 2);
    CHECK(index.query("tag:blue rating>=4").size() == 1);
    CHECK(index.query("kind:image OR kind:audio").size() == 2);
    CHECK(index.query("kind:video NOT missing:true").size() == 2);
    CHECK(index.query("-tag:blue kind:video").size() == 1); // lost
    CHECK(index.query("(tag:blue OR tag:brand) rating>=4").size() == 2);
    CHECK(index.query("folder:show/opening").size() == 2);
    CHECK(index.query("dur<10").size() == 2); // sting 3s + logo 0s... logo dur 0
    CHECK(index.query("width>=3840").size() == 3);
    CHECK(index.query("codec:hap").size() == 1);
    CHECK(index.query("label:blue").size() == 1);
    CHECK(index.query("healthy:false").size() == 1); // lost (missing)
    // Fuzzy: one typo still finds intro.
    CHECK(index.query("intor").size() >= 1);
    // Ranking: exact name token beats others, score present.
    auto hits = index.query("logo");
    CHECK(hits.size() == 1 && hits[0].assetId == "logo" && hits[0].score > 0);
    CHECK(index.query("intro", 1).size() == 1); // limit
    CHECK(index.query("nosuchterm").empty());
    auto sug = index.suggest("int");
    CHECK(!sug.empty());
    CHECK(!index.suggest("tag:b").empty());
    // Parse validation.
    CHECK(parseQuery("tag:blue AND (rating>=3 OR kind:image)").ok);
    CHECK(!parseQuery("tag:blue AND (rating>=3").ok);
    CHECK(!parseQuery("bogusfield:x").ok);
    CHECK(parseQuery("").ok);
    CHECK(parseQuery("a b").normalized.find("AND") != std::string::npos);
}

static void testRules() {
    auto lib = sampleLib();
    auto rule = Rule::all({Rule::leaf("kind", Cmp::Eq, "video"),
                           Rule::leaf("rating", Cmp::Ge, "4")});
    CHECK(applyRule(lib, rule).size() == 1);
    auto rule2 = Rule::any({Rule::leaf("tag", Cmp::HasTag, "brand"),
                            Rule::leaf("tag", Cmp::HasTag, "fx")});
    CHECK(applyRule(lib, rule2).size() == 2);
    auto rule3 = Rule::negate(Rule::leaf("folder", Cmp::InFolder, "show"));
    CHECK(applyRule(lib, rule3).size() == 2); // logo + sting
    CHECK(Rule::leaf("name", Cmp::Contains, "intro").matches(*lib.find("intro")));
    CHECK(rule.describe().find("ALL") != std::string::npos);
    auto round = Rule::deserialize(rule2.serialize());
    CHECK(round && applyRule(lib, *round).size() == 2);
    CHECK(!Rule::deserialize("(bogus x)"));
    CHECK(!Rule::deserialize(""));
}

static void testIngest() {
    ContentLibrary lib;
    std::vector<MediaAsset> batch;
    auto a = asset("", "media/Clip One.mp4"); batch.push_back(a);
    auto b = asset("", "media/Clip Two.mp4"); batch.push_back(b);
    IngestOptions opts; opts.defaultFolder = "ingest"; opts.defaultTags = {"new"};
    auto rep = ingestBatch(lib, batch, opts);
    CHECK(rep.added == 2 && rep.errors.empty());
    CHECK(lib.size() == 2);
    for (auto& [id, asset_] : lib.assets()) {
        CHECK(asset_.folder == "ingest");
        CHECK(asset_.tags.count("new"));
        CHECK(!id.empty());
    }
    // Re-ingest same batch: Skip policy.
    rep = ingestBatch(lib, batch, opts);
    CHECK(rep.skipped == 2 && rep.added == 0);
    // KeepBoth duplicates under new ids.
    opts.policy = ConflictPolicy::KeepBoth;
    rep = ingestBatch(lib, batch, opts);
    CHECK(rep.added == 2 && lib.size() == 4);
    // Replace updates in place.
    auto changed = batch; changed[0].rating = 5;
    opts.policy = ConflictPolicy::Replace;
    rep = ingestBatch(lib, changed, opts);
    CHECK(rep.replaced == 2 && lib.size() == 4);
    // Unhealthy rejection.
    MediaAsset bad; bad.path = "x.mp4"; bad.kind = MediaKind::Video;
    opts.skipUnhealthy = true; opts.policy = ConflictPolicy::Skip;
    rep = ingestBatch(lib, {bad}, opts);
    CHECK(rep.rejected == 1);
}

static void testCollections() {
    CollectionTree tree;
    std::string err;
    CHECK(tree.add({"show", "Show", "", {}, {"live"}, ""}, &err));
    CHECK(tree.add({"opening", "Opening", "show", {"intro"}, {"blue"}, ""}));
    CHECK(tree.add({"finale", "Finale", "show", {"logo"}, {}, ""}));
    CHECK(!tree.add({"show", "Dup", "", {}, {}, ""}, &err));
    CHECK(!tree.add({"orphan", "O", "nope", {}, {}, ""}, &err));
    CHECK(tree.pathOf("opening") == "Show/Opening");
    CHECK(tree.descendantsOf("show").size() == 2);
    CHECK(tree.assetsRecursive("show") == std::set<std::string>({"intro", "logo"}));
    CHECK(tree.effectiveTags("opening") == std::set<std::string>({"live", "blue"}));
    CHECK(!tree.move("show", "opening")); // cycle
    CHECK(tree.move("finale", "opening"));
    CHECK(tree.pathOf("finale") == "Show/Opening/Finale");
    CHECK(tree.addAsset("finale", "sting"));
    CHECK(tree.collectionsOf("sting") == std::vector<std::string>{"finale"});
    auto text = tree.serialize();
    CollectionTree restored;
    CHECK(restored.deserialize(text, &err));
    CHECK(restored.size() == 3 && restored.pathOf("finale") == "Show/Opening/Finale");
    CHECK(restored.assetsRecursive("show").size() == 3);
    CHECK(!restored.deserialize("garbage", &err));
    CHECK(tree.remove("opening")); // finale reparents to show
    CHECK(tree.pathOf("finale") == "Show/Finale");
    CHECK(tree.removeAssetEverywhere("sting"));
}

static void testMetadata() {
    MetadataSchema schema;
    std::string err;
    CHECK(schema.define({"client", "Client", FieldType::Text, {}, true, ""}, &err));
    CHECK(schema.define({"bpm", "BPM", FieldType::Number, {}, false, "120"}));
    CHECK(schema.define({"approved", "Approved", FieldType::Bool, {}, false, "false"}));
    CHECK(schema.define({"showDate", "Show date", FieldType::Date, {}, false, ""}));
    CHECK(schema.define({"tier", "Tier", FieldType::Choice,
                         {"gold", "silver"}, false, "silver"}));
    CHECK(!schema.define({"client", "Dup", FieldType::Text, {}, false, ""}, &err));
    CHECK(!schema.define({"bad", "Bad", FieldType::Choice, {}, false, ""}, &err));
    CHECK(schema.validateValue("bpm", "128").empty());
    CHECK(!schema.validateValue("bpm", "fast").empty());
    CHECK(!schema.validateValue("showDate", "2026-13-01").empty());
    CHECK(schema.validateValue("showDate", "2026-12-17").empty());
    CHECK(!schema.validateValue("tier", "bronze").empty());
    CHECK(!schema.validateRecord({{"bpm", "120"}}).empty()); // missing client
    MetadataStore store(schema);
    CHECK(store.set("intro", "client", "Acme", &err));
    CHECK(!store.set("intro", "bpm", "fast", &err));
    CHECK(store.set("intro", "bpm", "128"));
    CHECK(store.get("intro", "client") == std::optional<std::string>("Acme"));
    CHECK(store.record("intro").at("tier") == "silver"); // default applied
    CHECK(store.assetsWhere("client", "Acme").size() == 1);
    auto text = store.serialize();
    MetadataStore restored(schema);
    CHECK(restored.deserialize(text, &err));
    CHECK(restored.get("intro", "bpm") == std::optional<std::string>("128"));
    CHECK(!restored.deserialize("nope", &err));
}

static void testUsageAuditProxy() {
    auto lib = sampleLib();
    lumen::media2::Playlist pl; pl.id = "pl1"; pl.name = "Main";
    pl.assetIds = {"intro", "logo"};
    CHECK(lib.addPlaylist(pl));
    UsageIndex usage;
    usage.indexPlaylists(lib);
    usage.add({"intro", "zone", "z1", "Main wall"});
    usage.add({"intro", "zone", "z1", "Main wall"}); // duplicate ignored
    CHECK(usage.usageCount("intro") == 2);
    CHECK(usage.unusedAssets(lib).size() == 3);
    auto impact = usage.impactOf({"intro", "sting"});
    CHECK(impact.size() == 1 && impact["intro"].size() == 2);
    usage.removeConsumer("zone", "z1");
    CHECK(usage.usageCount("intro") == 1);

    AuditOptions opts; opts.flagUnused = true; opts.minVideoHeight = 1080;
    auto issues = auditLibrary(lib, opts, &usage);
    auto hasCode = [&](const std::string& id, const std::string& code) {
        for (auto& i : issues) if (i.assetId == id && i.code == code) return true;
        return false;
    };
    CHECK(hasCode("lost", "missing"));
    CHECK(hasCode("intro", "no-proxy")); // 500MB 4K, no proxy
    CHECK(hasCode("sting", "unused"));
    CHECK(!issues.empty() && issues[0].severity == Severity::Error); // sorted
    auto plan = repairPlan(issues);
    bool relink = false, proxy = false;
    for (auto& s : plan) {
        if (s.assetId == "lost" && s.action == RepairAction::Relink) relink = true;
        if (s.assetId == "intro" && s.action == RepairAction::GenerateProxy) proxy = true;
    }
    CHECK(relink && proxy);
    // Safe repairs never delete.
    size_t before = lib.size();
    applySafeRepairs(lib, plan);
    CHECK(lib.size() == before);

    CHECK(estimateProxyBytes(*lib.find("intro"), 540) > 0);
    CHECK(estimateProxyBytes(*lib.find("logo"), 540) == 0); // still
    auto jobs = planProxies(lib, 10'000'000'000LL, 540);
    CHECK(jobs.size() >= 2);
    for (auto& j : jobs) CHECK(j.proxyH == 540 && j.proxyW % 2 == 0);
    auto tinyBudget = planProxies(lib, 1, 540);
    CHECK(tinyBudget.empty());
    // Highest priority first under a one-job budget.
    auto oneJob = planProxies(lib, jobs[0].estBytes, 540);
    CHECK(oneJob.size() == 1);

    auto evict = planEviction({{"a", 100, 10, false}, {"b", 100, 20, true},
                               {"c", 100, 30, false}}, 150);
    CHECK(evict.evictIds == std::vector<std::string>({"a", "c"}));
    CHECK(evict.fitsBudget);
    auto pinned = planEviction({{"b", 500, 20, true}}, 100);
    CHECK(pinned.evictIds.empty() && !pinned.fitsBudget);
    CHECK(planEviction({{"a", 10, 1, false}}, 100).evictIds.empty());
}

static void testRevisionsNearDupContact() {
    auto lib = sampleLib();
    RevisionStore revs;
    CHECK(revs.record(*lib.find("intro"), "import", 1000) == 1);
    auto changed = *lib.find("intro");
    changed.rating = 4; changed.tags.insert("featured"); changed.folder = "show";
    CHECK(revs.record(changed, "retagged", 2000) == 2);
    auto diff = revs.diff("intro", 1, 2);
    CHECK(diff.size() == 3);
    CHECK(lib.update(changed));
    CHECK(revs.rollback(lib, "intro", 1));
    CHECK(lib.find("intro")->rating == 5);
    CHECK(!revs.rollback(lib, "intro", 99));
    revs.prune("intro", 1);
    CHECK(revs.history("intro").size() == 1);

    auto groups = nearDuplicateGroups(lib, 0.7);
    bool found = false;
    for (auto& g : groups)
        if (std::find(g.assetIds.begin(), g.assetIds.end(), "intro") != g.assetIds.end() &&
            std::find(g.assetIds.begin(), g.assetIds.end(), "intro-v2") != g.assetIds.end())
            found = true;
    CHECK(found);

    auto sheet = makeContactSheet(lib, {"intro", "logo", "lost", "ghost"}, 2, 64, 36, 4);
    CHECK(sheet.valid());
    CHECK(sheet.width() == 2 * 64 + 12 && sheet.height() == 2 * 36 + 12);
    CHECK(sheet.stats().nonBlackPixels > 0);
    CHECK(!makeContactSheet(lib, {"intro"}, 0).valid());
}

// ---------------------------------------------------------------- shaders
static void testGenerators() {
    CHECK(allGenKinds().size() == 10);
    for (auto kind : allGenKinds()) {
        CHECK(genFromString(toString(kind)) == kind);
        auto frame = renderGen(kind, 96, 54, 1.25);
        CHECK(frame.valid());
        CHECK(frame.stats().nonBlackPixels > 100);
        // Deterministic.
        CHECK(frame.checksum() == renderGen(kind, 96, 54, 1.25).checksum());
        // Time moves the image (except possibly static-ish kinds at small size).
        CHECK(frame.checksum() != renderGen(kind, 96, 54, 3.7).checksum());
        // Tiled == untiled, pixel-identical.
        CHECK(frame.checksum() ==
              renderGenTiled(kind, 96, 54, 1.25, {}, 17).checksum());
    }
    CHECK(!genFromString("hologram"));
    CHECK(genIsAudioReactive(GenKind::PulseMatrix));
    CHECK(!renderGen(GenKind::JuliaFractal, 0, 10, 0).valid());
    // Params: symmetry/warp/invert change output; serialize round-trips.
    GenParams p; p.symmetry = 6; p.warp = 0.5; p.base.palette = "Ocean";
    p.base.seed = 9; p.detail = 0.8;
    auto round = GenParams::deserialize(p.serialize());
    CHECK(round.symmetry == 6 && round.base.palette == "Ocean" &&
          round.base.seed == 9);
    CHECK_NEAR(round.warp, 0.5, 1e-9);
    CHECK(renderGen(GenKind::JuliaFractal, 64, 64, 1, p).checksum() !=
          renderGen(GenKind::JuliaFractal, 64, 64, 1).checksum());
    // Audio reactivity: pulse matrix brightens with level + bands.
    GenParams quiet, loud;
    loud.base.audioLevel = 1; loud.base.bands.fill(1);
    auto q = renderGen(GenKind::PulseMatrix, 96, 54, 0.3, quiet);
    auto l = renderGen(GenKind::PulseMatrix, 96, 54, 0.3, loud);
    CHECK(l.stats().avgLuminance > q.stats().avgLuminance);
    // Preview preserves aspect and caps size.
    auto prev = renderGenPreview(GenKind::TopoContours, 1920, 1080, 0, {}, 160);
    CHECK(prev.width() == 160 && prev.height() == 90);
}

static void testSimulations() {
    ReactionDiffusion rd(64, 64, 3);
    double before = rd.coverage();
    rd.step(120);
    CHECK(rd.generation() == 120);
    CHECK(rd.coverage() > 0.01 && rd.coverage() < 0.95);
    CHECK(rd.coverage() != before);
    auto frame = rd.render(128, 72);
    CHECK(frame.valid() && frame.stats().nonBlackPixels > 0);
    ReactionDiffusion rd2(64, 64, 3); rd2.step(120);
    CHECK(rd2.render(128, 72).checksum() == frame.checksum()); // deterministic
    rd.setRegime(0.0367, 0.0649); rd.step(10);
    CHECK(rd.render(32, 32).valid());

    // Glider translates by (1,1) after 4 generations.
    CellularSim life(32, 32, CellRule::Life, 1, 0.0);
    life.setCell(1, 0, 1); life.setCell(2, 1, 1);
    life.setCell(0, 2, 1); life.setCell(1, 2, 1); life.setCell(2, 2, 1);
    CHECK(life.population() == 5);
    life.step(4);
    CHECK(life.population() == 5);
    CHECK(life.cell(2, 1) == 1 && life.cell(3, 2) == 1 && life.cell(1, 3) == 1);
    CellularSim brain(48, 48, CellRule::BriansBrain, 5, 0.2);
    brain.step(20);
    CHECK(brain.render(96, 96).valid());
    CellularSim seeds(48, 48, CellRule::Seeds, 5, 0.1);
    seeds.step(5);
    CHECK(seeds.generation() == 5);

    ParticleField particles(160, 90, 300, 7);
    for (int i = 0; i < 30; ++i) particles.step(1.0 / 30, 0.5);
    CHECK(particles.count() == 300);
    CHECK(particles.meanSpeed() > 0);
    auto pframe = particles.render();
    CHECK(pframe.valid() && pframe.stats().nonBlackPixels > 50);
    ParticleField again(160, 90, 300, 7);
    for (int i = 0; i < 30; ++i) again.step(1.0 / 30, 0.5);
    CHECK(again.render().checksum() == pframe.checksum());
}

static void testColourTools() {
    auto red = hsvToRgb({0, 1, 1});
    CHECK(red.r == 255 && red.g == 0 && red.b == 0);
    auto hsv = rgbToHsv({0, 255, 0});
    CHECK_NEAR(hsv.h, 1.0 / 3, 0.01);
    CHECK_NEAR(hsv.s, 1, 1e-9);
    for (auto harmony : {Harmony::Complementary, Harmony::Analogous,
                         Harmony::Triadic, Harmony::SplitComplementary,
                         Harmony::Monochrome, Harmony::Tetradic}) {
        auto pal = harmonyPalette({99, 102, 241, 255}, harmony);
        CHECK(pal.stops.size() >= 4);
        CHECK(pal.sample(0.5).a == 255);
    }
    auto photon = lumen::media2::paletteByName("Photon");
    CHECK(reversePalette(photon).sample(0) == photon.sample(0.999) ||
          reversePalette(photon).stops.front().color == photon.stops.back().color);
    CHECK(rotatePalette(photon, 0.5).sample(0.5) != photon.sample(0.5));
    auto blended = blendPalettes(photon, lumen::media2::paletteByName("Fire"), 0.5);
    CHECK(blended.stops.size() == 9);
    // Extraction from a two-colour frame finds both ends.
    lumen::ledvideo::Frame two(64, 64, {10, 10, 40, 255});
    two.fillRect({32, 0, 32, 64}, {240, 200, 60, 255});
    auto extracted = extractPalette(two, 2);
    CHECK(extracted.stops.size() == 2);
    CHECK(extracted.stops.front().color.luminance() <
          extracted.stops.back().color.luminance());
    auto mapped = gradientMap(two, photon);
    CHECK(mapped.valid() && mapped.at(0, 0) != mapped.at(63, 0));
}

static void testPostFx() {
    auto base = renderGen(GenKind::Interference, 96, 54, 1.0);
    PostFx identity;
    CHECK(identity.isIdentity());
    CHECK(applyPostFx(base, identity).checksum() == base.checksum());
    PostFx fx; fx.vignette = 0.9;
    auto vig = applyPostFx(base, fx);
    CHECK(vig.at(0, 0)->luminance() <= base.at(0, 0)->luminance());
    fx = {}; fx.invert = true;
    auto inv = applyPostFx(base, fx);
    CHECK(inv.at(10, 10)->r == 255 - base.at(10, 10)->r);
    fx = {}; fx.pixelate = 8;
    auto pix = applyPostFx(base, fx);
    CHECK(pix.at(1, 1) == pix.at(6, 6));
    fx = {}; fx.posterizeLevels = 2;
    auto post = applyPostFx(base, fx);
    for (auto& p : post.pixels()) CHECK(p.r == 0 || p.r == 255);
    fx = {}; fx.threshold = 0.5;
    auto thr = applyPostFx(base, fx);
    for (auto& p : thr.pixels()) CHECK(p.r == p.g && (p.r == 0 || p.r == 255));
    fx = {}; fx.scanlines = 1;
    auto scan = applyPostFx(base, fx);
    CHECK(scan.at(10, 11)->luminance() < base.at(10, 11)->luminance() + 1e-9);
    fx = {}; fx.grain = 0.8;
    CHECK(applyPostFx(base, fx, 42).checksum() ==
          applyPostFx(base, fx, 42).checksum());
    CHECK(applyPostFx(base, fx, 42).checksum() !=
          applyPostFx(base, fx, 43).checksum());
    fx = {}; fx.mirrorX = true;
    auto mir = applyPostFx(base, fx);
    CHECK(mir.at(2, 10) == mir.at(93, 10) || mir.at(2, 10)->r == mir.at(93, 10)->r);
    fx = {}; fx.kaleidoSegments = 6; fx.swirl = 1.2; fx.tileX = 2;
    CHECK(applyPostFx(base, fx).valid());
    fx = {}; fx.blurRadius = 3; fx.bloom = 0.8; fx.edgeAmount = 0.5;
    fx.chromaticPx = 3; fx.hueRotateDeg = 90; fx.saturation = 1.5; fx.dither = true;
    auto full = applyPostFx(base, fx, 1);
    CHECK(full.valid() && full.checksum() != base.checksum());
    // Serialize round-trip.
    auto round = PostFx::deserialize(fx.serialize());
    CHECK(round.blurRadius == 3 && round.chromaticPx == 3 && round.dither);
    CHECK_NEAR(round.bloom, 0.8, 1e-9);
    // Blur reduces variance; sobel finds edges in a split frame.
    lumen::ledvideo::Frame split(64, 64, {0, 0, 0, 255});
    split.fillRect({32, 0, 32, 64}, {255, 255, 255, 255});
    auto edges = sobelEdges(split);
    CHECK(edges.at(32, 32)->r > 200);
    CHECK(edges.at(4, 32)->r < 20);
    auto blurred = boxBlur(split, 4);
    CHECK(blurred.at(32, 32)->r > 40 && blurred.at(32, 32)->r < 220);
}

static void testGraphAutomationPresets() {
    ShaderGraph graph;
    std::string err;
    GraphNode gen; gen.id = "gen"; gen.kind = NodeKind::GenSource;
    gen.genKind = GenKind::CrystalCells;
    CHECK(graph.addNode(gen, &err));
    GraphNode fx; fx.id = "fx"; fx.kind = NodeKind::PostFxNode;
    fx.inputs = {"gen"}; fx.fx.vignette = 0.5; fx.fx.bloom = 0.4;
    CHECK(graph.addNode(fx));
    GraphNode grad; grad.id = "grad"; grad.kind = NodeKind::Gradient;
    grad.palette = "Sunset";
    CHECK(graph.addNode(grad));
    GraphNode blend; blend.id = "out"; blend.kind = NodeKind::Blend;
    blend.inputs = {"fx", "grad"}; blend.opacity = 0.35;
    blend.blend = lumen::ledvideo::BlendMode::Screen;
    CHECK(graph.addNode(blend));
    CHECK(!graph.addNode(gen, &err)); // duplicate
    CHECK(graph.validate("out").empty());
    CHECK(graph.topoOrder("out").size() == 4);
    CHECK(graph.topoOrder("out").back() == "out");
    auto frame = graph.render("out", 96, 54, 1.0);
    CHECK(frame.valid() && frame.stats().nonBlackPixels > 100);
    CHECK(frame.checksum() == graph.render("out", 96, 54, 1.0).checksum());
    // Transform + mask nodes.
    GraphNode xf; xf.id = "xf"; xf.kind = NodeKind::Transform;
    xf.inputs = {"gen"}; xf.rotationDeg = 30; xf.scaleXY = 1.4;
    CHECK(graph.addNode(xf));
    CHECK(graph.render("xf", 64, 64, 0).valid());
    GraphNode mask; mask.id = "masked"; mask.kind = NodeKind::MaskLuminance;
    mask.inputs = {"gen", "grad"}; mask.opacity = 0.8;
    CHECK(graph.addNode(mask));
    CHECK(graph.render("masked", 64, 64, 0).valid());
    // Disabled node passes input through.
    graph.node("fx")->enabled = false;
    CHECK(graph.render("fx", 64, 36, 0).checksum() ==
          graph.render("gen", 64, 36, 0).checksum());
    graph.node("fx")->enabled = true;
    // Cycle + missing input validation.
    GraphNode cyc; cyc.id = "cyc"; cyc.kind = NodeKind::PostFxNode;
    cyc.inputs = {"cyc"};
    CHECK(graph.addNode(cyc));
    CHECK(!graph.validate("cyc").empty());
    CHECK(!graph.render("cyc", 32, 32, 0).valid());
    CHECK(graph.removeNode("cyc"));
    GraphNode broken; broken.id = "broken"; broken.kind = NodeKind::Blend;
    broken.inputs = {"gen", "ghost"};
    CHECK(graph.addNode(broken));
    CHECK(!graph.validate("broken").empty());
    CHECK(graph.removeNode("broken"));
    // Serialize round-trip renders identically.
    ShaderGraph restored;
    CHECK(restored.deserialize(graph.serialize(), &err));
    CHECK(restored.render("out", 96, 54, 1.0).checksum() == frame.checksum());
    CHECK(!restored.deserialize("junk", &err));

    // Automation.
    ParamTrack track;
    track.add({0, 0.2, Ease::Linear});
    track.add({2, 1.0, Ease::Linear});
    track.add({4, 0.2, Ease::Hold});
    CHECK_NEAR(track.sample(0), 0.2, 1e-9);
    CHECK_NEAR(track.sample(1), 0.6, 1e-9);
    CHECK_NEAR(track.sample(99), 0.2, 1e-9);
    CHECK_NEAR(track.sampleLooped(5, 4), track.sample(1), 1e-9);
    CHECK_NEAR(applyEase(Ease::Smooth, 0.5), 0.5, 1e-9);
    Lfo sine; sine.rateHz = 1; sine.depth = 0.5; sine.offset = 0.5;
    CHECK_NEAR(sine.sample(0), 0.5, 1e-9);
    CHECK_NEAR(sine.sample(0.25), 1.0, 1e-6);
    Lfo square; square.shape = LfoShape::Square; square.rateHz = 1;
    CHECK(square.sample(0.1) > square.sample(0.6));
    ShaderParams params;
    auto unknown = applyAutomation(params, {{"speed", track}, {"bogus", track}},
                                   {{"intensity", sine}}, 1.0);
    CHECK(unknown.size() == 1 && unknown[0] == "bogus");
    CHECK_NEAR(params.speed, 0.6, 1e-9);
    CHECK_NEAR(quantizeToBeat(1.03, 120), 1.0, 1e-9);
    CHECK_NEAR(quantizeToBeat(1.03, 0), 1.03, 1e-9);

    auto presets = builtinGenPresets();
    CHECK(presets.size() >= 10);
    CHECK(genPresetByName("beat matrix").has_value());
    CHECK(!genPresetByName("nope"));
    auto sug = suggestGen("calm ambient", 0.15);
    CHECK(sug.confidence > 0.5);
    CHECK(suggestGen("party drop", 0.95, 140).preset.kind == GenKind::PulseMatrix);
    CHECK(suggestGen("cyber tech", 0.6).preset.kind == GenKind::CircuitTraces);
    for (auto& p : presets)
        CHECK(renderGen(p.kind, 48, 27, 0.5, p.params).valid());
}

// ---------------------------------------------------------------- mapping
static void testHomographyBezier() {
    Quad unit = Quad::unit();
    Quad skewed = {{{{0.1, 0.05}, {0.95, 0.15}, {0.85, 0.95}, {0.05, 0.85}}}};
    auto h = Homography::fromQuadToQuad(unit, skewed);
    CHECK(h.has_value());
    CHECK(h->reprojectionError({unit.c.begin(), unit.c.end()},
                               {skewed.c.begin(), skewed.c.end()}) < 1e-9);
    auto inv = h->inverse();
    CHECK(inv.has_value());
    auto roundTrip = inv->apply(h->apply({0.3, 0.7}));
    CHECK_NEAR(roundTrip.x, 0.3, 1e-9);
    CHECK_NEAR(roundTrip.y, 0.7, 1e-9);
    CHECK(Homography{}.isIdentity());
    CHECK((*h * *inv).isIdentity(1e-6));
    auto restored = Homography::deserialize(h->serialize());
    CHECK(restored && restored->reprojectionError(
              {unit.c.begin(), unit.c.end()},
              {skewed.c.begin(), skewed.c.end()}) < 1e-6);
    // Least squares with noisy extra points stays close.
    std::vector<Point2> src, dst;
    for (int j = 0; j <= 2; ++j)
        for (int i = 0; i <= 2; ++i) {
            Point2 p{i / 2.0, j / 2.0};
            src.push_back(p);
            Point2 q = h->apply(p);
            q.x += (i == 1 && j == 1) ? 0.004 : 0; // noise
            dst.push_back(q);
        }
    auto est = Homography::estimate(src, dst);
    CHECK(est && est->reprojectionError(src, dst) < 0.005);
    CHECK(!Homography::estimate({{0, 0}}, {{0, 0}}));
    // Warp: identity preserves, skewed moves content.
    auto pattern = renderPattern(PatternKind::Checker, 64, 64, 4, 4);
    CHECK(warpFrame(pattern, Homography{}, 64, 64).checksum() ==
          pattern.checksum());
    auto warped = warpFrame(pattern, *h, 64, 64);
    CHECK(warped.valid() && warped.checksum() != pattern.checksum());
    CHECK(warped.at(0, 0)->r == 0); // outside quad = background

    BezierPatch patch;
    CHECK_NEAR(patch.forward(0.3, 0.7).x, 0.3, 1e-9);
    CHECK_NEAR(patch.maxDisplacement(), 0, 1e-9);
    patch.setControl(1, 1, {0.45, 0.3});
    patch.setControl(2, 2, {0.6, 0.75});
    CHECK(patch.maxDisplacement() > 0.05);
    auto fwd = patch.forward(0.4, 0.6);
    auto back = patch.inverse(fwd);
    CHECK(back.has_value());
    CHECK_NEAR(back->x, 0.4, 0.01);
    CHECK_NEAR(back->y, 0.6, 0.01);
    CHECK(!patch.inverse({5, 5}));
    auto patchRound = BezierPatch::deserialize(patch.serialize());
    CHECK(patchRound && std::abs(patchRound->forward(0.4, 0.6).x - fwd.x) < 1e-9);
    CHECK(!patch.setControl(9, 0, {0, 0}));
}

static void testMasks() {
    auto ellipse = MaskShape::ellipse({0.5, 0.5}, 0.4, 0.3, 0.05);
    CHECK_NEAR(ellipse.alphaAt({0.5, 0.5}), 1, 1e-9);
    CHECK_NEAR(ellipse.alphaAt({0.02, 0.02}), 0, 1e-9);
    double edge = ellipse.alphaAt({0.9, 0.5});
    CHECK(edge > 0.2 && edge < 0.8); // feather zone
    auto rr = MaskShape::roundedRect({0.5, 0.5}, 0.4, 0.4, 0.1);
    CHECK(rr.alphaAt({0.5, 0.5}) == 1);
    CHECK(rr.alphaAt({0.12, 0.12}) == 0); // rounded corner cut
    CHECK(rr.alphaAt({0.5, 0.12}) == 1);
    auto poly = MaskShape::fromPolygon({{0.1, 0.1}, {0.9, 0.1}, {0.5, 0.9}});
    CHECK(poly.alphaAt({0.5, 0.3}) == 1);
    CHECK(poly.alphaAt({0.1, 0.85}) == 0);
    poly.holes = {{{0.4, 0.25}, {0.6, 0.25}, {0.5, 0.45}}};
    CHECK(poly.alphaAt({0.5, 0.32}) == 0); // hole
    auto inverted = ellipse; inverted.invert = true; inverted.feather = 0;
    CHECK(inverted.alphaAt({0.5, 0.5}) == 0);
    CHECK(MaskShape::ellipse({0.5, 0.5}, -1, 0.3).validate().size() == 1);

    MaskStack stack;
    CHECK(stack.alphaAt({0.5, 0.5}) == 1); // empty = no mask
    stack.add({MaskShape::roundedRect({0.5, 0.5}, 0.45, 0.45, 0.05),
               MaskOp::Union, 1});
    stack.add({MaskShape::ellipse({0.5, 0.5}, 0.2, 0.2), MaskOp::Subtract, 1});
    CHECK(stack.alphaAt({0.5, 0.5}) == 0);      // subtracted centre
    CHECK(stack.alphaAt({0.5, 0.15}) == 1);
    double coverage = stack.coverage();
    CHECK(coverage > 0.5 && coverage < 0.85);
    auto raster = stack.rasterize(64, 64);
    CHECK(raster.valid() && raster.at(32, 32)->a == 0);
    auto frame = renderGen(GenKind::TopoContours, 64, 64, 0);
    auto masked = stack.applyTo(frame);
    CHECK(masked.at(32, 32)->a == 0 && masked.at(32, 8)->a == 255);
    MaskStack restored;
    std::string err;
    CHECK(restored.deserialize(stack.serialize(), &err));
    CHECK_NEAR(restored.coverage(), coverage, 0.02);
    CHECK(!restored.deserialize("junk", &err));

    // Alpha morphology.
    lumen::ledvideo::Frame dot(32, 32, {255, 255, 255, 0});
    dot.fillRect({15, 15, 2, 2}, {255, 255, 255, 255});
    CHECK(dilateAlpha(dot, 2).at(13, 16)->a == 255);
    CHECK(erodeAlpha(dilateAlpha(dot, 3), 3).at(16, 16)->a == 255);
    CHECK(blurAlpha(dot, 2).at(16, 16)->a > 0);
    CHECK(thresholdAlpha(blurAlpha(dot, 2), 0.5).at(16, 16)->a == 0 ||
          thresholdAlpha(blurAlpha(dot, 2), 0.5).at(16, 16)->a == 255);
}

static void testPatternsSurfacesPanels() {
    for (auto kind : allPatterns()) {
        auto frame = renderPattern(kind, 128, 72, 8, 4);
        CHECK(frame.valid());
        CHECK(frame.stats().nonBlackPixels > 100);
    }
    auto checker = renderPattern(PatternKind::Checker, 64, 64, 2, 2);
    CHECK(checker.at(8, 8) != checker.at(40, 8));
    auto bars = renderPattern(PatternKind::ColorBars, 80, 40);
    CHECK(bars.at(5, 5)->r > 150 && bars.at(75, 5)->r < 60);
    auto ids = renderPattern(PatternKind::PanelIds, 128, 64, 4, 2);
    CHECK(ids.valid());

    Surface surface;
    surface.widthM = 6; surface.heightM = 3.375; surface.distanceM = 9;
    surface.projector.lumens = 12000;
    CHECK_NEAR(surface.throwRatio(), 1.5, 1e-9);
    CHECK(surface.lensFits());
    CHECK_NEAR(surface.illuminanceLux(), 12000 / 20.25, 0.1);
    CHECK(surface.luminanceNits() > 100);
    CHECK_NEAR(surface.pixelPitchMm(), 3.125, 0.01);
    CHECK(surface.validate().empty());
    surface.distanceM = 20;
    CHECK(!surface.lensFits() && !surface.validate().empty());
    auto range = throwDistanceRange(surface.projector, 6);
    CHECK_NEAR(range.first, 7.2, 1e-9);
    CHECK_NEAR(lumensForLux(500, 20), 10000, 1e-9);

    // Auto soft-edge between side-by-side overlapping rects.
    lumen::ledvideo::RectF left{0, 0, 0.6, 1}, right{0.4, 0, 1, 1};
    auto blendL = autoEdgeBlend(left, right);
    CHECK_NEAR(blendL.right, 0.2 / 0.6, 1e-9);
    CHECK(blendL.left == 0);
    auto blendR = autoEdgeBlend(right, left);
    CHECK_NEAR(blendR.left, 0.2 / 0.6, 1e-9);
    CHECK_NEAR(rectOverlapArea(left, right), 0.2, 1e-9);
    CHECK(autoEdgeBlend({0, 0, 0.4, 1}, {0.6, 0, 1, 1}).right == 0);

    PanelGrid grid; grid.cols = 3; grid.rows = 2;
    grid.panelW = 16; grid.panelH = 8; grid.gapX = 2; grid.gapY = 1;
    CHECK(grid.valid());
    CHECK(grid.totalW() == 52 && grid.totalH() == 17);
    CHECK(wiringOrder(grid) == std::vector<int>({0, 1, 2, 5, 4, 3}));
    grid.serpentine = false;
    CHECK(wiringOrder(grid) == std::vector<int>({0, 1, 2, 3, 4, 5}));
    grid.serpentine = true;
    auto src = renderGen(GenKind::CrystalCells, grid.totalW(), grid.totalH(), 0.5);
    auto panels = sliceToPanels(src, grid);
    CHECK(panels.size() == 6);
    auto assembled = assemblePanels(panels, grid);
    // Round-trip exact except gap columns (background).
    bool exact = true;
    for (int y = 0; y < grid.totalH() && exact; ++y)
        for (int x = 0; x < grid.totalW(); ++x) {
            bool gap = (x % (grid.panelW + grid.gapX)) >= grid.panelW ||
                       (y % (grid.panelH + grid.gapY)) >= grid.panelH;
            if (!gap && assembled.at(x, y) != src.at(x, y)) exact = false;
        }
    CHECK(exact);
    // Rotated panel: dimensions swap, round-trip still exact.
    grid.rotationsDeg = {0, 90, 180, 270, 0, 0};
    auto rotPanels = sliceToPanels(src, grid);
    CHECK(rotPanels[1].width() == grid.panelH &&
          rotPanels[1].height() == grid.panelW);
    auto rotAssembled = assemblePanels(rotPanels, grid);
    CHECK(rotAssembled.at(20, 4) == src.at(20, 4));
    CHECK(rotAssembled.at(4, 12) == src.at(4, 12));
    auto map = exportPixelMap(grid);
    CHECK(map.find("wire,panel,lx,ly,srcX,srcY") != std::string::npos);
    CHECK(!ledSourcePixel(grid, 99, 0, 0));
    CHECK(!ledSourcePixel(grid, 0, 999, 0));
}

static void testDiagnosticsHistory() {
    auto identity = distortionOf(Homography{});
    CHECK_NEAR(identity.meanAreaScale, 1, 1e-6);
    CHECK_NEAR(identity.maxAnisotropy, 1, 0.01);
    CHECK(!identity.flips);
    Quad stretched = {{{{0, 0}, {1, 0}, {1, 0.25}, {0, 0.25}}}};
    auto dist = distortionOf(stretched);
    CHECK(dist.meanAreaScale < 0.3);
    CHECK(dist.maxAnisotropy > 3);
    Quad mirrored = {{{{1, 0}, {0, 0}, {0, 1}, {1, 1}}}};
    CHECK(distortionOf(mirrored).flips);
    CHECK(seamVisibility(0.3, 2.2, 2.2, 0) < seamVisibility(0.02, 2.2, 2.2, 0));
    CHECK(seamVisibility(0.3, 2.2, 3.2, 0.5) > seamVisibility(0.3, 2.2, 2.2, 0));

    auto nudged = nudgeCorner(Quad::unit(), 1, 0.03, -0.02, 0.05);
    CHECK_NEAR(nudged.c[1].x, 1.05, 1e-9);
    CHECK_NEAR(nudged.c[1].y, 0.0, 1e-9);
    CHECK(nudgeCorner(Quad::unit(), 9, 1, 1).c[0].x == 0);

    SnapshotHistory history;
    CHECK(!history.canUndo() && !history.current());
    history.push("init", "state0");
    history.push("edit", "state1");
    history.push("edit2", "state2");
    CHECK(history.current() == std::optional<std::string>("state2"));
    CHECK(history.undo() == std::optional<std::string>("state1"));
    CHECK(history.undo() == std::optional<std::string>("state0"));
    CHECK(!history.canUndo());
    CHECK(history.redo() == std::optional<std::string>("state1"));
    history.push("branch", "stateX"); // clears redo
    CHECK(!history.canRedo());
    CHECK(history.currentLabel() == "branch");
    history.setCapacity(2);
    CHECK(history.depth() <= 2);
}

// ---------------------------------------------------------------- pipeline
static void testPipeline() {
    MediaPipeline pipe(320, 180);
    auto lib = sampleLib();
    // Move sample assets in via ingest (library is owned by the pipeline).
    std::vector<MediaAsset> items;
    for (auto& [id, a] : lib.assets()) items.push_back(a);
    ingestBatch(pipe.library(), items, {});
    CHECK(pipe.library().size() == 5);
    // Graph with one gen node.
    GraphNode gen; gen.id = "main"; gen.kind = NodeKind::GenSource;
    gen.genKind = GenKind::FlowField;
    CHECK(pipe.graph().addNode(gen));
    MaskStack vignetteMask;
    vignetteMask.add({MaskShape::ellipse({0.5, 0.5}, 0.5, 0.5, 0.1),
                      MaskOp::Union, 1});
    pipe.setMask("round", vignetteMask);

    auto layout = lumen::media2::presetLayout("split2h");
    pipe.layout() = layout;
    auto& zones = pipe.layout().zones();
    CHECK(zones.size() == 2);
    pipe.layout().zone(zones[0].id)->contentId = "gen:julia?palette=Ocean";
    pipe.layout().zone(zones[1].id)->contentId = "asset:intro";
    CHECK(pipe.setZoneMask(zones[0].id, "round"));
    CHECK(!pipe.setZoneMask(zones[0].id, "ghost"));
    std::vector<std::string> missing;
    auto frame = pipe.render(1.0, &missing);
    CHECK(frame.valid() && frame.width() == 320);
    CHECK(missing.empty());
    CHECK(frame.stats().nonBlackPixels > 1000);
    CHECK(pipe.stats().framesRendered == 1);
    CHECK(pipe.stats().coverage > 0.9);

    // Broken content -> magenta slate + reported, never silent.
    pipe.layout().zone(zones[1].id)->contentId = "asset:ghost";
    frame = pipe.render(1.0, &missing);
    CHECK(missing.size() == 1);
    auto diag = pipe.diagnose();
    CHECK(diag.size() == 2 && diag[0].resolved && !diag[1].resolved);
    CHECK(diag[1].problem.find("ghost") != std::string::npos);
    pipe.layout().zone(zones[1].id)->contentId = "graph:main";
    CHECK(pipe.diagnose()[1].resolved);

    // Content schemes.
    std::string problem;
    CHECK(pipe.resolveContent("solid:#22d3ee", 32, 32, 0)->at(0, 0)->g == 0xd3);
    CHECK(pipe.resolveContent("solid:#0f0", 8, 8, 0)->at(0, 0)->g == 255);
    CHECK(!pipe.resolveContent("solid:banana", 8, 8, 0, &problem));
    CHECK(pipe.resolveContent("pattern:checker", 32, 32, 0).has_value());
    CHECK(pipe.resolveContent("shader:plasma", 32, 32, 0).has_value());
    CHECK(pipe.resolveContent("mask:round", 32, 32, 0).has_value());
    CHECK(!pipe.resolveContent("asset:lost", 32, 32, 0, &problem)); // missing file
    CHECK(!pipe.resolveContent("wat:ever", 32, 32, 0, &problem));
    CHECK(splitContentRef("gen:julia").first == "gen");
    CHECK(parseHexColor("#11223344")->a == 0x44);
    CHECK(!parseHexColor("#12"));

    // Generative asset renders through the asset scheme.
    MediaAsset genAsset = asset("genasset", "", MediaKind::Generative, 0);
    genAsset.shaderName = "truchet";
    GenParams gp; gp.base.palette = "Sunset";
    genAsset.shaderParams = gp.base.serialize();
    CHECK(pipe.library().add(genAsset));
    auto genFrame = pipe.resolveContent("asset:genasset", 64, 36, 0.5);
    CHECK(genFrame && genFrame->stats().nonBlackPixels > 100);

    // Collection content + usage refresh.
    CHECK(pipe.collections().add({"col", "Col", "", {"logo"}, {}, ""}));
    CHECK(pipe.resolveContent("collection:col", 32, 32, 0).has_value());
    pipe.layout().zone(zones[1].id)->contentId = "asset:logo";
    pipe.refreshUsage();
    CHECK(pipe.usage().usageCount("logo") >= 1);

    // Blackout / grand master.
    pipe.setBlackout(true);
    CHECK(pipe.render(2.0).stats().nonBlackPixels == 0);
    pipe.setBlackout(false);
    pipe.setGrandMaster(0.5);
    auto dim = pipe.render(1.0);
    pipe.setGrandMaster(1.0);
    auto bright = pipe.render(1.0);
    CHECK(dim.stats().avgLuminance < bright.stats().avgLuminance);
    CHECK(pipe.report().find("media3 pipeline") != std::string::npos);
    CHECK(pipe.resize(160, 90));
    CHECK(!pipe.resize(4, 4));
}

int main() {
    testTextHelpers();
    testSearch();
    testRules();
    testIngest();
    testCollections();
    testMetadata();
    testUsageAuditProxy();
    testRevisionsNearDupContact();
    testGenerators();
    testSimulations();
    testColourTools();
    testPostFx();
    testGraphAutomationPresets();
    testHomographyBezier();
    testMasks();
    testPatternsSurfacesPanels();
    testDiagnosticsHistory();
    testPipeline();
    std::cout << "media3 tests: " << g_checks << " checks, "
              << g_failures << " failures\n";
    return g_failures ? 1 : 0;
}

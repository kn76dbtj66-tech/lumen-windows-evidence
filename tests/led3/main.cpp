// LUMEN led3 tests: panel calibration, processor config, content mapping.
// Self-contained harness (no gtest), same style as tests/led2.
// Build: g++ -std=c++20 -Wall -Wextra -Iinclude src/led3/*.cpp
//        tests/led3/main.cpp -o /tmp/led3_tests
#include "lumen/led3/led3.hpp"

#include <cmath>
#include <iostream>
#include <set>

using namespace lumen::led3;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) do { ++g_checks; const double _a = (a), _b = (b); \
    if (std::abs(_a - _b) > (eps)) { ++g_failures; \
        std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #a " = " << _a \
                  << " expected " << _b << " +- " << (eps) << "\n"; } } while (0)

static bool hasCode(const IssueList& issues, const std::string& code) {
    for (const auto& i : issues)
        if (i.code == code) return true;
    return false;
}
// A plausible measured panel: wide-ish primaries, ~1000 nit white.
static PanelMeasurement panel(std::string id, double whiteNits = 1000.0,
                              std::string batch = "B1") {
    PanelMeasurement m;
    m.id = std::move(id);
    m.serial = "SN-" + m.id;
    m.batch = std::move(batch);
    m.primaries = {{0.680, 0.320}, {0.280, 0.680}, {0.150, 0.060}};
    m.lumR = 0.212 * whiteNits;
    m.lumG = 0.715 * whiteNits;
    m.lumB = 0.073 * whiteNits;
    m.measuredWhite = {0.3127, 0.3290};
    m.measuredWhiteNits = whiteNits;
    m.measuredGamma = 2.2;
    m.totalPixels = 128 * 128;
    return m;
}

// ------------------------------------------------------------- calibration
static void testColourBasics() {
    const Xyz xyz = xyYToXyz({0.3127, 0.3290}, 100.0);
    CHECK_NEAR(xyz.y, 100.0, 1e-9);
    const Xy back = xyzToXy(xyz);
    CHECK_NEAR(back.x, 0.3127, 1e-9);
    CHECK_NEAR(back.y, 0.3290, 1e-9);
    CHECK(xyYToXyz({0.3, 0.0}, 100).y == 0); // degenerate -> zero, no NaN
    CHECK(xyzToXy({0, 0, 0}).x == 0);
    CHECK_NEAR(deltaE76(xyzToLab(xyz, xyz), xyzToLab(xyz, xyz)), 0.0, 1e-9);
    CHECK_NEAR(xyzToLab(xyz, xyz).l, 100.0, 1e-6);
    CHECK(whitePresetXy(WhitePreset::D65).x == 0.3127);
    const auto k6500 = kelvinToXy(6500);
    CHECK(k6500.has_value());
    CHECK_NEAR(k6500->x, 0.3135, 0.005);
    CHECK_NEAR(k6500->y, 0.3237, 0.01);
    CHECK(!kelvinToXy(1000).has_value());
    CHECK(!kelvinToXy(30000).has_value());
    CHECK(gamutAreaRatio(gamutPrimaries(GamutPreset::SrgbRec709),
                         GamutPreset::SrgbRec709) > 0.999);
    CHECK(gamutAreaRatio(gamutPrimaries(GamutPreset::Rec2020),
                         GamutPreset::SrgbRec709) > 1.5);
    CHECK(xyInsideGamut(whitePresetXy(WhitePreset::D65),
                        gamutPrimaries(GamutPreset::SrgbRec709)));
    CHECK(!xyInsideGamut({0.70, 0.29}, gamutPrimaries(GamutPreset::SrgbRec709)));
}

static void testCorrection() {
    const auto m = panel("P1");
    CHECK(validateMeasurement(m).empty());
    CalTarget target; // D65, 800 nits
    const auto c = computeCorrection(m, target);
    CHECK(c.ok());
    CHECK(c.reachable);
    CHECK(c.inGamut);
    CHECK(c.gainR > 0 && c.gainR <= 1 && c.gainG > 0 && c.gainG <= 1 &&
          c.gainB > 0 && c.gainB <= 1);
    CHECK_NEAR(c.predictedNits, 800.0, 1.0);
    CHECK_NEAR(c.predictedWhite.x, 0.3127, 0.002);
    CHECK_NEAR(c.predictedWhite.y, 0.3290, 0.002);
    CHECK(c.deltaEWhite < 1.0);
    CHECK(c.achievableNits > 800.0);
    CHECK_NEAR(maxLuminanceAtWhite(m, target.white), c.achievableNits, 1.0);

    // Asking for more than the panel has: white preserved, luminance capped.
    target.luminanceNits = 5000;
    const auto capped = computeCorrection(m, target);
    CHECK(!capped.reachable);
    CHECK(hasCode(capped.issues, "panel.luminance_unreachable"));
    CHECK_NEAR(capped.predictedNits, capped.achievableNits, 1.0);
    CHECK_NEAR(capped.predictedWhite.x, 0.3127, 0.002);
    CHECK(std::max({capped.gainR, capped.gainG, capped.gainB}) <= 1.0);

    // Invalid measurement / target are issues, never NaNs.
    auto bad = panel("bad");
    bad.lumG = -5;
    CHECK(hasErrors(validateMeasurement(bad)));
    CHECK(!computeCorrection(bad, CalTarget{}).ok());
    CalTarget badTarget;
    badTarget.luminanceNits = 0;
    CHECK(hasCode(computeCorrection(m, badTarget).issues, "target.invalid"));

    // Dead-pixel tolerance.
    auto dead = panel("dead");
    dead.deadPixels = 10; // 10/16384 = 610 ppm
    CHECK(hasCode(computeCorrection(dead, CalTarget{}).issues,
                  "panel.dead_pixels_high"));
}

static void testUniformityAndSeams() {
    auto m = panel("U1");
    m.uniCols = 3; m.uniRows = 3;
    m.uniformity = {1000, 980, 1000, 970, 1050, 970, 1000, 980, 900};
    const auto s = analyzeUniformity(m);
    CHECK(s.valid);
    CHECK_NEAR(s.min, 900, 1e-9);
    CHECK_NEAR(s.max, 1050, 1e-9);
    CHECK(s.worstIndex == 8);
    CHECK(s.maxDevPct > 5.0);
    CHECK_NEAR(s.minMaxRatio, 900.0 / 1050.0, 1e-9);
    const auto toMin = uniformityGainMap(m, FlattenMode::ToMin);
    CHECK(toMin.size() == 9);
    for (std::size_t i = 0; i < 9; ++i)
        CHECK_NEAR(toMin[i] * m.uniformity[i], 900.0, 1e-6); // exactly flat
    const auto toMean = uniformityGainMap(m, FlattenMode::ToMeanCapped);
    CHECK(toMean[8] == 1.0);          // dim cell never boosted
    CHECK(toMean[4] < 1.0);           // bright centre pulled down
    CHECK(uniformityGainMap(panel("none"), FlattenMode::ToMin).empty());
    auto badShape = m;
    badShape.uniCols = 2;
    CHECK(hasCode(validateMeasurement(badShape), "panel.uniformity_shape"));

    // Seams: identical neighbours low risk; dim + other batch higher.
    std::vector<PanelMeasurement> panels = {panel("A"), panel("B"),
                                            panel("C", 850, "B2"), panel("D")};
    std::vector<PanelPosition> pos = {{"A", 0, 0}, {"B", 0, 1}, {"C", 1, 0}, {"D", 1, 1}};
    IssueList issues;
    const auto seams = seamReport(panels, pos, &issues);
    CHECK(issues.empty());
    CHECK(seams.size() == 4); // 2 horizontal + 2 vertical
    bool sawHigh = false, sawBatch = false;
    for (const auto& f : seams) {
        if (f.risk == SeamRisk::High) sawHigh = true;
        if (f.batchMismatch) sawBatch = true;
        if (f.panelA == "A" && f.panelB == "B") CHECK(f.risk == SeamRisk::Low);
    }
    CHECK(sawHigh);   // 1000 vs 850 nits = 16% diff
    CHECK(sawBatch);
    const auto badSeams = seamReport(panels, {{"ZZ", 0, 0}, {"A", 0, 0}, {"B", 0, 0}}, &issues);
    CHECK(hasCode(issues, "seam.unknown_panel"));
    CHECK(hasCode(issues, "seam.duplicate_cell"));
    (void)badSeams;
}

static void testWallCalibration() {
    std::vector<PanelMeasurement> panels;
    for (int i = 0; i < 6; ++i) panels.push_back(panel("P" + std::to_string(i), 1000));
    panels[5] = panel("P5", 600); // tired panel
    CalTarget target;
    target.luminanceNits = 900;
    const auto wall = calibrateWall(panels, target);
    CHECK(wall.ok());
    CHECK(wall.corrections.size() == 6);
    CHECK(wall.commonAchievableNits < 650); // dim panel sets the common target
    CHECK(wall.targetUsed.luminanceNits <= wall.commonAchievableNits + 1e-9);
    for (const auto& c : wall.corrections) {
        CHECK(c.reachable);
        CHECK_NEAR(c.predictedNits, wall.targetUsed.luminanceNits, 1.0);
    }
    CHECK(wall.find("P5") != nullptr);
    CHECK(wall.find("nope") == nullptr);

    WallCalOptions opt;
    opt.rejectOutliers = true;
    opt.headroomPct = 10;
    const auto rejected = calibrateWall(panels, target, opt);
    CHECK(rejected.outlierIds.size() == 1 && rejected.outlierIds[0] == "P5");
    CHECK(rejected.commonAchievableNits > 800); // wall no longer held back
    CHECK_NEAR(rejected.targetUsed.luminanceNits,
               rejected.commonAchievableNits * 0.9, 1e-6);
    CHECK(!rejected.find("P5")->reachable); // outlier runs below target
    CHECK(hasCode(rejected.issues, "wall.luminance_outlier"));

    CHECK(hasCode(calibrateWall({}, target).issues, "wall.empty"));
    const auto suggestion = suggestTarget(panels);
    CHECK(suggestion.confidence > 0.5);
    CHECK(suggestion.target.luminanceNits > 0);
    CHECK(!explainWallCalibration(rejected).empty());
    CHECK(wallCalibrationToCsv(wall).find("panel,gain_r") == 0);
    CHECK(wallCalibrationToJson(wall).find("\"panels\"") != std::string::npos);
    CHECK(wallCalibrationReport(wall).find("demo mode") != std::string::npos);
}

static void testAgingGammaSessionCsv() {
    CHECK_NEAR(predictLuminance(1000, 50000, 50000), 500, 1e-6);
    CHECK(predictLuminance(1000, -1, 50000) == 0);
    CHECK_NEAR(hoursToFraction(0.5, 50000), 50000, 1.0);
    CHECK(hoursToFraction(0.7, 50000) > 20000 && hoursToFraction(0.7, 50000) < 30000);
    CHECK(hoursToFraction(1.5, 50000) == -1);
    CHECK_NEAR(temperatureDerateFactor(25), 1.0, 1e-9);
    CHECK_NEAR(temperatureDerateFactor(45), 0.94, 1e-9);
    auto m = panel("T1");
    CHECK(effectiveLuminance(m, 45) < effectiveLuminance(m, 25));

    const auto lut = makeGammaLut(256, 2.2, 2.2);
    CHECK(lut.size() == 256);
    CHECK_NEAR(lut[0], 0, 1e-9);
    CHECK_NEAR(lut[255], 1.0, 1e-9);
    CHECK_NEAR(lut[128], 128.0 / 255.0, 0.01);
    CHECK(lutIsMonotonic(lut));
    const auto lift = makeGammaLut(1024, 2.6, 2.2, 0.02);
    CHECK(lutIsMonotonic(lift));
    CHECK_NEAR(lift[0], 0.02, 1e-9);
    CHECK(makeGammaLut(1, 2.2, 2.2).empty());
    CHECK(makeGammaLut(256, 0, 2.2).empty());
    CHECK(applyLut8(lut, 1.0, 255) == 255);
    CHECK(applyLut8(lut, 0.5, 255) == 128);
    CHECK(applyLut8({}, 1.0, 77) == 77);

    CalSession session;
    session.id = "S1";
    session.createdUnix = 1000000;
    session.panels = {panel("A"), panel("B")};
    session.panels[0].ageHours = 1000;
    CHECK(!recalibrationDue(session, 1000000 + 86400, 30));
    CHECK(recalibrationDue(session, 1000000 + 31 * 86400, 30));
    CHECK(recalibrationDue(session, 1000000, 30, {3500, 0}, 2000));

    // CSV round-trip + bad rows reported, good rows kept.
    const std::string csv = measurementsToCsv({panel("A"), panel("B", 900, "B,2")});
    IssueList issues;
    const auto parsed = parseMeasurementsCsv(csv, issues);
    CHECK(issues.empty());
    CHECK(parsed.size() == 2);
    if (parsed.size() == 2) {
        CHECK(parsed[1].batch == "B,2"); // quoted field survives
        CHECK_NEAR(parsed[1].measuredWhiteNits, 900, 1e-6);
    }
    const auto bad = parseMeasurementsCsv(
        "id,serial,batch,r_x,r_y,g_x,g_y,b_x,b_y,lum_r,lum_g,lum_b,white_x,white_y,"
        "white_nits,gamma,temp_c,age_hours,dead_pixels,total_pixels\n"
        "X,s,b,0.68,0.32,0.28,0.68,0.15,0.06,212,715,73,0.3127,0.329,1000,2.2,25,0,0,16384\n"
        "Y,s,b,oops,0.32,0.28,0.68,0.15,0.06,212,715,73,0.3127,0.329,1000,2.2,25,0,0,16384\n"
        "Z,too,few\n",
        issues);
    CHECK(bad.size() == 1 && bad[0].id == "X");
    CHECK(hasCode(issues, "csv.number_parse"));
    CHECK(hasCode(issues, "csv.column_count"));
    issues.clear();
    CHECK(parseMeasurementsCsv("no header\n", issues).empty());
    CHECK(hasCode(issues, "csv.header_missing"));
}

// ---------------------------------------------------------- processor config
static ProcessorConfig goodConfig() {
    ProcessorConfig cfg;
    cfg.id = "proc1";
    cfg.name = "Main wall processor";
    cfg.canvasWidth = 1024;
    cfg.canvasHeight = 512;
    ProcessorInput in;
    in.id = "in1";
    in.mode = VideoMode{1920, 1080, 60, 8, Chroma::C444, HdrMode::Sdr};
    cfg.inputs = {in};
    ProcessorLayer layer;
    layer.id = "L1";
    layer.inputId = "in1";
    layer.srcRect = {0, 0, 1024, 512};
    layer.dstRect = {0, 0, 1024, 512};
    layer.scale = LayerScale::OneToOne;
    cfg.layers = {layer};
    for (int i = 0; i < 8; ++i)
        cfg.panels.push_back(PanelLoad{"P" + std::to_string(i), 256, 256});
    OutputPort main;
    main.id = "port1";
    main.maxPanels = 16;
    OutputPort backup;
    backup.id = "port1b";
    backup.redundantOf = "port1";
    backup.cableLengthM = 25;
    cfg.ports = {main, backup};
    PortAssignment a;
    a.portId = "port1";
    for (int i = 0; i < 8; ++i) a.panelIds.push_back("P" + std::to_string(i));
    cfg.assignments = {a};
    return cfg;
}

static void testNegotiation() {
    CHECK_NEAR(bitsPerPixel(8, Chroma::C444), 24, 1e-9);
    CHECK_NEAR(bitsPerPixel(10, Chroma::C422), 20, 1e-9);
    CHECK_NEAR(bitsPerPixel(10, Chroma::C420), 15, 1e-9);
    CHECK(bitsPerPixel(0, Chroma::C444) == 0);
    const VideoMode uhd{3840, 2160, 60, 10, Chroma::C444, HdrMode::Pq};
    CHECK_NEAR(modeBandwidthGbps(uhd, 0), 3840.0 * 2160 * 60 * 30 / 1e9, 1e-6);
    CHECK(modeBandwidthGbps(VideoMode{0, 0, 60, 8, Chroma::C444, HdrMode::Sdr}) == 0);
    CHECK(hasCode(validateVideoMode(VideoMode{1920, 1080, 60, 9, Chroma::C444, HdrMode::Sdr}),
                  "mode.bit_depth_invalid"));

    InputCaps caps;
    caps.kinds = {InputKind::Hdmi};
    const auto fits = negotiateMode(uhd, InputKind::Hdmi, caps);
    CHECK(fits.ok && fits.downgrades.empty());

    caps.linkGbps = 10.0; // forces chroma 444 -> 422 -> 420
    const auto squeezed = negotiateMode(uhd, InputKind::Hdmi, caps);
    CHECK(squeezed.ok);
    CHECK(squeezed.mode.chroma == Chroma::C420);
    CHECK(squeezed.downgrades.size() == 2);
    CHECK(modeBandwidthGbps(squeezed.mode) <= 10.0);

    caps = InputCaps{};
    caps.kinds = {InputKind::Hdmi};
    caps.hdrSupported = false;
    caps.maxFps = 30;
    const auto capped = negotiateMode(uhd, InputKind::Hdmi, caps);
    CHECK(capped.ok && capped.mode.hdr == HdrMode::Sdr && capped.mode.fps == 30);

    CHECK(!negotiateMode(uhd, InputKind::Sdi, caps).ok);
    caps.maxWidth = 1920;
    CHECK(hasCode(negotiateMode(uhd, InputKind::Hdmi, caps).issues,
                  "negotiate.resolution_too_large"));
    caps = InputCaps{};
    caps.kinds = {InputKind::Hdmi};
    caps.linkGbps = 0.1; // impossible
    CHECK(!negotiateMode(uhd, InputKind::Hdmi, caps).ok);
}

static void testProcessorValidation() {
    const auto cfg = goodConfig();
    const auto v = validateProcessorConfig(cfg);
    CHECK(v.ok());
    CHECK(v.assignedPanels == 8);
    CHECK(v.unassignedPanelIds.empty());
    CHECK(v.singlePointOfFailurePorts.empty()); // port1 has a backup
    const PortLoad* load = v.loadFor("port1");
    CHECK(load != nullptr);
    CHECK(load->panels == 8);
    CHECK(load->utilization > 0.7 && load->utilization < 0.9);
    CHECK(v.loadFor("port1b")->isBackup);
    CHECK(maxPanelsPerPort(cfg, cfg.ports[0], cfg.panels[0]) == 8);
    CHECK(maxGrayscaleBits(20, 60, 16) == 14);
    CHECK(maxGrayscaleBits(20, 120, 16) == 13);
    CHECK(maxGrayscaleBits(0, 60, 16) == 0);

    // Break it several ways at once; every problem is reported, none crashes.
    auto broken = goodConfig();
    broken.grayscaleBits = 16;                    // over PWM budget
    broken.ports[0].cableLengthM = 150;           // too long for 1G
    broken.ports[1].link = LinkKind::Ethernet1G;
    broken.assignments[0].panelIds.push_back("P0");   // assigned twice
    broken.assignments[0].panelIds.push_back("ZZ");   // unknown panel
    broken.layers[0].dstRect = {0, 0, 2048, 512};     // outside canvas
    broken.layers[0].scale = LayerScale::Stretch;
    broken.testPattern = TestPattern::Grid;
    const auto bv = validateProcessorConfig(broken);
    CHECK(!bv.ok());
    CHECK(hasCode(bv.issues, "config.grayscale_budget"));
    CHECK(hasCode(bv.issues, "port.cable_too_long"));
    CHECK(hasCode(bv.issues, "assignment.panel_twice"));
    CHECK(hasCode(bv.issues, "assignment.unknown_panel"));
    CHECK(hasCode(bv.issues, "layer.dst_outside_canvas"));
    CHECK(hasCode(bv.issues, "config.test_pattern_active"));

    // Overloaded port + unassigned panel + no backup.
    auto overloaded = goodConfig();
    overloaded.ports.erase(overloaded.ports.begin() + 1);
    for (int i = 8; i < 11; ++i) { // 11 panels on 1G: ~112% of link capacity
        overloaded.panels.push_back(PanelLoad{"P" + std::to_string(i), 256, 256});
        overloaded.assignments[0].panelIds.push_back("P" + std::to_string(i));
    }
    overloaded.panels.push_back(PanelLoad{"P11", 256, 256}); // unassigned
    const auto ov = validateProcessorConfig(overloaded);
    CHECK(hasCode(ov.issues, "port.bandwidth_exceeded"));
    CHECK(ov.unassignedPanelIds.size() == 1);
    CHECK(ov.singlePointOfFailurePorts.size() == 1);
    CHECK(!explainProcessorConfig(overloaded, ov).empty());

    // Undersized backup.
    auto weakBackup = goodConfig();
    weakBackup.ports[0].link = LinkKind::Ethernet10G;
    weakBackup.refreshHz = 240; // primary load grows beyond 1G backup
    weakBackup.grayscaleBits = 12;
    const auto wv = validateProcessorConfig(weakBackup);
    CHECK(hasCode(wv.issues, "port.backup_undersized"));

    // Layer aspect distortion only for stretch/1:1.
    ProcessorLayer stretch;
    stretch.srcRect = {0, 0, 1920, 1080};
    stretch.dstRect = {0, 0, 1024, 512};
    stretch.scale = LayerScale::Stretch;
    CHECK(layerAspectDistortionPct(stretch) > 10);
    stretch.scale = LayerScale::Fit;
    CHECK(layerAspectDistortionPct(stretch) == 0);
}

static void testLatencyFlickerPresets() {
    const auto cfg = goodConfig();
    const auto lat = estimateLatency(cfg);
    CHECK_NEAR(lat.inputMs, 1000.0 / 60, 1e-6);
    CHECK_NEAR(lat.outputMs, 1000.0 / 60, 1e-6);
    CHECK(lat.totalMs > lat.inputMs + lat.outputMs);
    auto low = cfg;
    low.lowLatency = true;
    low.sync = SyncMode::FreeRun;
    CHECK(estimateLatency(low).totalMs < lat.totalMs);
    auto hdr = cfg;
    hdr.hdrEnabled = true;
    CHECK(estimateLatency(hdr).processingMs > lat.processingMs);

    CHECK(cameraFlickerRisk(3000, 25).risk == FlickerRisk::Low);
    CHECK(cameraFlickerRisk(60, 25).risk == FlickerRisk::High);
    CHECK(cameraFlickerRisk(50, 25, 45).risk == FlickerRisk::Medium); // short shutter
    CHECK_NEAR(suggestRefreshForCamera(25, 60, 240), 75, 1e-9);
    CHECK(suggestRefreshForCamera(25, 60, 70) == 0);
    CHECK(cameraFlickerRisk(0, 25).risk == FlickerRisk::High);

    PresetBank bank;
    const auto sum = bank.store("show", cfg);
    CHECK(sum == configChecksum(cfg));
    CHECK(bank.verify("show"));
    ProcessorConfig recalled;
    CHECK(bank.recall("show", recalled));
    CHECK(diffConfigs(cfg, recalled).empty());
    recalled.brightnessPct = 50;
    recalled.refreshHz = 120;
    const auto diff = diffConfigs(cfg, recalled);
    CHECK(diff.size() == 2);
    bank.store("show", recalled); // overwrite
    CHECK(bank.size() == 1);
    CHECK(bank.names().size() == 1);
    CHECK(bank.erase("show"));
    CHECK(!bank.recall("show", recalled));
    CHECK(serializeConfig(cfg).find("lumen-led3-processor v1") == 0);

    const auto v = validateProcessorConfig(cfg);
    CHECK(processorConfigToJson(cfg, v).find("\"checksum\"") != std::string::npos);
    CHECK(portLoadsToCsv(v).find("port,panels") == 0);
    CHECK(processorConfigReport(cfg, v).find("Latency estimate") != std::string::npos);
}

// ----------------------------------------------------------- content mapping
static void testWallGeometry() {
    WallSpec wall;
    wall.cols = 4; wall.rows = 2;
    wall.gapXMm = wall.panelWidthMm / 128.0; // exactly 1 px at 128px panels
    wall.gapYMm = wall.panelHeightMm / 128.0;
    const auto tiles = makeGridTiles(4, 2, 128, 128);
    CHECK(tiles.size() == 8);
    const auto geo = computeWallGeometry(wall, tiles);
    CHECK(geo.ok());
    CHECK(geo.canvasWidth == 4 * 128 + 3);
    CHECK(geo.canvasHeight == 2 * 128 + 1);
    CHECK(geo.gapXPx == 1 && geo.gapYPx == 1);
    CHECK_NEAR(geo.pixelPitchMm, 500.0 / 128, 1e-6);
    CHECK(geo.coveragePct < 100.0); // gaps are uncovered canvas

    wall.bezelCompensation = false;
    const auto tight = computeWallGeometry(wall, tiles);
    CHECK(tight.canvasWidth == 512 && tight.gapXPx == 0);
    CHECK_NEAR(tight.coveragePct, 100.0, 1e-9);

    // Missing panel (hole) + incomplete grid + duplicates.
    auto holed = tiles;
    holed[3].present = false;
    wall.bezelCompensation = true;
    const auto holeGeo = computeWallGeometry(wall, holed);
    CHECK(holeGeo.missingPanels == 1);
    CHECK(holeGeo.presentPanels == 7);
    auto incomplete = tiles;
    incomplete.pop_back();
    CHECK(hasCode(computeWallGeometry(wall, incomplete).issues, "wall.grid_incomplete"));
    auto dup = tiles;
    dup[1].id = dup[0].id;
    CHECK(hasCode(computeWallGeometry(wall, dup).issues, "tile.duplicate_id"));
}

static void testPlacement() {
    const ContentSpec hd{1920, 1080, "hd"};
    const auto fit = computePlacement(hd, 1024, 1024, FitMode::Fit);
    CHECK(fit.ok());
    CHECK_NEAR(fit.scaleX, 1024.0 / 1920, 1e-9);
    CHECK(fit.letterboxPct > 40);
    CHECK_NEAR(fit.croppedPct, 0, 1e-9);
    CHECK_NEAR(fit.distortionPct, 0, 1e-9);
    const auto fill = computePlacement(hd, 1024, 1024, FitMode::Fill);
    CHECK_NEAR(fill.letterboxPct, 0, 1e-9);
    CHECK(fill.croppedPct > 40);
    const auto stretch = computePlacement(hd, 1024, 1024, FitMode::Stretch);
    CHECK(stretch.distortionPct > 40);
    CHECK(hasCode(stretch.issues, "placement.distortion"));
    const auto one = computePlacement(hd, 1920, 1080, FitMode::OneToOne);
    CHECK_NEAR(one.scaleX, 1, 1e-9);
    CHECK_NEAR(one.letterboxPct, 0, 1e-9);
    // Alignment moves the letterbox.
    const auto top = computePlacement(hd, 1024, 1024, FitMode::Fit, 0.5, 0.0);
    CHECK_NEAR(top.offsetY, 0, 1e-9);
    const auto bottom = computePlacement(hd, 1024, 1024, FitMode::Fit, 0.5, 1.0);
    CHECK(bottom.offsetY > top.offsetY);
    // Round-trip transform.
    const auto [cx, cy] = fit.toCanvas(960, 540);
    const auto [sx, sy] = fit.toContent(cx, cy);
    CHECK_NEAR(sx, 960, 1e-6);
    CHECK_NEAR(sy, 540, 1e-6);
    CHECK(!computePlacement(ContentSpec{0, 0, ""}, 100, 100, FitMode::Fit).ok());
}

static void testMappingLookup() {
    WallSpec wall;
    wall.cols = 2; wall.rows = 1;
    wall.gapXMm = wall.panelWidthMm / 128.0; // 1px gap
    auto tiles = makeGridTiles(2, 1, 128, 128);
    const ContentSpec content{257, 128, "exact"}; // canvas is 257x128
    const auto m = buildMapping(wall, tiles, content, FitMode::OneToOne);
    CHECK(m.ok());
    CHECK(m.panels.size() == 2);
    CHECK(m.panels[1].dstRect.x == 129);
    CHECK_NEAR(m.panels[1].srcRect.x, 129, 1e-9);
    const auto hit = mapCanvasPoint(m, 130, 10);
    CHECK(hit.has_value());
    CHECK(hit->panelId == tiles[1].id);
    CHECK(hit->localX == 1 && hit->localY == 10);
    CHECK(hit->inContent);
    CHECK(!mapCanvasPoint(m, 128, 10).has_value()); // the gap column
    CHECK(!mapCanvasPoint(m, 9999, 10).has_value());
    const auto back = mapContentPoint(m, 130.5, 10.5);
    CHECK(back.panel.has_value() && back.panel->panelId == tiles[1].id);

    // Rotation: 100x50 panel rotated 90 -> 50x100 footprint, native lookup.
    WallSpec rotWall;
    rotWall.cols = 1; rotWall.rows = 1;
    rotWall.panelWidthMm = 500; rotWall.panelHeightMm = 250;
    PanelTile tile;
    tile.id = "R1"; tile.widthPx = 100; tile.heightPx = 50;
    tile.rotation = Rotation::Deg90;
    const auto rm = buildMapping(rotWall, {tile}, ContentSpec{50, 100, "c"},
                                 FitMode::OneToOne);
    CHECK(rm.geometry.canvasWidth == 50 && rm.geometry.canvasHeight == 100);
    const auto rHit = mapCanvasPoint(rm, 0, 0);
    CHECK(rHit && rHit->localX == 0 && rHit->localY == 49);
    const auto rHit2 = mapCanvasPoint(rm, 49, 99);
    CHECK(rHit2 && rHit2->localX == 99 && rHit2->localY == 0);
    // Flip.
    tile.rotation = Rotation::Deg0;
    tile.flipH = true;
    const auto fm = buildMapping(rotWall, {tile}, ContentSpec{100, 50, "c"},
                                 FitMode::OneToOne);
    const auto fHit = mapCanvasPoint(fm, 0, 0);
    CHECK(fHit && fHit->localX == 99 && fHit->localY == 0);

    // Dark panel warning: content only covers the left half.
    const auto dark = buildMapping(wall, tiles, ContentSpec{128, 128, "half"},
                                   FitMode::OneToOne, 0.0, 0.5);
    CHECK(hasCode(dark.issues, "mapping.panel_dark"));
    CHECK(mappingToCsv(m).find("panel,row,col") == 0);
    CHECK(mappingToJson(m).find("\"panels\"") != std::string::npos);
    CHECK(mappingReport(m).find("demo mode") != std::string::npos);
    CHECK(!explainMapping(dark).empty());
}

static void testZonesSpanCurveViewingPatterns() {
    std::vector<Zone> zones = {Zone{"z1", "a", RectI{0, 0, 512, 512}, FitMode::Fit, 0, true},
                               Zone{"z2", "b", RectI{512, 0, 512, 512}, FitMode::Fit, 0, true}};
    double uncovered = -1;
    CHECK(validateZones(zones, 1024, 512, &uncovered).empty());
    CHECK_NEAR(uncovered, 0, 1e-9);
    zones.push_back(Zone{"z3", "c", RectI{900, 0, 512, 512}, FitMode::Fit, 0, true});
    const auto zIssues = validateZones(zones, 1024, 512, &uncovered);
    CHECK(hasCode(zIssues, "zone.outside_canvas"));
    CHECK(hasCode(zIssues, "zone.overlap_same_z"));

    IssueList issues;
    const auto slices = spanContentAcrossWalls(ContentSpec{2100, 1080, "wide"},
                                               {{1000, 1080}, {1000, 1080}}, 100, &issues);
    CHECK(issues.empty());
    CHECK(slices.size() == 2);
    CHECK_NEAR(slices[0].srcRect.w, 1000, 1e-9);
    CHECK_NEAR(slices[1].srcRect.x, 1100, 1e-9); // 100px hidden between walls
    CHECK(spanContentAcrossWalls(ContentSpec{100, 100, ""}, {{10, 10}, {10, 10}}, 500,
                                 &issues).empty());
    CHECK(hasCode(issues, "span.gap_too_large"));

    WallSpec curved;
    curved.cols = 10; curved.rows = 2;
    curved.curveRadiusM = 5.0;
    const auto curve = curveGeometry(curved);
    CHECK(curve.curved);
    CHECK_NEAR(curve.arcWidthM, 5.0, 1e-9);
    CHECK(curve.chordWidthM < curve.arcWidthM);
    CHECK(curve.sagittaM > 0);
    CHECK(curve.distortionFactor > 1.0);
    CHECK(!curveGeometry(WallSpec{}).curved);

    const double pitch = 3.9;
    CHECK(minViewingDistanceM(pitch) > 10 && minViewingDistanceM(pitch) < 16);
    CHECK(optimalViewingDistanceM(pitch) < minViewingDistanceM(pitch));
    CHECK(pixelsPerDegree(pitch, minViewingDistanceM(pitch)) > 55);
    const auto rec = recommendedContentRes(1920, 1080, pitch, 30.0);
    CHECK(rec.first < 1920); // far away: feeding full res is wasted
    const auto recNear = recommendedContentRes(1920, 1080, pitch, 2.0);
    CHECK(recNear.first == 1920);

    CHECK(patternColorAt(PatternKind::White, 0, 0, 100, 100) == Rgb8({255, 255, 255}));
    CHECK(patternColorAt(PatternKind::Primaries, 0, 0, 100, 100) == Rgb8({255, 0, 0}));
    CHECK(patternColorAt(PatternKind::Primaries, 99, 0, 100, 100) == Rgb8({255, 255, 255}));
    CHECK(patternColorAt(PatternKind::GraySteps, 0, 0, 100, 100).r == 0);
    CHECK(patternColorAt(PatternKind::GraySteps, 99, 0, 100, 100).r == 255);
    CHECK(patternColorAt(PatternKind::Grid, 0, 5, 200, 200).r == 255);
    CHECK(patternColorAt(PatternKind::Checker, 0, 0, 200, 200).r == 0);
    CHECK(patternColorAt(PatternKind::Checker, 32, 0, 200, 200).r == 255);
    CHECK(!(patternColorAt(PatternKind::PanelId, 0, 0, 10, 10, 1) ==
            patternColorAt(PatternKind::PanelId, 0, 0, 10, 10, 2)));
    CHECK(patternColorAt(PatternKind::White, -1, 0, 100, 100) == Rgb8({0, 0, 0}));
    CHECK(commissioningPatternPlan().size() >= 6);

    const auto exact = suggestFitMode(ContentSpec{1024, 512, ""}, 1024, 512);
    CHECK(exact.fit == FitMode::OneToOne && exact.confidence > 0.9);
    const auto wide = suggestFitMode(ContentSpec{3840, 1080, ""}, 1024, 1024);
    CHECK(wide.fit == FitMode::Fit);
}

int main() {
    testColourBasics();
    testCorrection();
    testUniformityAndSeams();
    testWallCalibration();
    testAgingGammaSessionCsv();
    testNegotiation();
    testProcessorValidation();
    testLatencyFlickerPresets();
    testWallGeometry();
    testPlacement();
    testMappingLookup();
    testZonesSpanCurveViewingPatterns();
    std::cout << "led3 tests: " << g_checks << " checks, " << g_failures << " failures\n";
    return g_failures == 0 ? 0 : 1;
}

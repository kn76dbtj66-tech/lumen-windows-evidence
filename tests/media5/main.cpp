// LUMEN media5 tests: tiny self-contained harness (no gtest dependency).
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/ledvideo/*.cpp
//        src/media5/*.cpp tests/media5/main.cpp -o /tmp/media5_tests
#include "lumen/media5/media5.hpp"
#include <cmath>
#include <iostream>

using namespace lumen::media5;
static int g_checks = 0, g_failures = 0;
#define CHECK(...) do { ++g_checks; if (!(__VA_ARGS__)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #__VA_ARGS__ "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static void testDmx() {
    auto compact = compactPersonality();
    auto standard = standardPersonality();
    auto extended = extendedPersonality();
    CHECK(compact.footprint() == 8);
    CHECK(standard.footprint() == 20);
    CHECK(extended.footprint() == 28);
    for (auto& p : builtinPersonalities()) CHECK(p.validate().empty());
    CHECK(personalityByName("standard").has_value());
    CHECK(!personalityByName("nope").has_value());
    CHECK(compact.fitsAt(505));
    CHECK(!compact.fitsAt(506));
    CHECK(!compact.fitsAt(0));
    CHECK(isDiscrete(ParamKind::ClipIndex));
    CHECK(!isDiscrete(ParamKind::Opacity));
    CHECK(isBipolar(ParamKind::PosX));
    CHECK(paramKindFromString("clip_bank") == ParamKind::ClipBank);
    CHECK(!paramKindFromString("bogus").has_value());
    for (auto& p : builtinPersonalities())
        for (auto& d : p.params)
            CHECK(paramKindFromString(toString(d.kind)) == d.kind);

    // Speed curve: deadband, extremes, inverse.
    CHECK_NEAR(speedFromNorm(0.5), 0, 1e-9);
    CHECK_NEAR(speedFromNorm(0), -4, 1e-9);
    CHECK_NEAR(speedFromNorm(1), 4, 1e-9);
    CHECK(speedFromNorm(0.25) < 0 && speedFromNorm(0.75) > 0);
    for (double s : {-4.0, -1.5, -0.1, 0.0, 0.5, 1.0, 4.0})
        CHECK_NEAR(speedFromNorm(normFromSpeed(s)), s, 1e-9);

    // Encode -> decode roundtrip (standard, base 101).
    LayerState want;
    want.master = 0.8; want.opacity = 0.6; want.clipBank = 3; want.clipIndex = 17;
    want.playMode = 2; want.loopMode = 1; want.speed = 1.5; want.position01 = 0.25;
    want.transitionSec = 2.5; want.red = 0.2; want.green = 0.4; want.blue = 0.9;
    want.scaleX = 2; want.scaleY = 0.5; want.effect = 7; want.strobeHz = 5;
    std::vector<std::uint8_t> uni(512, 0);
    CHECK(encodeDmx(standard, want, 101, uni));
    auto dec = decodeDmx(standard, uni, 101);
    CHECK(dec.ok);
    CHECK_NEAR(dec.state.master, 0.8, 0.01);
    CHECK_NEAR(dec.state.opacity, 0.6, 0.01);
    CHECK(dec.state.clipBank == 3 && dec.state.clipIndex == 17);
    CHECK(dec.state.playMode == 2 && dec.state.loopMode == 1);
    CHECK_NEAR(dec.state.speed, 1.5, 0.01);       // 16-bit
    CHECK_NEAR(dec.state.position01, 0.25, 0.001);
    CHECK_NEAR(dec.state.transitionSec, 2.5, 0.05);
    CHECK_NEAR(dec.state.blue, 0.9, 0.01);
    CHECK_NEAR(dec.state.scaleX, 2, 0.02);
    CHECK(dec.state.effect == 7);
    CHECK_NEAR(dec.state.strobeHz, 5, 0.1);
    CHECK(!dec.state.blackout);
    CHECK_NEAR(dec.state.effectiveOpacity(), 0.48, 0.02);
    // Bytes outside footprint untouched.
    CHECK(uni[99] == 0 && uni[101 + 20] == 0);
    // Wrong base / short frame / invalid personality.
    CHECK(!decodeDmx(standard, uni, 500).ok);
    CHECK(!decodeDmx(standard, std::vector<std::uint8_t>(10, 0), 1).ok);
    Personality bad = compact;
    bad.params.push_back(bad.params.front());  // duplicate kind + overlap
    CHECK(!bad.validate().empty());
    CHECK(!decodeDmx(bad, uni, 1).ok);
    std::vector<std::uint8_t> uni2(512, 0xAB);
    CHECK(!encodeDmx(standard, want, 500, uni2));
    CHECK(uni2[0] == 0xAB);
    // Discrete extremes roundtrip.
    LayerState extremes; extremes.clipIndex = 63; extremes.clipBank = 15;
    extremes.blackout = true; extremes.freeze = true;
    CHECK(encodeDmx(standard, extremes, 1, uni));
    auto dec2 = decodeDmx(standard, uni, 1);
    CHECK(dec2.state.clipIndex == 63 && dec2.state.clipBank == 15);
    CHECK(dec2.state.blackout && dec2.state.freeze);
    CHECK_NEAR(dec2.state.effectiveOpacity(), 0, 1e-9);
    // Extended bipolar params.
    LayerState ext; ext.posX = -0.5; ext.posY = 0.25; ext.rotationDeg = 90;
    ext.effectParam1 = 0.3;
    CHECK(encodeDmx(extended, ext, 1, uni));
    auto dec3 = decodeDmx(extended, uni, 1);
    CHECK_NEAR(dec3.state.posX, -0.5, 0.001);
    CHECK_NEAR(dec3.state.rotationDeg, 90, 0.1);
    CHECK_NEAR(dec3.state.effectParam1, 0.3, 0.01);

    // Smoothing: continuous fades, discrete snaps, rate<=0 snaps all.
    LayerState cur, tgt;
    tgt.opacity = 0; tgt.clipIndex = 9; tgt.blackout = true;
    auto mid = smoothToward(cur, tgt, 0.1, 4.0);  // 0.4 full-scale step
    CHECK_NEAR(mid.opacity, 0.6, 1e-9);
    CHECK(mid.clipIndex == 9 && mid.blackout);
    CHECK_NEAR(smoothToward(cur, tgt, 0.1, 0).opacity, 0, 1e-9);
    CHECK_NEAR(smoothToward(cur, tgt, 0, 4.0).opacity, 1, 1e-9);
    CHECK(changedParams(cur, cur).empty());
    CHECK(changedParams(cur, tgt).size() == 3);

    // Controller: events on clip change, invalid frame keeps state.
    DmxController ctl(standard, 1);
    ctl.setFadeRate(0);  // snap
    LayerState a; a.clipIndex = 1;
    std::vector<std::uint8_t> u(512, 0);
    CHECK(encodeDmx(standard, a, 1, u));
    CHECK(ctl.tick(u, 0.02).empty());          // first frame: no edges
    CHECK(ctl.state().clipIndex == 1);
    a.clipIndex = 2; a.blackout = true;
    CHECK(encodeDmx(standard, a, 1, u));
    auto events = ctl.tick(u, 0.02);
    CHECK(events.size() == 2);
    CHECK(ctl.state().blackout);
    CHECK(!ctl.lastChanged().empty());
    auto ev2 = ctl.tick(std::vector<std::uint8_t>(4, 0), 0.02);
    CHECK(ev2.empty() && !ctl.lastError().empty());
    CHECK(ctl.state().clipIndex == 2);         // kept
    ctl.reset();
    CHECK(ctl.state().clipIndex == 0 && ctl.lastError().empty());

    // Serialization roundtrip + rejection.
    auto parsed = parsePersonality(serializePersonality(extended));
    CHECK(parsed.has_value() && parsed->footprint() == 28);
    CHECK(parsed->params.size() == extended.params.size());
    CHECK(!parsePersonality("param bogus 1 8 0 1 0\n").has_value());
    CHECK(!parsePersonality("").has_value());

    // Suggestion.
    auto s1 = suggestPersonality(4, true, false);
    CHECK(s1.personality.name == "extended" && s1.layersPerUniverse == 512 / 28);
    auto s2 = suggestPersonality(40, false, false);
    CHECK(s2.personality.name == "compact" && s2.layersPerUniverse == 64);
    auto s3 = suggestPersonality(12, false, true);
    CHECK(s3.personality.name == "standard");
    CHECK(suggestPersonality(0, false, false).confidence < 0.5);
}

static void testInputs() {
    VideoFormat f;  // 1920x1080p50 8-bit 4:2:2
    CHECK(f.validate().empty());
    CHECK(f.name() == "1920x1080p50");
    // 1920*1080*50 * 2 samples * 8 bit = 1658.88 Mbps
    CHECK_NEAR(f.bandwidthMbps(), 1658.88, 0.01);
    CHECK_NEAR(f.bandwidthMbps(10), 165.888, 0.01);
    CHECK(f.bandwidthMbps(0) == 0);
    VideoFormat bad = f; bad.bitDepth = 9;
    CHECK(!bad.validate().empty());
    bad = f; bad.hdr = true;  // 8-bit HDR
    CHECK(!bad.validate().empty());
    bad = f; bad.chroma = "4:1:1";
    CHECK(!bad.validate().empty() && bad.bandwidthMbps() == 0);
    auto parsed = parseFormatName("1280x720i25");
    CHECK(parsed && parsed->interlaced && parsed->width == 1280);
    CHECK(!parseFormatName("banana").has_value());
    CHECK(!parseFormatName("1920x1080x50").has_value());
    CHECK(standardFormats().size() >= 10);

    SinkCaps sink; sink.maxWidth = 1920; sink.maxHeight = 1080; sink.maxFps = 50;
    auto neg = negotiateFormat(standardFormats(), sink);
    CHECK(neg && neg->width == 1920 && neg->fps == 50 && !neg->interlaced);
    SinkCaps tiny; tiny.maxWidth = 640; tiny.maxHeight = 480;
    CHECK(!negotiateFormat(standardFormats(), tiny).has_value());
    SinkCaps bw; bw.maxBandwidthMbps = 1000;  // excludes 1080p50 4:2:2
    auto neg2 = negotiateFormat(standardFormats(), bw);
    CHECK(neg2 && neg2->bandwidthMbps() <= 1000);
    CHECK(formatFitsSink(f, SinkCaps{}));
    SinkCaps noHdr; noHdr.hdr = false;
    VideoFormat hdr = f; hdr.hdr = true; hdr.bitDepth = 10;
    CHECK(!formatFitsSink(hdr, noHdr));

    InputRegistry reg;
    InputSource s1; s1.id = "cam1"; s1.name = "Stage Left"; s1.kind = InputKind::Sdi;
    s1.priority = 1; s1.latencyMs = 40;
    InputSource s2; s2.id = "ndi1"; s2.name = "Graphics NDI"; s2.kind = InputKind::Ndi;
    s2.priority = 0; s2.latencyMs = 80;
    InputSource off = s1; off.id = "spare"; off.enabled = false; off.priority = -1;
    CHECK(reg.add(s1) && reg.add(s2) && reg.add(off));
    CHECK(!reg.add(s1));                       // duplicate
    InputSource invalid; CHECK(!reg.add(invalid));
    CHECK(reg.size() == 3);
    auto byPrio = reg.byPriority();
    CHECK(byPrio.size() == 2 && byPrio[0].id == "ndi1");
    auto reg2 = InputRegistry::parse(reg.serialize());
    CHECK(reg2 && reg2->size() == 3);
    CHECK(reg2->find("cam1")->name == "Stage Left");
    CHECK(reg2->find("ndi1")->kind == InputKind::Ndi);
    CHECK(!InputRegistry::parse("input x bogus 1920x1080p50 8 4:2:2 0 0 0 1 X\n")
               .has_value());
    CHECK(reg.remove("spare") && !reg.remove("spare"));
    for (auto k : {InputKind::Hdmi, InputKind::Sdi, InputKind::Ndi,
                   InputKind::UsbCapture, InputKind::Screen, InputKind::Camera,
                   InputKind::FileLoopback, InputKind::TestPattern})
        CHECK(inputKindFromString(toString(k)) == k);

    auto lat = latencyBudget({{"capture", 20}, {"decode", 30}, {"process", 10},
                              {"scanout", 20}}, 50, 100);
    CHECK_NEAR(lat.totalMs, 80, 1e-9);
    CHECK_NEAR(lat.totalFrames, 4, 1e-9);
    CHECK(lat.slowestStage == "decode" && lat.withinBudget);
    auto lat2 = latencyBudget({{"capture", 200}}, 50, 100);
    CHECK(!lat2.withinBudget && !lat2.warnings.empty());
    CHECK(!latencyBudget({}, 50).warnings.empty());

    // Signal monitor: ok -> frozen -> black -> loss; drops/duplicates.
    SignalMonitor mon(50);
    mon.setThresholds(1.0, 0.01, 0.5);
    CHECK(mon.healthAt(0) == SignalHealth::NoSignal);
    std::int64_t t = 1000000;
    for (int i = 0; i < 10; ++i, t += 20000)
        CHECK(mon.observe(t, i, 1000 + i, 0.5) == SignalHealth::Ok);
    CHECK_NEAR(mon.stats().measuredFps, 50, 0.1);
    // Same checksum for >1s => frozen.
    SignalHealth h = SignalHealth::Ok;
    for (int i = 10; i < 70; ++i, t += 20000) h = mon.observe(t, i, 4242, 0.5);
    CHECK(h == SignalHealth::Frozen);
    CHECK(mon.observe(t, 70, 9999, 0.0) == SignalHealth::Black);
    CHECK(mon.healthAt(t + 600000) == SignalHealth::NoSignal);
    mon.observe(t + 20000, 75, 8888, 0.5);     // seq jump: 4 dropped
    mon.observe(t + 40000, 75, 7777, 0.5);     // duplicate seq
    CHECK(mon.stats().dropped == 4);
    CHECK(mon.stats().duplicates == 1);
    mon.reset();
    CHECK(mon.stats().frames == 0);

    // Failover: initial pick, switch on loss, hold-down auto-return.
    std::vector<InputSource> srcs = {s2, s1};  // ndi1 prio0, cam1 prio1
    Failover fo(srcs);
    fo.setHoldDownMs(2000);
    std::map<std::string, SignalHealth> health{{"ndi1", SignalHealth::Ok},
                                               {"cam1", SignalHealth::Ok}};
    CHECK(fo.update(health, 0) == "ndi1");
    health["ndi1"] = SignalHealth::NoSignal;
    CHECK(fo.update(health, 1000) == "cam1");
    health["ndi1"] = SignalHealth::Ok;
    CHECK(fo.update(health, 2000) == "cam1");  // hold-down not met
    CHECK(fo.update(health, 4500) == "ndi1");  // recovered + hold-down
    CHECK(fo.log().size() == 3);
    health = {{"ndi1", SignalHealth::NoSignal}, {"cam1", SignalHealth::NoSignal}};
    CHECK(fo.update(health, 5000).empty());
    // Frozen counts as down by default; black does not.
    Failover fo2(srcs);
    CHECK(fo2.update({{"ndi1", SignalHealth::Frozen},
                      {"cam1", SignalHealth::Ok}}, 0) == "cam1");
    Failover fo3(srcs);
    CHECK(fo3.update({{"ndi1", SignalHealth::Black},
                      {"cam1", SignalHealth::Ok}}, 0) == "ndi1");
    fo3.setTreatBlackAsDown(true);
    CHECK(fo3.update({{"ndi1", SignalHealth::Black},
                      {"cam1", SignalHealth::Ok}}, 100) == "cam1");

    // Genlock math.
    CHECK_NEAR(phaseErrorUs(0, 5000, 20000), 5000, 1e-9);
    CHECK_NEAR(phaseErrorUs(0, 15000, 20000), -5000, 1e-9);
    CHECK_NEAR(phaseErrorUs(0, 20000, 20000), 0, 1e-9);
    CHECK_NEAR(phaseErrorUs(0, -3000, 20000), -3000, 1e-9);
    auto plan = planResync(0, 30, 50);         // within 50us tolerance
    CHECK(plan.locked);
    plan = planResync(0, 5000, 50, 100);       // slew 5000us at 100ppm = 50s
    CHECK(!plan.locked && plan.framesToSlip == 0);
    CHECK_NEAR(plan.secondsToLock, 50, 1e-9);
    CHECK(plan.slewPpm < 0);
    plan = planResync(0, 45000, 50);           // 2.25 frames late
    CHECK(plan.framesToSlip == 2);
    auto delays = alignmentDelaysMs({{"a", 40}, {"b", 80}, {"c", 55}});
    CHECK_NEAR(delays["a"], 40, 1e-9);
    CHECK_NEAR(delays["b"], 0, 1e-9);
    CHECK_NEAR(delays["c"], 25, 1e-9);
}

static std::vector<LumaSample> flashing(double hz, double seconds, double fps = 50,
                                        bool red = false) {
    std::vector<LumaSample> out;
    int n = int(seconds * fps);
    for (int i = 0; i <= n; ++i) {
        double t = i / fps;
        bool on = std::fmod(t * hz, 1.0) < 0.5;
        LumaSample s; s.tSec = t; s.luma01 = on ? 0.9 : 0.1;
        s.red01 = red ? (on ? 0.9 : 0.0) : 0;
        if (red) s.luma01 = 0.5;
        out.push_back(s);
    }
    return out;
}

static void testSafety() {
    auto calm = analyzeFlashes(flashing(1, 4));
    CHECK(calm.pass && calm.maxInAnySecond <= 3);
    CHECK(calm.generalFlashes >= 3);
    auto wild = analyzeFlashes(flashing(10, 2));
    CHECK(!wild.pass && wild.maxInAnySecond > 3);
    CHECK(!wild.warnings.empty());
    CHECK(wild.toText().find("FAIL") != std::string::npos);
    CHECK(wild.toText().find("not a medical") != std::string::npos);
    auto red = analyzeFlashes(flashing(10, 2, 50, true));
    CHECK(red.redFlashes > 0 && !red.pass);
    // Small-area flashes ignored when minArea set.
    auto small = flashing(10, 2);
    for (auto& s : small) s.area01 = 0.05;
    FlashThresholds th; th.minArea01 = 0.25;
    CHECK(analyzeFlashes(small, th).pass);
    // Sub-threshold wiggle is not a flash.
    std::vector<LumaSample> wiggle;
    for (int i = 0; i <= 100; ++i)
        wiggle.push_back({i / 50.0, (i % 2) ? 0.55 : 0.5, 0, 1});
    CHECK(analyzeFlashes(wiggle).generalFlashes == 0);
    // Bright-on-bright (darker state >= 0.8) does not qualify.
    std::vector<LumaSample> bright;
    for (int i = 0; i <= 100; ++i)
        bright.push_back({i / 50.0, (i % 2) ? 1.0 : 0.85, 0, 1});
    CHECK(analyzeFlashes(bright).generalFlashes == 0);
    CHECK(analyzeFlashes({}).pass);
    CHECK(!analyzeFlashes({}).warnings.empty());
    // Unsorted input handled.
    auto shuffled = flashing(10, 1);
    std::swap(shuffled.front(), shuffled.back());
    CHECK(!analyzeFlashes(shuffled).pass);

    // Frames -> samples -> analysis; limiter tames it.
    std::vector<lumen::ledvideo::Frame> frames;
    for (int i = 0; i < 100; ++i)
        frames.emplace_back(16, 16, (i % 2) ? lumen::ledvideo::Pixel{255,255,255,255}
                                            : lumen::ledvideo::Pixel{0,0,0,255});
    auto samples = samplesFromFrames(frames, 50);
    CHECK(samples.size() == 100);
    CHECK_NEAR(samples[1].luma01, 1.0, 0.01);
    CHECK_NEAR(samples[1].area01, 1.0, 0.01);
    CHECK(!analyzeFlashes(samples).pass);
    auto limited = limitFlashSequence(frames, 50, 3);
    CHECK(limited.size() == frames.size());
    auto limitedSamples = samplesFromFrames(limited, 50);
    double maxStep = 0;
    for (std::size_t i = 1; i < limitedSamples.size(); ++i)
        maxStep = std::max(maxStep, std::abs(limitedSamples[i].luma01 -
                                             limitedSamples[i - 1].luma01));
    CHECK(maxStep < 0.10);  // no qualifying transitions remain
    CHECK(analyzeFlashes(limitedSamples).pass);
    CHECK(samplesFromFrames(frames, 0).empty());
    // Single-frame limiter: identical frames pass through, big jump blended.
    auto same = limitFlashFrame(frames[0], frames[0], 0.05);
    CHECK(same.checksum() == frames[0].checksum());
    auto blended = limitFlashFrame(frames[0], frames[1], 0.05);
    CHECK(frameLumaStats(blended).mean < 0.2);

    StrobeLimiter strobe(3);
    CHECK_NEAR(strobe.effectiveHz(10), 3, 1e-9);
    CHECK(strobe.wasClamped(10) && !strobe.wasClamped(2));
    CHECK(strobe.gate(0, 0));                  // no strobe = steady
    CHECK(strobe.gate(0, 2, 0.5));
    CHECK(!strobe.gate(0.4, 2, 0.5));          // phase 0.8 = off
    CHECK(strobe.gate(0.1, 100, 0.5));         // clamped to 3Hz: phase 0.3 on
    strobe.setMaxHz(100);
    CHECK_NEAR(strobe.maxHz(), 30, 1e-9);      // hard ceiling

    auto safe = safeAreas(1920, 1080);
    CHECK(safe.title.x == 96 && safe.title.y == 54);
    CHECK(safe.graphics.x == 192);
    CHECK(safe.action.x < safe.title.x && safe.title.x < safe.graphics.x);
    CHECK(rectInsideSafe({200, 200, 400, 100}, safe.title));
    CHECK(!rectInsideSafe({0, 0, 400, 100}, safe.title));
    CHECK_NEAR(safeMarginPercent({192, 108, 100, 100}, 1920, 1080), 10, 0.01);
    CHECK(safeAreas(0, 0).title.w == 0);

    CHECK_NEAR(relativeLuminance({255,255,255,255}), 1.0, 1e-9);
    CHECK_NEAR(relativeLuminance({0,0,0,255}), 0.0, 1e-9);
    CHECK_NEAR(contrastRatio(1, 0), 21.0, 0.01);
    CHECK_NEAR(contrastRatio(0.5, 0.5), 1.0, 1e-9);
    lumen::ledvideo::Frame redFrame(8, 8, {255, 0, 0, 255});
    CHECK_NEAR(frameLumaStats(redFrame).redShare, 1.0, 1e-9);

    auto mit = suggestMitigation(wild, 10);
    CHECK(mit.size() >= 4);
    CHECK(suggestMitigation(calm, 2).size() == 1);
}

static MediaPreset samplePreset(const std::string& id, const std::string& name) {
    MediaPreset p; p.id = id; p.name = name; p.fadeSec = 2; p.energy01 = 0.8;
    p.tags = {"intro", "blue"};
    LayerSnapshot l; l.layerId = "bg"; l.assetRef = "asset:loop1"; l.opacity = 1;
    p.layers.push_back(l);
    LayerSnapshot logo; logo.layerId = "logo"; logo.assetRef = "asset:logo";
    logo.opacity = 0.8; logo.posY = -0.2;
    p.layers.push_back(logo);
    return p;
}

static void testPresets() {
    CHECK_NEAR(applyEase5(Ease5::Smooth, 0.5), 0.5, 1e-9);
    CHECK_NEAR(applyEase5(Ease5::EaseIn, 0.5), 0.25, 1e-9);
    CHECK_NEAR(applyEase5(Ease5::Hold, 0.99), 0, 1e-9);
    CHECK_NEAR(applyEase5(Ease5::Linear, 2), 1, 1e-9);
    for (auto e : {Ease5::Linear, Ease5::Smooth, Ease5::EaseIn, Ease5::EaseOut,
                   Ease5::Hold})
        CHECK(ease5FromString(toString(e)) == e);

    auto a = samplePreset("a", "Intro A");
    CHECK(a.validate().empty());
    CHECK(a.hasTag("BLUE") && !a.hasTag("red"));
    CHECK(a.layer("logo") != nullptr && a.layer("nope") == nullptr);
    MediaPreset bad = a; bad.layers.push_back(bad.layers.front());
    CHECK(!bad.validate().empty());            // duplicate layer
    LayerSnapshot wild; wild.layerId = "x"; wild.opacity = 5; wild.speed = 99;
    CHECK(!wild.validate().empty());
    CHECK_NEAR(wild.clamped().opacity, 1, 1e-9);
    CHECK_NEAR(wild.clamped().speed, 8, 1e-9);

    MediaPreset b = samplePreset("b", "Drop B");
    b.layers[0].opacity = 0.4; b.layers[0].speed = 2; b.layers[0].assetRef = "gen:plasma";
    b.layers.erase(b.layers.begin() + 1);      // logo removed
    LayerSnapshot strobeL; strobeL.layerId = "strobe"; strobeL.opacity = 0.9;
    b.layers.push_back(strobeL);
    auto mid = morphPresets(a, b, 0.5, Ease5::Linear);
    CHECK(mid.id == "b");
    CHECK_NEAR(mid.layer("bg")->opacity, 0.7, 1e-9);
    CHECK_NEAR(mid.layer("bg")->speed, 1.5, 1e-9);
    CHECK(mid.layer("bg")->assetRef == "gen:plasma");  // discrete at t>=0.5
    CHECK_NEAR(mid.layer("logo")->opacity, 0.4, 1e-9); // fading out
    CHECK_NEAR(mid.layer("strobe")->opacity, 0.45, 1e-9); // fading in
    auto end = morphPresets(a, b, 1, Ease5::Linear);
    CHECK(end.layer("logo") == nullptr);
    CHECK_NEAR(end.layer("bg")->opacity, 0.4, 1e-9);
    auto start = morphPresets(a, b, 0, Ease5::Linear);
    CHECK_NEAR(start.layer("bg")->opacity, 1, 1e-9);
    CHECK(start.layer("bg")->assetRef == "asset:loop1");

    auto diff = diffPresets(a, b);
    CHECK(diff.size() >= 4);
    CHECK(diffPresets(a, a).empty());

    // Merge: disjoint edits merge clean, same-field edits conflict.
    MediaPreset ours = a, theirs = a;
    ours.layers[0].opacity = 0.5;
    theirs.layers[1].posY = 0.3;
    auto merged = mergePresets(a, ours, theirs);
    CHECK(merged.conflicts.empty());
    CHECK_NEAR(merged.merged.layer("bg")->opacity, 0.5, 1e-9);
    CHECK_NEAR(merged.merged.layer("logo")->posY, 0.3, 1e-9);
    theirs.layers[0].opacity = 0.2;
    auto conflicted = mergePresets(a, ours, theirs);
    CHECK(conflicted.conflicts.size() == 1);
    CHECK_NEAR(conflicted.merged.layer("bg")->opacity, 0.5, 1e-9);  // ours kept
    MediaPreset deleted = a; deleted.layers.erase(deleted.layers.begin() + 1);
    auto delMerge = mergePresets(a, deleted, a);
    CHECK(delMerge.merged.layer("logo") == nullptr && delMerge.conflicts.empty());
    MediaPreset modified = a; modified.layers[1].opacity = 0.1;
    auto delVsMod = mergePresets(a, deleted, modified);
    CHECK(delVsMod.conflicts.size() == 1);
    CHECK(delVsMod.merged.layer("logo") != nullptr);

    PresetBank bank;
    CHECK(bank.add(a) && bank.add(b));
    CHECK(!bank.add(a));
    CHECK(bank.search("intro").size() == 2);
    CHECK(bank.search("plasma").size() == 1);
    CHECK(bank.search("").size() == 2);
    CHECK(bank.search("zzz").empty());
    CHECK(bank.byTag("BLUE").size() == 2);
    CHECK(bank.allTags().size() == 2);
    CHECK(bank.duplicate("a", "a2", "Intro A copy"));
    CHECK(bank.size() == 3 && bank.find("a2")->name == "Intro A copy");
    CHECK(!bank.duplicate("a", "a2", "x"));
    MediaPreset upd = a; upd.name = "Intro A v2";
    CHECK(bank.update(upd) && bank.find("a")->name == "Intro A v2");
    CHECK(!bank.update(samplePreset("ghost", "Ghost")));
    CHECK(bank.remove("a2") && bank.size() == 2);
    CHECK(bank.undo() && bank.size() == 3);
    CHECK(bank.redo() && bank.size() == 2);
    CHECK(bank.undo() && bank.undo() && bank.undo());
    auto bank2 = PresetBank::parse(bank.serialize());
    CHECK(bank2 && bank2->size() == bank.size());
    CHECK(bank2->find("a")->layers.size() == 2);
    CHECK(bank2->find("a")->hasTag("intro"));
    CHECK(!bank2->canUndo());
    CHECK(!PresetBank::parse("layer x y\n").has_value());
    CHECK(!PresetBank::parse("preset only-id\n").has_value());

    ABBus bus;
    CHECK(!bus.output().has_value());
    CHECK(!bus.take());
    bus.loadA(a);
    CHECK(bus.output()->id == "a");
    bus.loadB(b);
    bus.setCrossfade(0.5);
    CHECK_NEAR(bus.output()->layer("bg")->opacity, 0.7, 0.01);
    bus.setCrossfade(0);
    CHECK(bus.take(2.0, Ease5::Linear));
    CHECK(bus.taking());
    bus.tick(1.0);
    CHECK_NEAR(bus.crossfade(), 0.5, 1e-9);
    bus.tick(1.0);
    CHECK_NEAR(bus.crossfade(), 1, 1e-9);
    CHECK(!bus.taking());
    CHECK(bus.take(0));                        // instant take back to A
    CHECK_NEAR(bus.crossfade(), 0, 1e-9);
    bus.swap();
    CHECK_NEAR(bus.crossfade(), 1, 1e-9);
    CHECK(bus.output()->id == "a");            // A content now on B side at t=1

    PresetBank bank3;
    MediaPreset calm = samplePreset("calm", "Calm"); calm.tags = {"ambient"};
    calm.energy01 = 0.1;
    MediaPreset hype = samplePreset("hype", "Hype"); hype.tags = {"drop"};
    hype.energy01 = 0.95;
    CHECK(bank3.add(calm) && bank3.add(hype));
    auto sug = suggestPreset(bank3, {"drop"}, 0.9);
    CHECK(sug.preset && sug.preset->id == "hype");
    auto sug2 = suggestPreset(bank3, {"ambient"}, 0.1);
    CHECK(sug2.preset && sug2.preset->id == "calm");
    CHECK(!suggestPreset(PresetBank{}, {}, 0.5).preset.has_value());
}

int main() {
    testDmx();
    testInputs();
    testSafety();
    testPresets();
    std::cout << "media5: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures ? 1 : 0;
}

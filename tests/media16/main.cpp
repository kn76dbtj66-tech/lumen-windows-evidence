// LUMEN media16 tests: tiny self-contained harness (no gtest dependency).
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/ledvideo/*.cpp
//        src/media16/*.cpp tests/media16/main.cpp -o /tmp/media16_tests
#include "lumen/media16/media16.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <set>

using namespace lumen::media16;
using lumen::ledvideo::Frame;
using lumen::ledvideo::Pixel;
static int g_checks = 0, g_failures = 0;
#define CHECK(...) do { ++g_checks; if (!(__VA_ARGS__)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #__VA_ARGS__ "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))
static std::uint32_t lcg(std::uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return s >> 8;
}
static Frame textured(int w, int h, std::uint32_t seed = 3) {
    Frame f(w, h);
    std::uint32_t s = seed;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            int base = 90 + (x * 60) / std::max(1, w) + (y * 40) / std::max(1, h);
            int n = int(lcg(s) % 41) - 20;
            auto c = [&](int v) {
                return std::uint8_t(std::clamp(v, 0, 255));
            };
            f.pixels()[std::size_t(y * w + x)] = {c(base + n), c(base - n / 2),
                                                  c(base + 10), 255};
        }
    return f;
}

// ---------------------------------------------------------------- share mock
static void testShareMock() {
    CHECK(kShareMockOnly);
    CHECK(shareMockDisclaimer().find("no Spout/NDI SDK") != std::string::npos);
    CHECK(shareNameValid("LUMEN Main"));
    CHECK(!shareNameValid(""));
    CHECK(!shareNameValid(" leading"));
    CHECK(!shareNameValid("bad/name"));
    CHECK(!shareNameValid("NDI"));            // reserved
    CHECK(!shareNameValid(std::string(64, 'a')));
    std::string why;
    CHECK(!shareNameValid("a/b", &why) && !why.empty());

    ShareFormat hd{1920, 1080, 60, SharePixelFormat::Rgba8};
    CHECK(hd.validate().empty());
    CHECK(hd.bytesPerFrame() == 1920u * 1080u * 4u);
    CHECK_NEAR(hd.rawBitsPerSecond(), 1920.0 * 1080 * 4 * 8 * 60, 1);
    ShareFormat uyvy = hd;
    uyvy.pixelFormat = SharePixelFormat::Uyvy422;
    CHECK(uyvy.bytesPerFrame() * 2 == hd.bytesPerFrame());
    CHECK(shareFormatHasAlpha(SharePixelFormat::Rgba8));
    CHECK(!shareFormatHasAlpha(SharePixelFormat::Uyvy422));
    ShareFormat odd{1919, 1080, 60, SharePixelFormat::Uyvy422};
    CHECK(!odd.validate().empty());
    CHECK(shareProtocolFromString("spout") == ShareProtocol::SpoutMock);
    CHECK(sharePixelFormatFromString("uyvy422") == SharePixelFormat::Uyvy422);
    CHECK(!sharePixelFormatFromString("jpeg"));
    CHECK(tallyStateFromString(toString(TallyState::Program)) ==
          TallyState::Program);

    // Negotiation: native, conversion, downscale, fps cap, alpha failure.
    ReceiverCaps caps;
    auto native = negotiateShareFormat(hd, caps);
    CHECK(native.ok && !native.needsConversion && !native.needsDownscale);
    caps.formats = {SharePixelFormat::Uyvy422};
    auto conv = negotiateShareFormat(hd, caps);
    CHECK(conv.ok && conv.needsConversion &&
          conv.agreed.pixelFormat == SharePixelFormat::Uyvy422);
    caps.maxWidth = 1280; caps.maxHeight = 720; caps.maxFps = 30;
    auto scaled = negotiateShareFormat(hd, caps);
    CHECK(scaled.ok && scaled.needsDownscale && scaled.needsFpsCap);
    CHECK(scaled.agreed.width <= 1280 && scaled.agreed.height <= 720);
    CHECK_NEAR(scaled.agreed.aspect(), 16.0 / 9.0, 0.02);
    caps.wantsAlpha = true;  // only uyvy offered -> impossible
    CHECK(!negotiateShareFormat(hd, caps).ok);
    caps.formats.clear();
    CHECK(!negotiateShareFormat(hd, caps).ok);

    ShareSourceDesc desc;
    desc.name = "Main Out";
    desc.format = {64, 48, 60, SharePixelFormat::Rgba8};
    CHECK(desc.validate().empty());
    CHECK(desc.displayName() == "localhost (Main Out)");
    auto bwSpout = estimateShareBandwidth(desc);
    CHECK(!bwSpout.networkUsed && bwSpout.wireBitsPerSecond == 0);
    CHECK(bwSpout.memoryBytesPerSecond > 0);
    desc.protocol = ShareProtocol::NdiMock;
    desc.audio = true;
    auto bwNdi = estimateShareBandwidth(desc);
    CHECK(!bwNdi.networkUsed && bwNdi.wireBitsPerSecond > 0);
    CHECK(bwNdi.wireBitsPerSecond < bwNdi.rawBitsPerSecond);
    auto latLatest = estimateShareLatency(desc, ShareDropPolicy::LatestWins, 8);
    auto latQueue = estimateShareLatency(desc, ShareDropPolicy::DropOldest, 8);
    CHECK(latLatest.totalMs < latQueue.totalMs);
    CHECK(latLatest.totalFrames > 0);

    // Bus: register / duplicate / discover / publish / policies / tally.
    MockShareBus bus;
    desc.protocol = ShareProtocol::SpoutMock;
    desc.audio = false;
    int a = bus.registerSender(desc);
    CHECK(a >= 0);
    CHECK(bus.registerSender(desc) == -1);  // duplicate name+protocol
    ShareSourceDesc other = desc;
    other.protocol = ShareProtocol::NdiMock;  // same name, other protocol: ok
    int b = bus.registerSender(other);
    CHECK(b >= 0 && b != a);
    ShareSourceDesc bad = desc;
    bad.name = "bad/name";
    CHECK(bus.registerSender(bad) == -1 && !bus.lastError().empty());
    CHECK(bus.discover().size() == 2);
    CHECK(bus.discover(ShareProtocol::NdiMock).size() == 1);
    CHECK(bus.findByName(ShareProtocol::SpoutMock, "main out").has_value());
    CHECK(!bus.findByName(ShareProtocol::SpoutMock, "nope"));

    int subLatest = bus.subscribe("Preview A", a, ShareDropPolicy::LatestWins);
    int subOld = bus.subscribe("Recorder", a, ShareDropPolicy::DropOldest, 2);
    int subNew = bus.subscribe("Logger", a, ShareDropPolicy::DropNewest, 2);
    CHECK(subLatest >= 0 && subOld >= 0 && subNew >= 0);
    CHECK(bus.subscribe("Preview A", a) == -1);  // duplicate receiver
    CHECK(bus.subscribe("X", 9999) == -1);

    Frame frame(64, 48, {10, 20, 30, 255});
    Frame wrong(32, 32);
    CHECK(!bus.publish(a, wrong, 1000));
    CHECK(bus.senderStats(a)->rejected == 1);
    for (int i = 0; i < 4; ++i) {
        frame.fill({std::uint8_t(10 + i), 20, 30, 255});
        CHECK(bus.publish(a, frame, 1000 + i * 16667));
    }
    auto stA = bus.senderStats(a);
    CHECK(stA && stA->published == 4 && stA->lastSequence == 4);
    CHECK(stA->ageUs(1000 + 3 * 16667 + 5000) == 5000);
    // LatestWins: only newest survives, 3 dropped.
    auto latest = bus.poll(subLatest);
    CHECK(latest && latest->sequence == 4);
    CHECK(!bus.poll(subLatest));
    CHECK(bus.subscriptionStats(subLatest)->dropped == 3);
    CHECK_NEAR(bus.subscriptionStats(subLatest)->dropRate(), 0.75, 1e-9);
    // DropOldest depth 2: sequences 3,4. DropNewest depth 2: 1,2.
    auto o1 = bus.poll(subOld), o2 = bus.poll(subOld);
    CHECK(o1 && o1->sequence == 3 && o2 && o2->sequence == 4);
    auto n1 = bus.poll(subNew), n2 = bus.poll(subNew);
    CHECK(n1 && n1->sequence == 1 && n2 && n2->sequence == 2);
    CHECK(bus.peek(subOld) == std::nullopt);
    CHECK(bus.senderStats(a)->delivered == 5);

    CHECK(bus.setTally(a, TallyState::Program));
    CHECK(bus.setTally(b, TallyState::Program));  // exclusive: a clears
    CHECK(bus.tally(a) == TallyState::Off);
    CHECK(bus.tally(b) == TallyState::Program);
    CHECK(bus.setTally(a, TallyState::Preview));
    CHECK(bus.tally(a) == TallyState::Preview);
    CHECK(!bus.setTally(9999, TallyState::Program));

    CHECK(bus.unregisterSender(a));
    CHECK(bus.senderCount() == 1 && bus.subscriptionCount() == 0);
    CHECK(!bus.unregisterSender(a));

    auto planLocal = suggestSharePlan(1920, 1080, 60, true, false);
    CHECK(planLocal.protocol == ShareProtocol::SpoutMock);
    auto planRemote = suggestSharePlan(1920, 1080, 60, false, false);
    CHECK(planRemote.protocol == ShareProtocol::NdiMock);
    CHECK(planRemote.format.pixelFormat == SharePixelFormat::Uyvy422);
    auto planAlpha = suggestSharePlan(1280, 720, 30, false, true);
    CHECK(shareFormatHasAlpha(planAlpha.format.pixelFormat));
    auto parsed = SharePlan::parse(planRemote.serialize());
    CHECK(parsed && parsed->protocol == planRemote.protocol &&
          parsed->format == planRemote.format &&
          parsed->policy == planRemote.policy &&
          parsed->queueDepth == planRemote.queueDepth);  // rationale not serialized
    CHECK(!SharePlan::parse("garbage"));
    CHECK(!SharePlan::parse("media16-share-plan/1 protocol=bogus"));
}

// ---------------------------------------------------------------- watermark
static void testWatermark() {
    const std::vector<std::uint8_t> digits{'1','2','3','4','5','6','7','8','9'};
    CHECK(watermarkCrc32(digits) == 0xCBF43926u);
    Frame f = textured(128, 128);
    LsbOptions lsb;
    std::size_t cap = lsbCapacityBytes(f, lsb);
    CHECK(cap == 128u * 128u * 3 / 8 - 12);
    std::vector<std::uint8_t> payload{'L','U','M','E','N','-','1','6'};
    auto embedded = embedLsb(f, payload, lsb);
    CHECK(embedded.has_value());
    auto extracted = extractLsb(*embedded, lsb);
    CHECK(extracted && *extracted == payload);
    CHECK(frameMaxDelta(f, *embedded) <= 1);
    CHECK(framePsnrDb(f, *embedded) > 45);
    CHECK(framePsnrDb(f, f) > 100);
    CHECK_NEAR(frameMeanAbsDelta(f, f), 0, 1e-12);
    // Alpha untouched.
    bool alphaOk = true;
    for (auto p : embedded->pixels()) alphaOk &= p.a == 255;
    CHECK(alphaOk);
    // Keyed permutation round-trips; wrong key fails cleanly.
    LsbOptions keyed{1, 4242};
    auto embKey = embedLsb(f, payload, keyed);
    CHECK(embKey && extractLsb(*embKey, keyed) == payload);
    LsbOptions wrongKey{1, 999};
    CHECK(!extractLsb(*embKey, wrongKey));
    CHECK(!extractLsb(f, lsb));  // no header in clean frame
    // Oversize payload and bad options rejected.
    std::vector<std::uint8_t> huge(cap + 1, 0xAB);
    CHECK(!embedLsb(f, huge, lsb));
    LsbOptions bad{9, 0};
    CHECK(!embedLsb(f, payload, bad));
    CHECK(lsbCapacityBytes(f, bad) == 0);
    // 3 bits/channel: more capacity, still round-trips.
    LsbOptions lsb3{3, 7};
    CHECK(lsbCapacityBytes(f, lsb3) > cap * 2);
    auto emb3 = embedLsb(f, payload, lsb3);
    CHECK(emb3 && extractLsb(*emb3, lsb3) == payload);
    CHECK(frameMaxDelta(f, *emb3) <= 7);

    // Spread spectrum mark.
    SpreadOptions spread;
    spread.strength = 8;
    auto marked = embedSpreadMark(f, spread);
    CHECK(marked.has_value());
    auto det = detectSpreadMark(*marked, spread);
    CHECK(det.present && det.score > 0.8);
    CHECK(det.correlation > 4);
    CHECK(!detectSpreadMark(f, spread).present);
    SpreadOptions wrongSpread = spread;
    wrongSpread.key ^= 0xFFFF;
    CHECK(!detectSpreadMark(*marked, wrongSpread).present);
    CHECK(framePsnrDb(f, *marked) > 25);
    // Survives brightness / noise / quantization; blur weakens it.
    auto rob = spreadRobustness(*marked, spread);
    CHECK(rob.cleanScore >= 0.5 && rob.brightnessScore >= 0.5);
    CHECK(rob.noiseScore >= 0.5 && rob.quantizeScore >= 0.5);
    CHECK(rob.blurScore < rob.cleanScore);
    // 32-bit message.
    auto msgFrame = embedSpreadMessage(f, 0xDEADBEEFu, spread);
    CHECK(msgFrame.has_value());
    auto msg = extractSpreadMessage(*msgFrame, spread);
    CHECK(msg && msg->message == 0xDEADBEEFu);
    CHECK(msg && msg->meanConfidence > 0.5);
    auto msgNoisy = extractSpreadMessage(simulateNoise(*msgFrame, 6, 11), spread);
    CHECK(msgNoisy && msgNoisy->message == 0xDEADBEEFu);
    Frame tiny(16, 16, {100, 100, 100, 255});
    CHECK(!embedSpreadMessage(tiny, 1, spread));
    CHECK(!extractSpreadMessage(tiny, spread));

    // Steganalysis: smooth gradient vs fully-embedded random payload.
    Frame grad(128, 128);
    for (int y = 0; y < 128; ++y)
        for (int x = 0; x < 128; ++x)
            grad.pixels()[std::size_t(y * 128 + x)] = {
                std::uint8_t(x * 2), std::uint8_t(y * 2),
                std::uint8_t((x + y)), 255};
    auto cleanStats = analyzeLsb(grad);
    std::vector<std::uint8_t> randomPayload(cap);
    std::uint32_t s = 5;
    for (auto& byte : randomPayload) byte = std::uint8_t(lcg(s));
    auto full = embedLsb(grad, randomPayload, lsb);
    CHECK(full.has_value());
    auto fullStats = analyzeLsb(*full);
    CHECK(fullStats.suspicion > cleanStats.suspicion + 0.3);
    CHECK(fullStats.lsbEntropy > 0.95);
    CHECK_NEAR(fullStats.lsbOnesRatio, 0.5, 0.05);

    auto planId = suggestWatermarkPlan(f, 4, true);
    CHECK(planId.method == WatermarkMethod::SpreadSpectrum);
    auto planBig = suggestWatermarkPlan(f, 1000, false);
    CHECK(planBig.method == WatermarkMethod::Lsb);
    auto parsed = WatermarkPlan::parse(planBig.serialize());
    CHECK(parsed && parsed->method == planBig.method &&
          parsed->payloadBytes == 1000);
    CHECK(!WatermarkPlan::parse("media16-watermark-plan/1 method=bogus"));
    CHECK(watermarkMethodFromString(toString(WatermarkMethod::Lsb)) ==
          WatermarkMethod::Lsb);
}

// ---------------------------------------------------------------- texture
static void testTexture() {
    // Seam DP on a known surface: cheap diagonal channel.
    std::vector<double> cost(5 * 4, 10.0);
    for (int y = 0; y < 4; ++y) cost[std::size_t(y * 5 + y)] = 0.0;
    auto seam = findVerticalSeam(cost, 5, 4);
    CHECK(seam.valid && seam.positions.size() == 4);
    CHECK_NEAR(seam.totalCost, 0, 1e-9);
    for (int y = 0; y < 4; ++y) CHECK(seam.positions[std::size_t(y)] == y);
    auto hseam = findHorizontalSeam(cost, 5, 4);
    CHECK(hseam.valid && hseam.positions.size() == 5);
    CHECK(!findVerticalSeam({}, 0, 0).valid);
    CHECK(!findVerticalSeam(cost, 3, 3).valid);

    Frame sample = textured(64, 64, 9);
    QuiltOptions qo;
    qo.tileSize = 32; qo.overlap = 8; qo.seed = 42;
    Frame quilt = synthesizeQuilt(sample, 160, 120, qo);
    CHECK(quilt.valid() && quilt.width() == 160 && quilt.height() == 120);
    Frame quiltAgain = synthesizeQuilt(sample, 160, 120, qo);
    CHECK(quilt.checksum() == quiltAgain.checksum());  // deterministic
    qo.seed = 43;
    Frame quiltOther = synthesizeQuilt(sample, 160, 120, qo);
    CHECK(quiltOther.checksum() != quilt.checksum());
    // Every quilt pixel comes from the sample palette.
    std::set<std::uint32_t> palette;
    for (auto p : sample.pixels()) palette.insert(p.packedRgba());
    bool allFromSample = true;
    for (auto p : quilt.pixels())
        allFromSample &= palette.count(p.packedRgba()) > 0;
    CHECK(allFromSample);
    // Block B taken 24px right of A: its left overlap band is exactly A's
    // right overlap band, so the error is zero.
    CHECK_NEAR(quiltOverlapError(sample, 0, 0, 24, 0, 32, 8), 0, 1e-9);
    CHECK(quiltOverlapError(sample, 0, 0, 16, 16, 32, 8) > 0);
    CHECK(quiltOverlapError(sample, -1, 0, 0, 0, 32, 8) == -1);
    QuiltOptions badQ;
    badQ.tileSize = 16; badQ.overlap = 16;
    CHECK(!synthesizeQuilt(sample, 64, 64, badQ).valid());
    CHECK(!synthesizeQuilt(Frame{}, 64, 64, qo).valid());

    // PatchMatch vs exact ground truth on a small frame.
    Frame src = textured(32, 32, 21);
    Nnf exact = computePatchMatchExact(src, src, 2);
    CHECK(exact.valid());
    CHECK_NEAR(exact.meanDistance(), 0, 1e-9);
    Nnf approx = computePatchMatch(src, src, 2, 5, 7);
    CHECK(approx.valid());
    CHECK(approx.meanDistance() < 25.0);  // near-exact on identity target
    CHECK(approx.medianDistance() <= approx.meanDistance() + 1e-9);
    Frame recon = reconstructFromNnf(src, approx);
    CHECK(recon.valid() && recon.width() == 32 && recon.height() == 32);
    double reconErr = 0;
    for (std::size_t i = 0; i < src.pixelCount(); ++i)
        reconErr += std::abs(int(recon.pixels()[i].r) - src.pixels()[i].r);
    CHECK(reconErr / double(src.pixelCount()) < 12.0);
    CHECK(!computePatchMatch(src, src, 99).valid());
    CHECK(!reconstructFromNnf(src, Nnf{}).valid());

    // Periodicity: 8px stripes.
    Frame stripes(128, 64);
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 128; ++x) {
            std::uint8_t v = ((x / 4) % 2) ? 220 : 40;
            stripes.pixels()[std::size_t(y * 128 + x)] = {v, v, v, 255};
        }
    auto acx = autocorrelationX(stripes, 32);
    CHECK(acx.size() == 33);
    CHECK_NEAR(acx[0], 1.0, 1e-9);
    CHECK(acx[8] > 0.9 && acx[4] < -0.9);
    auto stats = analyzeTexture(stripes);
    CHECK(stats.valid && stats.periodX == 8);
    CHECK(stats.entropyBits > 0.9 && stats.entropyBits < 1.1);
    CHECK(stats.tileability < 0.5);  // border phases differ: proxy flags it

    Frame grad(64, 64);
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x)
            grad.pixels()[std::size_t(y * 64 + x)] = {
                std::uint8_t(x * 4), std::uint8_t(y * 4), 128, 255};
    double before = tileabilityScore(grad);
    Frame tiled = makeTileable(grad, 16);
    CHECK(tiled.valid());
    CHECK(tileabilityScore(tiled) > before);
    CHECK(tileabilityScore(tiled) > 0.99);
    Frame preview = tilePreview2x2(tiled);
    CHECK(preview.width() == 128 && preview.height() == 128);
    CHECK(!makeTileable(Frame{}).valid());

    auto plan = suggestTexturePlan(grad, 512, 512);
    CHECK(plan.makeTileableFirst);
    auto parsed = TexturePlan::parse(plan.serialize());
    CHECK(parsed && parsed->tileSize == plan.tileSize && parsed->outW == 512);
    CHECK(!TexturePlan::parse("nope"));
}

// ---------------------------------------------------------------- photometric
static void testPhotometric() {
    auto lights = suggestLights(6, 55);
    CHECK(lights.size() == 6);
    for (auto l : lights) {
        CHECK_NEAR(l.length(), 1.0, 1e-9);
        CHECK(l.z > 0.4);
    }
    CHECK(lightCoverageScore(lights) > lightCoverageScore(
              std::vector<LightDir>{{0, 0, 1}, {0.05, 0, 1}, {0, 0.05, 1}}));
    CHECK(lightCoverageScore({{0, 0, 1}, {1, 0, 0}}) == 0);

    const int W = 96, H = 96;
    const double R = 40;
    Pixel albedo{200, 130, 80, 255};
    std::vector<Frame> images;
    for (auto l : lights) images.push_back(renderLitSphere(W, H, R, albedo, l));
    CHECK(images[0].valid());
    CHECK(images[0].pixels()[0].a == 0);  // background transparent
    auto est = estimatePhotometric(images, lights);
    CHECK(est.ok && est.valid() && est.issues.empty());
    CHECK(est.residualMean < 0.02);
    auto analytic = sphereNormals(W, H, R);
    double dotSum = 0;
    int dotN = 0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            double dx = (x - 47.5) / R, dy = (y - 47.5) / R;
            if (dx * dx + dy * dy > 0.49) continue;  // well-lit core
            auto n = est.normalAt(x, y);
            CHECK(n.has_value());
            dotSum += n->dot(analytic[std::size_t(y * W + x)]);
            ++dotN;
        }
    CHECK(dotN > 500);
    CHECK(dotSum / dotN > 0.98);
    auto centerAlbedo = est.albedo.at(48, 48);
    CHECK(centerAlbedo && std::abs(int(centerAlbedo->r) - 200) < 25);
    CHECK(centerAlbedo && std::abs(int(centerAlbedo->b) - 80) < 25);
    CHECK(est.confidence[std::size_t(48 * W + 48)] > 0.5);
    CHECK(!est.normalAt(-1, 0));

    // Relight under the first light reproduces that image closely.
    RelightOptions ro;
    ro.ambient = 0;
    Frame relit = relight(est, lights[0], ro);
    CHECK(relit.valid());
    double err = 0;
    int en = 0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            double dx = (x - 47.5) / R, dy = (y - 47.5) / R;
            if (dx * dx + dy * dy > 0.64) continue;
            err += std::abs(int(relit.pixels()[std::size_t(y * W + x)].r) -
                            images[0].pixels()[std::size_t(y * W + x)].r);
            ++en;
        }
    CHECK(err / en < 8.0);
    RelightOptions spec;
    spec.specular = 0.6;
    CHECK(relight(est, lights[0], spec).valid());
    RelightOptions badRo;
    badRo.ambient = 2;
    CHECK(!relight(est, lights[0], badRo).valid());

    // Normal map round-trip.
    Frame nmap = encodeNormalMap(est);
    auto decoded = decodeNormalMap(nmap);
    CHECK(decoded.size() == est.normals.size());
    CHECK(decoded[std::size_t(48 * W + 48)].dot(
              est.normals[std::size_t(48 * W + 48)]) > 0.999);

    // Height integration: sphere centre is the peak.
    auto height = integrateHeight(est.normals, W, H, 400);
    CHECK(height.size() == std::size_t(W * H));
    auto hs = heightStats(height, W, H);
    CHECK(hs.valid && hs.maxH > hs.minH);
    CHECK(height[std::size_t(48 * W + 48)] > height[std::size_t(48 * W + 12)]);
    CHECK_NEAR(hs.meanH, 0, 1e-6);
    Frame shaded = shadeHeightField(height, W, H, {0.4, -0.3, 0.85});
    CHECK(shaded.valid() && shaded.width() == W);
    CHECK(integrateHeight({}, 0, 0).empty());

    // Robust rejection: corrupt one image, robust beats plain.
    std::vector<Frame> corrupted = images;
    for (auto& p : corrupted[3].pixels())  // tilted light saturates
        if (p.a) {
            p.r = 255;  // specular saturation
            p.g = 255;
            p.b = 255;
        }
    PhotometricOptions plain;
    plain.robust = false;
    auto estPlain = estimatePhotometric(corrupted, lights, plain);
    auto estRobust = estimatePhotometric(corrupted, lights);
    auto meanDot = [&](const PhotometricResult& e) {
        double s = 0;
        int n = 0;
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                double dx = (x - 47.5) / R, dy = (y - 47.5) / R;
                if (dx * dx + dy * dy > 0.49) continue;
                s += e.normals[std::size_t(y * W + x)].dot(
                    analytic[std::size_t(y * W + x)]);
                ++n;
            }
        return s / n;
    };
    CHECK(meanDot(estRobust) > meanDot(estPlain) + 0.01);
    CHECK(meanDot(estRobust) > 0.95);

    // Failure modes.
    CHECK(!estimatePhotometric({images[0], images[1]},
                               {lights[0], lights[1]}).ok);
    std::vector<LightDir> coplanar{{1, 0, 0}, {0, 1, 0}, {-1, -1, 0}};
    auto deg = estimatePhotometric({images[0], images[1], images[2]}, coplanar);
    CHECK(!deg.ok && !deg.issues.empty());
    std::vector<Frame> mismatched = images;
    mismatched[0] = Frame(32, 32);
    CHECK(!estimatePhotometric(mismatched, lights).ok);

    auto plan = suggestPhotometricPlan(4, true);
    CHECK(plan.lightCount >= 8 && plan.robust);
    CHECK(plan.coverageScore > 0);
    auto parsed = PhotometricPlan::parse(plan.serialize());
    CHECK(parsed && parsed->lightCount == plan.lightCount);
    CHECK(!PhotometricPlan::parse("media16-photometric-plan/1 lights=2"));
}

int main() {
    testShareMock();
    testWatermark();
    testTexture();
    testPhotometric();
    std::cout << "media16: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures ? 1 : 0;
}

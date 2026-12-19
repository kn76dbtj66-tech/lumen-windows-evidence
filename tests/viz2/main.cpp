// viz2 tests: camera paths, beam LOD, haze volume. Numeric + benches, no deps.
#include "lumen/viz2/all.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
using namespace lumen::viz2;
static int checks = 0, fails = 0;
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { ++fails; \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); } } while (0)
#define NEAR(a, b, tol, msg) CHECK(std::abs((a) - (b)) <= (tol), msg)
template <typename F> static double benchMs(const char* name, F&& fn) {
    auto t0 = std::chrono::steady_clock::now();
    fn();
    double ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - t0).count();
    std::printf("BENCH %-36s %8.2f ms\n", name, ms);
    return ms;
}
static CameraPath unevenPath() {
    CameraPath p;
    p.name = "uneven";
    auto k = [](double t, Vec3 pos) {
        lumen::render2::CameraKeyframe kf;
        kf.timeSec = t; kf.position = pos; kf.target = {0, 1.5, 0};
        kf.easeToNext = lumen::render2::Ease::Linear;
        return kf;
    };
    p.keys = {k(0, {0, 2, 10}), k(1, {10, 2, 10}), k(10, {11, 2, 10})};
    return p;
}
static BeamCone downBeam(double intensity = 1.0) {
    BeamCone b;
    b.apex = {0, 6, 0}; b.direction = {0, -1, 0};
    b.lengthM = 6; b.intensity = intensity;
    return b;
}
static Camera camAt(double z) {
    Camera c; c.position = {0, 3, z}; c.target = {0, 3, 0}; c.fovDeg = 50;
    return c;
}

int main() {
    // ------------------------------------------------ arc-length table
    {
        ArcLengthTable table(unevenPath(), 1024);
        NEAR(table.totalLengthM(), 11.0, 0.05, "arc length of uneven path");
        NEAR(table.timeAtDistance(5.0), 0.5, 0.05, "time at 5 m (fast leg)");
        NEAR(table.timeAtDistance(10.5), 5.5, 0.1, "time at 10.5 m (slow leg)");
        NEAR(table.distanceAtTime(1.0), 10.0, 0.05, "distance at t=1");
        NEAR(table.sampleByDistance(5.0).position.x, 5.0, 0.1, "sample by dist");
        // Constant speed: half the duration -> half the distance, unlike
        // the timed sample which is already at x=10 by t=1.
        NEAR(table.sampleConstantSpeed(5.0).position.x, 5.5, 0.15,
             "constant-speed midpoint");
        CHECK(table.speedAt(0.5) > 5.0, "fast leg speed high");
        CHECK(table.speedAt(5.0) < 0.5, "slow leg speed low");
        ArcLengthTable empty;
        CHECK(empty.empty() && empty.totalLengthM() == 0, "empty table safe");
        double sink = 0;
        double ms = benchMs("arc-length 100k lookups", [&] {
            for (int i = 0; i < 100000; ++i)
                sink += table.sampleConstantSpeed(i * 0.001).position.x;
        });
        CHECK(sink > 0 && ms < 2000, "arc-length lookup perf budget");
    }
    // ---------------------------------------------------------- player
    {
        PathPlayer player(unevenPath(),
                          {{2, "verse", ""}, {5, "chorus", "cue 12"}, {8, "outro", ""}});
        CHECK(player.state() == PlayState::Stopped, "player starts stopped");
        CHECK(player.advance(1.0).empty() && player.timeSec() == 0,
              "advance no-op when stopped");
        player.play();
        player.setRate(2.0);
        auto fired = player.advance(1.0); // t: 0 -> 2
        CHECK(fired.size() == 1 && fired[0].name == "verse", "marker at t=2 fires");
        NEAR(player.progress01(), 0.2, 1e-9, "progress");
        CHECK(player.nextMarker() && player.nextMarker()->name == "chorus",
              "next marker");
        player.pause();
        CHECK(player.advance(5.0).empty() && player.timeSec() == 2.0,
              "paused clock frozen");
        player.seek(9.0);
        player.play();
        player.setRate(1.0);
        player.advance(5.0);
        CHECK(player.state() == PlayState::Finished && player.timeSec() == 10.0,
              "clamp path finishes at end");
        player.play(); // restart
        CHECK(player.timeSec() == 0 && player.state() == PlayState::Playing,
              "play after finish restarts");
        // Reverse travel fires markers in reverse order, start exclusive.
        player.seek(8.0);
        player.setRate(-1.0);
        auto rev = player.advance(3.0); // 8 -> 5
        CHECK(rev.size() == 1 && rev[0].name == "chorus", "reverse marker");
        player.setRate(100.0);
        CHECK(player.rate() == 8.0, "rate clamped");
    }
    {
        CameraPath p = unevenPath();
        p.keys.resize(2); p.keys[1].timeSec = 4; p.loop = LoopMode::Loop;
        PathPlayer player(p, {{0, "start", ""}, {2, "mid", ""}});
        player.seek(3.5);
        player.play();
        auto fired = player.advance(1.0); // wraps 4 -> 0.5
        CHECK(fired.size() == 1 && fired[0].name == "start",
              "loop wrap fires start marker");
        NEAR(player.timeSec(), 0.5, 1e-9, "loop wrapped time");
        CHECK(player.state() == PlayState::Playing, "loop keeps playing");
    }
    {
        CameraPath p = unevenPath();
        p.keys.resize(2); p.keys[1].timeSec = 4; p.loop = LoopMode::PingPong;
        PathPlayer player(p, {{3.8, "near-end", ""}});
        player.seek(3.5);
        player.play();
        auto fired = player.advance(1.0); // 3.5 -> 4 -> 3.5, crosses 3.8 twice
        CHECK(fired.size() == 2, "pingpong crosses marker both ways");
        NEAR(player.timeSec(), 3.5, 1e-9, "pingpong reflected time");
    }
    // ------------------------------------------------------------- rig
    {
        LookRig cfg;
        cfg.mode = LookMode::FixedTarget;
        cfg.fixedTarget = {0, 1.5, 0};
        CameraRig2 rig(cfg);
        Camera raw; raw.position = {5, 3, 5}; raw.target = {99, 99, 99};
        auto r = rig.update(raw, 0.016);
        NEAR(r.camera.target.x, 0, 1e-9, "fixed target overrides keyframed");
        NEAR(r.camera.target.y, 1.5, 1e-9, "fixed target y");
    }
    {
        LookRig cfg;
        cfg.mode = LookMode::LookAhead; cfg.lookAheadM = 4;
        CameraRig2 rig(cfg);
        Camera raw; raw.position = {0, 2, 0}; raw.target = {0, 2, -10};
        auto r = rig.update(raw, 0.016, {}, {1, 0, 0});
        CHECK(r.camera.target.x > 3.9, "look-ahead aims along tangent");
        Vec3 tan = pathTangent(unevenPath(), 0.5);
        CHECK(tan.x > 0.99, "path tangent along fast leg");
    }
    {
        LookRig cfg;
        cfg.posSmoothSec = 0.5;
        CameraRig2 rig(cfg);
        Camera raw; raw.position = {0, 2, 0}; raw.target = {0, 2, -10};
        rig.update(raw, 0.016);
        raw.position = {10, 2, 0}; raw.target = {10, 2, -10};
        auto r = rig.update(raw, 1.0 / 60);
        CHECK(r.camera.position.x > 0 && r.camera.position.x < 2.0,
              "smoothing lags a jump (no snap)");
        for (int i = 0; i < 600; ++i) r = rig.update(raw, 1.0 / 60);
        NEAR(r.camera.position.x, 10.0, 0.01, "smoothing converges");
        rig.reset();
        raw.position = {-5, 2, 0};
        NEAR(rig.update(raw, 0.016).camera.position.x, -5.0, 1e-9,
             "reset cuts without lag");
    }
    {
        LookRig cfg;
        cfg.maxAngularDegPerSec = 10; cfg.minHeightM = 0;
        CameraRig2 rig(cfg);
        Camera raw; raw.position = {0, 0, 0}; raw.target = {0, 0, -10};
        rig.update(raw, 0.1);
        raw.target = {10, 0, 0}; // 90-degree swing
        auto r = rig.update(raw, 0.1);
        Vec3 dir = (r.camera.target - r.camera.position).normalized();
        double angle = std::acos(std::clamp(dir.dot(Vec3{0, 0, -1}), -1.0, 1.0)) *
                       180.0 / 3.141592653589793;
        CHECK(r.angularClamped && angle <= 1.01, "angular rate limited to 1 deg");
    }
    {
        Aabb box; box.min = {-1, 0, -1}; box.max = {1, 3, 1}; box.valid = true;
        double corr = 0;
        Vec3 out = resolveKeepOut({0, 1.5, 0}, {box}, 0.05, &corr);
        CHECK(corr > 0.9 && (out.x <= -1 || out.x >= 1 || out.z <= -1 ||
                             out.z >= 1 || out.y >= 3),
              "pushed out of keep-out box");
        NEAR(resolveKeepOut({5, 0, 5}, {}, 2.0).y, 2.0, 1e-9, "floor clamp");
        NEAR(resolveKeepOut({5, 3, 5}, {box}, 0.05, &corr).x, 5.0, 1e-9,
             "outside point untouched");
        CHECK(corr == 0, "no correction outside");
    }
    // -------------------------------------------------------- analysis
    {
        auto a = analyzePath(unevenPath());
        NEAR(a.lengthM, 11.0, 0.1, "analysis length");
        CHECK(a.maxSpeedMps > 9.0 && a.meanSpeedMps > 1.0, "analysis speeds");
        CHECK(!a.warnings.empty(), "fast path warns");
        Aabb box; box.min = {4, 0, 9}; box.max = {6, 4, 11}; box.valid = true;
        auto b = analyzePath(unevenPath(), {box});
        CHECK(b.minClearanceM >= 0 && b.minClearanceM < 0.01,
              "path through box: zero clearance");
        auto empty = analyzePath(CameraPath{});
        CHECK(!empty.warnings.empty(), "empty path warns, no crash");
    }
    // ------------------------------------------------------ generators
    {
        auto eight = presetFigureEight({0, 1.5, 0}, 8, 5, 4, 24);
        CHECK(eight.keys.size() == 33, "figure-eight keys");
        NEAR((eight.sample(0).position - eight.sample(24).position).length(),
             0, 1e-6, "figure-eight closed");
        CHECK(analyzePath(eight).lengthM > 20, "figure-eight travels");
        auto dz = presetDollyZoom({0, 2, 16}, {0, 2, 6}, {0, 2, 0}, 30, 8);
        auto framing = [&](double t) {
            Camera c = dz.sample(t);
            return std::tan(c.fovDeg * 3.141592653589793 / 360.0) *
                   (Vec3{0, 2, 0} - c.position).length();
        };
        NEAR(framing(0), framing(8), 0.02, "dolly-zoom keeps subject size");
        CHECK(dz.sample(8).fovDeg > dz.sample(0).fovDeg + 10,
              "dolly-in widens FOV");
        auto fly = presetFlythrough({{0, 3, 14}, {6, 4, 6}, {0, 5, -2}},
                                    {0, 1.5, 0}, 12);
        CHECK(fly.keys.size() == 3 && fly.duration() == 12, "flythrough keys");
        CHECK(presetFlythrough({}, {0, 0, 0}).keys.empty(),
              "empty flythrough safe");
    }
    // --------------------------------------------------- serialization
    {
        auto p = presetDollyZoom({0, 2, 16}, {0, 2, 6}, {0, 2, 0}, 30, 8);
        p.name = "chorus dolly (v2) 100%";
        std::vector<PathMarker> markers = {{4, "hit it", "cue/12 + pyro"}};
        std::string err;
        auto parsed = parsePath(serializePath(p, markers), &err);
        CHECK(parsed.has_value(), "path round-trip parses");
        if (parsed) {
            CHECK(parsed->path.name == p.name, "name with spaces/% round-trips");
            CHECK(parsed->path.keys.size() == p.keys.size(), "keys round-trip");
            NEAR(parsed->path.keys[3].position.z, p.keys[3].position.z, 1e-5,
                 "key position round-trips");
            CHECK(parsed->markers.size() == 1 &&
                      parsed->markers[0].payload == "cue/12 + pyro",
                  "marker payload round-trips");
        }
        CHECK(!parsePath("garbage", &err) && !err.empty(), "garbage rejected");
        CHECK(!parsePath("LUMEN-CAMPATH2\nkey 1 2 3\nend\n", &err),
              "malformed key rejected");
        CHECK(!parsePath("LUMEN-CAMPATH2\nloop sideways\nend\n", &err),
              "bad loop rejected");
    }
    // -------------------------------------------------------- beam LOD
    {
        LodConfig cfg = configForPreset(QualityPreset::Balanced);
        auto nearM = beamScreenMetrics(downBeam(), camAt(4), 1080);
        auto midM = beamScreenMetrics(downBeam(), camAt(10), 1080);
        auto farM = beamScreenMetrics(downBeam(), camAt(60), 1080);
        CHECK(nearM.diameterPx > midM.diameterPx &&
                  midM.diameterPx > farM.diameterPx,
              "projected size shrinks with distance");
        CHECK(idealTier(downBeam(), nearM, cfg) == BeamTier::VolumetricHigh,
              "near beam volumetric-high");
        CHECK(idealTier(downBeam(), farM, cfg) == BeamTier::ConeLow,
              "far beam cone-low");
        Camera behind = camAt(-20); behind.target = {0, 3, -30};
        CHECK(idealTier(downBeam(), beamScreenMetrics(downBeam(), behind, 1080),
                        cfg) == BeamTier::Culled,
              "behind-camera beam culled");
        CHECK(idealTier(downBeam(0.001), nearM, cfg) == BeamTier::Culled,
              "dim beam culled");
        // Axial view caps at cone-high even when huge on screen.
        Camera axial; axial.position = {0, 14, 0}; axial.target = {0, 0, 0};
        auto axM = beamScreenMetrics(downBeam(), axial, 1080);
        CHECK(axM.facing > 0.94 &&
                  idealTier(downBeam(), axM, cfg) == BeamTier::ConeHigh,
              "axial view capped at cone-high");
        CHECK(tierParams(BeamTier::ConeHigh).triangles() >
                  tierParams(BeamTier::ConeLow).triangles(),
              "tier triangle ordering");
        CHECK(estimateCost(nearM, BeamTier::VolumetricHigh) >
                  estimateCost(nearM, BeamTier::ConeLow),
              "volumetric costs more than cone");
        CHECK(std::string(toString(BeamTier::Impostor)) == "impostor",
              "tier name");
    }
    {
        // Hysteresis: prime in ConeHigh, dip below enter but above exit
        // band -> stays; drop well below -> downgrades with crossfade.
        LodConfig cfg = configForPreset(QualityPreset::Balanced);
        LodState state;
        auto camForPx = [&](double px) {
            double dist = 1702.0 / px; // diameterPx ~= 1702/dist for this beam
            return camAt(std::sqrt(std::max(1.0, dist * dist - 9.0)));
        };
        auto d0 = updateLod(state, downBeam(), camForPx(70), 1080, cfg, 0);
        CHECK(d0.tier == BeamTier::ConeHigh, "primed cone-high");
        auto d1 = updateLod(state, downBeam(), camForPx(55), 1080, cfg, 0.2);
        CHECK(d1.tier == BeamTier::ConeHigh && !d1.changed,
              "hysteresis holds tier in exit band");
        auto d2 = updateLod(state, downBeam(), camForPx(40), 1080, cfg, 0.2);
        CHECK(d2.tier == BeamTier::ConeLow && d2.changed &&
                  d2.prevTier == BeamTier::ConeHigh && d2.blend01 < 1.0,
              "downgrade starts crossfade");
        auto d3 = updateLod(state, downBeam(), camForPx(40), 1080, cfg, 1.0);
        CHECK(d3.blend01 >= 1.0 && d3.prevTier == d3.tier,
              "crossfade completes");
        // Hard cull is immediate.
        Camera away = camAt(10); away.target = {0, 3, 30};
        auto d4 = updateLod(state, downBeam(), away, 1080, cfg, 0.016);
        CHECK(d4.tier == BeamTier::Culled, "off-screen culls immediately");
    }
    {
        std::vector<BeamCone> beams;
        for (int i = 0; i < 128; ++i) {
            BeamCone b = downBeam(0.3 + (i % 10) * 0.1);
            b.apex = {-8.0 + (i % 16), 6, -4.0 + (i / 16)};
            beams.push_back(b);
        }
        LodConfig tight = configForPreset(QualityPreset::Balanced);
        tight.triangleBudget = 20000;
        tight.marchStepBudget = 128;
        tight.frameCostBudget = 300;
        auto alloc = allocateBeamLod(beams, camAt(14), 1080, tight);
        CHECK(alloc.withinBudget, "allocator fits tight budgets");
        CHECK(alloc.totalTriangles <= 20000 && alloc.totalMarchSteps <= 128 &&
                  alloc.totalCost <= 300,
              "budget totals honoured");
        CHECK(alloc.degradations > 0, "allocator degraded some beams");
        int sum = 0;
        for (int c : alloc.counts) sum += c;
        CHECK(sum == 128, "tier counts sum to beam count");
        auto again = allocateBeamLod(beams, camAt(14), 1080, tight);
        CHECK(again.tiers == alloc.tiers, "allocator deterministic");
        auto ultra = allocateBeamLod(beams, camAt(14), 1080,
                                     configForPreset(QualityPreset::Ultra));
        CHECK(ultra.degradations == 0 && ultra.withinBudget,
              "unlimited budget: no degradation");
        double ms = benchMs("allocate LOD 256 beams x20", [&] {
            std::vector<BeamCone> many = beams;
            many.insert(many.end(), beams.begin(), beams.end());
            for (int i = 0; i < 20; ++i)
                (void)allocateBeamLod(many, camAt(14), 1080, tight);
        });
        CHECK(ms < 2000, "LOD allocation perf budget");
    }
    {
        AdaptiveQuality aq(16.7);
        for (int i = 0; i < 40; ++i) aq.update(33.0, 0.5);
        CHECK(aq.qualityScale() < 0.8, "slow frames shed quality");
        double low = aq.qualityScale();
        for (int i = 0; i < 80; ++i) aq.update(5.0, 0.5);
        CHECK(aq.qualityScale() > low, "fast frames regain quality");
        CHECK(aq.qualityScale() <= 1.25, "quality scale capped");
        AdaptiveQuality steady(16.7);
        for (int i = 0; i < 20; ++i) steady.update(16.7, 0.5);
        NEAR(steady.qualityScale(), 1.0, 1e-9, "dead-band: no oscillation");
        LodConfig cfg = aq.applyTo(configForPreset(QualityPreset::Balanced));
        NEAR(cfg.qualityScale, aq.qualityScale(), 1e-12, "scale applied to cfg");
    }
    // ------------------------------------------------------ haze volume
    {
        HazeVolume v({-5, 0, -5}, {5, 6, 5}, 20, 12, 20);
        CHECK(v.cellCount() == 4800, "cell count");
        v.fillUniform(1.0);
        NEAR(v.sample({0, 3, 0}), 1.0, 1e-6, "uniform sample");
        NEAR(v.sample({100, 3, 0}), 0.0, 1e-9, "outside sample zero");
        NEAR(v.opticalDepth({-5, 3, 0}, {1, 0, 0}, 10, 0.12), 1.2, 0.02,
             "optical depth of uniform haze");
        NEAR(v.transmittance({-5, 3, 0}, {1, 0, 0}, 10, 0.12), std::exp(-1.2),
             0.01, "Beer-Lambert transmittance");
        auto st = v.stats();
        NEAR(st.uniformity01, 1.0, 1e-6, "uniform haze uniformity");
        NEAR(st.activeFrac, 1.0, 1e-9, "uniform haze all active");
        auto bh = v.beamHaze(downBeam());
        CHECK(bh.visibility01 > 0.5, "beam reads in thick haze");
        HazeVolume empty({-5, 0, -5}, {5, 6, 5}, 10, 6, 10);
        CHECK(empty.beamHaze(downBeam()).visibility01 == 0,
              "no haze: beam invisible");
        CHECK(empty.transmittance({-5, 3, 0}, {1, 0, 0}, 10) == 1.0,
              "clear air transmits fully");
    }
    {
        HazeVolume v({-5, 0, -5}, {5, 6, 5}, 20, 12, 20);
        v.addBlob({0, 3, 0}, 1.0, 2.0);
        CHECK(v.sample({0, 3, 0}) > v.sample({2.5, 3, 0}) &&
                  v.sample({2.5, 3, 0}) > 0,
              "blob falls off with distance");
        CHECK(v.gradient({1.0, 3, 0}).x < 0, "gradient points downhill +x side");
        auto st = v.stats();
        CHECK(st.activeFrac < 0.6 && st.totalMass > 0, "blob is localised");
        // Diffusion: peak drops, mass ~conserved (closed, no wind/decay).
        HazeParams p;
        p.windMps = {0, 0, 0}; p.diffusionM2s = 0.05; p.decayPerSec = 0;
        p.openBoundaries = false;
        double peak0 = st.maxDensity, mass0 = st.totalMass;
        auto r = v.step(1.0, {}, p);
        auto st2 = v.stats();
        CHECK(r.substeps >= 1 && st2.maxDensity < peak0, "diffusion spreads");
        NEAR(st2.totalMass, mass0, mass0 * 0.05, "diffusion conserves mass");
        CHECK(r.activeCells < v.cellCount(), "sparse step touches subset");
    }
    {
        // Wind advects the centroid; decay removes mass; emitter adds it.
        HazeVolume v({-6, 0, -3}, {6, 6, 3}, 24, 12, 12);
        v.addBlob({-3, 3, 0}, 0.8, 2.0);
        auto centroidX = [&] {
            double m = 0, mx = 0;
            const Vec3 c = v.cellSizeM();
            for (int z = 0; z < v.nz(); ++z)
                for (int y = 0; y < v.ny(); ++y)
                    for (int x = 0; x < v.nx(); ++x) {
                        double d = v.cellAt(x, y, z);
                        m += d;
                        mx += d * (v.boundsMin().x + (x + 0.5) * c.x);
                    }
            return m > 0 ? mx / m : 0;
        };
        double x0 = centroidX();
        HazeParams p;
        p.windMps = {1.0, 0, 0}; p.diffusionM2s = 0; p.decayPerSec = 0;
        v.step(1.0, {}, p);
        CHECK(centroidX() > x0 + 0.4, "wind moves haze downwind");
        double mass0 = v.stats().totalMass;
        HazeParams decay;
        decay.windMps = {0, 0, 0}; decay.diffusionM2s = 0;
        decay.decayPerSec = 0.5;
        auto rd = v.step(1.0, {}, decay);
        NEAR(v.stats().totalMass, mass0 * std::exp(-0.5), mass0 * 0.03,
             "decay follows exp(-kt)");
        CHECK(rd.lostMass > 0, "lost mass accounted");
        HazeEmitter hazer;
        hazer.position = {4, 1, 0}; hazer.ratePerSec = 2.0; hazer.radiusM = 0.7;
        double before = v.stats().totalMass;
        HazeParams still;
        still.windMps = {0, 0, 0}; still.diffusionM2s = 0; still.decayPerSec = 0;
        auto ri = v.step(1.0, {hazer}, still);
        CHECK(ri.injectedMass > 0 && v.stats().totalMass > before,
              "emitter injects mass");
        CHECK(v.sample({4, 1, 0}) > 0.5, "density at hazer outlet");
        // Stability guard: absurd diffusion + tiny substep cap -> clamped.
        HazeParams wild;
        wild.diffusionM2s = 50; wild.windMps = {20, 0, 0};
        auto rw = v.step(1.0, {}, wild, 2);
        CHECK(rw.dtClamped && rw.substeps == 2, "dt clamped for stability");
        CHECK(std::isfinite(v.stats().maxDensity) &&
                  v.stats().maxDensity <= 3.0,
              "density stays bounded");
    }
    {
        auto v = HazeVolume::forBudget({-10, 0, -10}, {10, 8, 10}, 0.25, 20000);
        CHECK(v.cellCount() <= 20000, "forBudget respects cell budget");
        auto big = HazeVolume::forBudget({-10, 0, -10}, {10, 8, 10}, 0.25,
                                         1000000);
        CHECK(big.cellCount() > v.cellCount(), "bigger budget, finer grid");
        HazeVolume u({-4, 0, -4}, {4, 4, 4}, 16, 8, 16);
        u.fillUniform(0.7);
        auto down = u.downsampled();
        CHECK(down.nx() == 8 && down.ny() == 4 && down.nz() == 8,
              "downsample halves dims");
        NEAR(down.stats().totalMass, u.stats().totalMass, 0.01,
             "downsample preserves mass");
        NEAR(u.resampled(8, 4, 8).sample({0, 2, 0}), 0.7, 1e-5,
             "resample preserves uniform field");
        // Serialization round-trip + tamper detection.
        HazeVolume w({-5, 0, -5}, {5, 6, 5}, 8, 6, 8);
        w.addBlob({1, 2, 0}, 1.2, 1.5);
        std::string err;
        auto parsed = HazeVolume::parse(w.serialize(), &err);
        CHECK(parsed.has_value(), "haze round-trip parses");
        if (parsed) {
            NEAR(parsed->sample({1, 2, 0}), w.sample({1, 2, 0}), 1e-4,
                 "haze values round-trip");
            CHECK(parsed->nx() == 8 && parsed->nz() == 8, "haze dims round-trip");
        }
        std::string tampered = w.serialize();
        auto pos = tampered.find("cells ");
        tampered[pos + 6] = tampered[pos + 6] == '0' ? '9' : '0';
        CHECK(!HazeVolume::parse(tampered, &err), "tampered haze rejected");
        CHECK(!HazeVolume::parse("nope", &err) && !err.empty(),
              "garbage haze rejected");
    }
    {
        // Perf: sparse step in a big grid + ray integrals.
        HazeVolume v({-12, 0, -12}, {12, 10, 12}, 48, 20, 48);
        v.addBlob({0, 3, 0}, 1.5, 2.0);
        HazeParams p;
        std::size_t active = 0;
        double ms = benchMs("haze step 48x20x48 sparse x30", [&] {
            for (int i = 0; i < 30; ++i)
                active = v.step(1.0 / 30, {}, p).activeCells;
        });
        std::printf("      active cells %zu / %zu\n", active, v.cellCount());
        CHECK(active < v.cellCount() / 2, "sparse active set in big grid");
        CHECK(ms < 3000, "haze step perf budget");
        double tau = 0;
        double ms2 = benchMs("optical depth 2000 rays", [&] {
            for (int i = 0; i < 2000; ++i)
                tau += v.opticalDepth({-10, 3, -5.0 + (i % 10)}, {1, 0, 0.1}, 20);
        });
        CHECK(tau > 0 && ms2 < 3000, "optical depth perf budget");
    }
    std::printf("%s viz2: %d checks, %d fails\n", fails ? "FAIL" : "PASS",
                checks, fails);
    return fails ? 1 : 0;
}

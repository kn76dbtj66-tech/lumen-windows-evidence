// S18.04 volumetric haze tests (CPU ray-march, demo/virtual only).
#include "lumen/haze/haze.hpp"
#include <cmath>
#include <cstdio>
#include <string>
using namespace lumen::haze;
static int checks = 0, failures = 0;
static void check(const char* name, bool cond) {
    checks++;
    if (!cond) { failures++; std::printf("FAIL %s\n", name); }
}
int main() {
    HazeScene s;
    check("demo 6 beams", s.beams().size() == 6);
    auto r0 = s.render();
    check("standard raster 96x54", r0.width == 96 && r0.height == 54 &&
          r0.pixels.size() == 96u * 54u);
    check("steps budget 24", r0.steps == 24 && r0.samplesUsed == 96L * 54 * 24);
    check("transmittance in (0,1)", r0.meanTransmittance > 0 && r0.meanTransmittance < 1);
    check("beams visible in haze", r0.beamVisibility > 0 && r0.maxLuminance > 0.2);
    check("determinism checksum", s.render().checksum == r0.checksum);
    HazeScene s2; check("determinism across scenes", s2.render().checksum == r0.checksum);

    // Density monotonicity: more haze -> less transmittance, more scatter.
    double prevT = 2, prevV = -1;
    for (double d : {0.0, 0.02, 0.05, 0.10, 0.20}) {
        HazeScene t; t.setDensity(d); auto r = t.render();
        check("T monotone down", r.meanTransmittance < prevT);
        check("T bounds", r.meanTransmittance > 0 && r.meanTransmittance <= 1);
        if (d <= 0.10) check("visibility monotone up (low range)",
                             r.beamVisibility > prevV);
        prevT = r.meanTransmittance; prevV = r.beamVisibility;
    }
    HazeScene clear; clear.setDensity(0);
    check("zero density T=1, no scatter", clear.render().meanTransmittance == 1 &&
          clear.render().beamVisibility == 0);
    check("zero density still floor pools", clear.render().maxLuminance > 0.1);

    // Field: height falloff + noise variation + non-negative.
    HazeScene f; f.setField(0, 0.35, 0.3);
    check("height falloff", f.densityAt({0, 0.5, 0}) > f.densityAt({0, 5, 0}));
    f.setField(0.8, 0.35, 0.0);
    double mn = 1e9, mx = 0;
    for (int i = 0; i < 40; i++) {
        double d = f.densityAt({-6 + 0.3 * i, 2, -2 + 0.1 * i});
        mn = std::min(mn, d); mx = std::max(mx, d);
        check("density >= 0", d >= 0);
    }
    check("noise variation", mx > mn * 1.3);
    check("density above ceiling 0", f.densityAt({0, 20, 0}) == 0);

    // Phase function: forward > side > back, always positive.
    check("HG forward>side>back", HazeScene::phaseHG(1) > HazeScene::phaseHG(0) &&
          HazeScene::phaseHG(0) > HazeScene::phaseHG(-1));
    for (double c = -1; c <= 1; c += 0.25) check("HG positive", HazeScene::phaseHG(c) > 0);

    // Cone irradiance: on-axis > edge > outside == 0.
    HazeScene c; c.setBeamCount(1);
    Beam b = c.beams()[0];
    Vec3 on{b.pos.x + b.dir.x * 5, b.pos.y + b.dir.y * 5, b.pos.z + b.dir.z * 5};
    check("irradiance on axis > 0", c.beamIrradianceAt(0, on) > 0);
    check("irradiance outside cone 0", c.beamIrradianceAt(0, {on.x + 6, on.y, on.z}) == 0);
    check("irradiance bad index 0", c.beamIrradianceAt(9, on) == 0);
    double narrow = c.render().beamVisibility;
    c.setBeamAngle(40);
    check("wider cone more visibility", c.render().beamVisibility > narrow);

    // Additive compositing: more beams -> brighter.
    HazeScene a1; a1.setBeamCount(1);
    HazeScene a8; a8.setBeamCount(8);
    check("additive beams brighter", a8.render().meanLuminance > a1.render().meanLuminance);

    // Quality presets: step budgets strictly increasing (low-power eco).
    long prevSamples = 0;
    for (int q = 0; q < 3; q++) {
        HazeScene t; t.setQuality(q); auto r = t.render();
        check("preset steps", r.steps == kQualities[q].steps);
        check("preset budget grows", r.samplesUsed > prevSamples);
        check("preset raster", r.width == kQualities[q].width &&
              int(r.pixels.size()) == r.width * r.height);
        prevSamples = r.samplesUsed;
    }
    check("eco is low-power budget", kQualities[0].steps * kQualities[0].width *
          kQualities[0].height < 30000);

    // Machine: warm-up, virtual channels, multiplier monotonic in output.
    HazeScene m; m.setMachine(0.8, 0.5);
    check("virtual channels", m.virtualChannel(0) == 204 && m.virtualChannel(1) == 128);
    check("virtual channel invalid", m.virtualChannel(2) == -1);
    std::string savedWarm = m.saveJson();
    // Cold machine scatters less than warm.
    HazeScene cold; cold.loadJson(savedWarm);
    std::string coldJson = cold.saveJson();
    auto pos = coldJson.find("\"warmup01\":1");
    if (pos != std::string::npos) coldJson.replace(pos, 12, "\"warmup01\":0");
    check("load cold variant", cold.loadJson(coldJson));
    check("cold machine dimmer", cold.render().beamVisibility < m.render().beamVisibility);
    double before = cold.machine().warmup01;
    cold.tick(45);
    check("warm-up advances", cold.machine().warmup01 > before);
    cold.tick(3600);
    check("warm-up caps at 1", cold.machine().warmup01 == 1);
    HazeScene lo; lo.setMachine(0.1, 0.4);
    HazeScene hi; hi.setMachine(1.0, 0.4);
    check("output raises density multiplier", hi.machineMultiplier() > lo.machineMultiplier());
    check("output raises visibility", hi.render().beamVisibility > lo.render().beamVisibility);

    // Camera angle changes the image.
    HazeScene cam; std::string c0 = cam.render().checksum;
    cam.setCameraAngle(25, 10);
    check("camera move changes raster", cam.render().checksum != c0);

    // Validation rejects atomically.
    HazeScene v; std::string vc = v.render().checksum;
    check("reject beam count 0/17", !v.setBeamCount(0) && !v.setBeamCount(17));
    check("reject angle", !v.setBeamAngle(1) && !v.setBeamAngle(90));
    check("reject density", !v.setDensity(-0.1) && !v.setDensity(1));
    check("reject quality", !v.setQuality(3));
    check("reject machine", !v.setMachine(2, 0) && !v.setMachine(0, -1));
    check("reject camera", !v.setCameraAngle(90, 0));
    check("reject tick", !v.tick(-1));
    check("state intact after rejects", v.render().checksum == vc && !v.lastError().empty());

    // JSON round-trip + invalid rejection atomic.
    HazeScene j; j.setBeamCount(4); j.setDensity(0.08); j.setQuality(0);
    j.setCameraAngle(-12, 6); j.setMachine(0.55, 0.3);
    std::string js = j.saveJson(), jc = j.render().checksum;
    HazeScene j2;
    check("json load", j2.loadJson(js));
    check("json round-trip checksum", j2.render().checksum == jc);
    check("json round-trip params", j2.beams().size() == 4 && j2.quality() == 0 &&
          std::abs(j2.field().baseDensity - 0.08) < 1e-9);
    check("reject truncated", !j2.loadJson(js.substr(0, js.size() / 2)));
    check("reject garbage", !j2.loadJson("not json"));
    check("reject wrong kind", !j2.loadJson("{\"kind\":\"other\"}"));
    std::string bad = js;
    auto dp = bad.find("\"density\":0.08");
    if (dp != std::string::npos) bad.replace(dp, 14, "\"density\":9.9");
    check("reject out-of-range density", !j2.loadJson(bad));
    check("state intact after bad loads", j2.render().checksum == jc);
    check("state json has disclaimer", j2.stateJson().find("no GPU") != std::string::npos);
    check("state json virtual channels",
          j2.stateJson().find("virtualChannels") != std::string::npos);

    // C ABI smoke.
    void* h = lumen_haze_create_demo();
    check("C ABI create/state", h && std::string(lumen_haze_state_json(h)).size() > 100);
    check("C ABI setters", lumen_haze_set_density(h, 0.09) &&
          !lumen_haze_set_density(h, 5) && lumen_haze_set_beam_count(h, 3));
    check("C ABI save/load", lumen_haze_load(h, lumen_haze_save(h)));
    lumen_haze_destroy(h);

    std::printf("haze: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

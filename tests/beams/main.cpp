// M8.03 beams tests: geometry, falloff, additive mixing, strobe duty,
// determinism, JSON round-trip / invalid rejection. Demo/virtual only.
#include "lumen/beams/beams.hpp"

#include <cmath>
#include <cstdio>
#include <string>

using namespace lumen::beams;
static int checks = 0, failures = 0;
static void check(const char* name, bool ok) {
    checks++;
    if (!ok) { failures++; std::printf("FAIL %s\n", name); }
}
static bool near(double a, double b, double eps = 1e-6) {
    return std::abs(a - b) <= eps;
}

int main() {
    BeamScene s;
    check("demo 6 beams", s.beams().size() == 6);
    check("demo validates", BeamScene::validate(s.beams()[0]));

    // Direction: tilt 0 = straight down; pan 0 tilt 90 = toward +z.
    BeamFixture b;
    b.tiltDeg = 0;
    Vec3 d = BeamScene::directionOf(b);
    check("tilt0 down", near(d.x, 0) && near(d.y, -1) && near(d.z, 0));
    b.tiltDeg = 90; b.panDeg = 0;
    d = BeamScene::directionOf(b);
    check("tilt90 pan0 +z", near(d.z, 1, 1e-9) && near(d.y, 0, 1e-9));
    b.panDeg = 90;
    d = BeamScene::directionOf(b);
    check("tilt90 pan90 +x", near(d.x, 1, 1e-9) && near(d.z, 0, 1e-9));
    double len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    check("direction unit", near(len, 1, 1e-12));

    // Geometry: straight down from y=6 hits floor, length 6, base y=0,
    // radius = tan(effOuter/2)*length, ellipse circular head-on.
    b = BeamFixture{};
    b.origin = {1, 6, -2}; b.panDeg = 0; b.tiltDeg = 0;
    ConeGeometry g = BeamScene::geometryOf(b);
    check("floor hit", g.surface == Surface::Floor && near(g.length, 6));
    check("base on floor", near(g.baseCenter.y, 0) && near(g.baseCenter.x, 1));
    check("base radius formula",
          near(g.baseRadius,
               std::tan(g.effOuterDeg * 3.14159265358979 / 360) * 6, 1e-9));
    check("head-on ellipse circular",
          near(g.ellipseMajor, g.ellipseMinor, 1e-9));
    // Oblique floor hit stretches the ellipse major axis.
    b.tiltDeg = 45;
    g = BeamScene::geometryOf(b);
    check("oblique ellipse stretched",
          g.surface == Surface::Floor && g.ellipseMajor > g.ellipseMinor &&
              g.length > 6);
    // Aimed at back wall (pan 180, tilt 80) hits wall z=-8.
    b.origin = {0, 4, 0}; b.panDeg = 180; b.tiltDeg = 80;
    g = BeamScene::geometryOf(b);
    check("wall hit", g.surface == Surface::Wall &&
                          near(g.baseCenter.z, -8, 1e-9));
    // Aimed up-ish/horizontal away: capped at max throw, no surface.
    b.panDeg = 0; b.tiltDeg = 100;
    g = BeamScene::geometryOf(b);
    check("no surface capped",
          g.surface == Surface::None && near(g.length, kMaxThrowM));

    // Zoom widens, iris narrows effective cone.
    BeamFixture z = BeamFixture{};
    z.zoom01 = 0; double narrow = BeamScene::effOuterDeg(z);
    z.zoom01 = 1; double wide = BeamScene::effOuterDeg(z);
    check("zoom widens cone", wide > narrow);
    z.iris01 = 0.2;
    check("iris narrows cone", BeamScene::effOuterDeg(z) < wide);
    check("eff inner < eff outer",
          BeamScene::effInnerDeg(z) < BeamScene::effOuterDeg(z));

    // Angular profile: 1 on axis, 0 at/beyond outer edge, monotonic,
    // soft focus lower mid-edge than hard focus.
    BeamFixture p = BeamFixture{};
    p.focus01 = 0;
    check("profile axis 1", near(BeamScene::angularProfile(p, 0), 1));
    double outerHalf = BeamScene::effOuterDeg(p) / 2;
    check("profile edge 0",
          near(BeamScene::angularProfile(p, outerHalf), 0, 1e-9));
    check("profile outside 0",
          near(BeamScene::angularProfile(p, outerHalf + 5), 0));
    bool mono = true;
    double prev = 2;
    for (double a = 0; a <= outerHalf; a += 0.5) {
        double v = BeamScene::angularProfile(p, a);
        if (v > prev + 1e-12) mono = false;
        prev = v;
    }
    check("profile monotonic", mono);
    BeamFixture soft = p; soft.focus01 = 1;
    double mid = BeamScene::effInnerDeg(p) / 2;
    check("soft focus softens edge",
          BeamScene::angularProfile(soft, mid) <
              BeamScene::angularProfile(p, mid));

    // Distance falloff strictly decreasing, bounded.
    check("falloff at 0 is 1", near(BeamScene::distanceFalloff(0), 1));
    mono = true; prev = 2;
    for (double dist = 0; dist <= 30; dist += 0.5) {
        double v = BeamScene::distanceFalloff(dist);
        if (!(v < prev) || v <= 0 || v > 1) mono = false;
        prev = v;
    }
    check("falloff monotonic decreasing", mono);

    // Intensity chain: shutter closed / disabled / behind fixture = 0;
    // on-axis point brighter than off-axis and than farther point.
    BeamScene one;
    one.setBeamCount(1);
    BeamFixture f = one.beams()[0];
    f.origin = {0, 6, -2}; f.panDeg = 0; f.tiltDeg = 0; f.strobeHz = 0;
    one.setBeam(0, f);
    double nearAxis = one.intensityAt(0, {0, 3, -2}, 0);
    double farAxis = one.intensityAt(0, {0, 0.2, -2}, 0);
    double offAxis = one.intensityAt(0, {0.8, 3, -2}, 0);
    check("intensity positive on axis", nearAxis > 0);
    check("intensity falls with distance", nearAxis > farAxis);
    check("intensity falls off axis", nearAxis > offAxis);
    check("intensity behind = 0", one.intensityAt(0, {0, 9, -2}, 0) == 0);
    one.setShutter(0, 0);
    check("shutter closed = 0", one.intensityAt(0, {0, 3, -2}, 0) == 0);
    one.setShutter(0, 1);
    one.setIntensity(0, 0.5);
    check("dimmer scales intensity",
          near(one.intensityAt(0, {0, 3, -2}, 0), nearAxis * 0.5 / 0.95,
               1e-9));

    // Strobe duty: steady at 0 Hz, duty 0 dark, duty 1 lit, 10 Hz 25%
    // duty on for first quarter of each 0.1 s period only.
    BeamFixture st = BeamFixture{};
    check("strobe steady", BeamScene::strobeFactor(st, 3.7) == 1);
    st.strobeHz = 10; st.strobeDuty01 = 0;
    check("strobe duty0 dark", BeamScene::strobeFactor(st, 0) == 0);
    st.strobeDuty01 = 1;
    check("strobe duty1 lit", BeamScene::strobeFactor(st, 0.09) == 1);
    st.strobeDuty01 = 0.25;
    check("strobe on-phase", BeamScene::strobeFactor(st, 0.01) == 1 &&
                                 BeamScene::strobeFactor(st, 0.11) == 1);
    check("strobe off-phase", BeamScene::strobeFactor(st, 0.05) == 0 &&
                                  BeamScene::strobeFactor(st, 0.099) == 0);
    int onCount = 0;
    for (int i = 0; i < 1000; i++)
        onCount += BeamScene::strobeFactor(st, i * 0.001) > 0 ? 1 : 0;
    check("strobe duty fraction ~25%", onCount > 230 && onCount < 270);

    // Additive mixing: cyan + magenta -> white-ish, clamps at 1.
    Rgb mix = BeamScene::mixAdditive({{0, 0.8, 0.8}, {0.8, 0, 0.8}});
    check("additive cyan+magenta",
          near(mix.r, 0.8) && near(mix.g, 0.8) && near(mix.b, 1));
    Rgb clampMix = BeamScene::mixAdditive({{0.9, 0.9, 0.9}, {0.9, 0.9, 0.9}});
    check("additive clamps", clampMix.r == 1 && clampMix.g == 1);
    check("additive empty black",
          BeamScene::mixAdditive({}).r == 0);

    // Gobo mask hook: none = 1, pattern modulates within 0..1.
    check("gobo none mask 1", BeamScene::goboMask(-1, 0.3, 0.4) == 1);
    bool goboOk = true, goboVaries = false;
    double first = BeamScene::goboMask(5, -0.9, 0.1);
    for (double u = -1; u <= 1; u += 0.1) {
        double v = BeamScene::goboMask(5, u, 0.5);
        if (v < 0 || v > 1) goboOk = false;
        if (!near(v, first, 1e-9)) goboVaries = true;
    }
    check("gobo mask bounded+varies", goboOk && goboVaries);

    // Render: deterministic checksum, view/quality change raster,
    // overlap brighter than single beam, shutter closed darkens.
    BeamScene r1, r2;
    check("render deterministic",
          r1.render().checksum == r2.render().checksum &&
              r1.render().pixels == r2.render().pixels);
    check("render size standard",
          r1.render().width == 96 && r1.render().height == 54 &&
              (int)r1.render().pixels.size() == 96 * 54);
    check("render has light",
          r1.render().maxLuminance > 0.3 && r1.render().meanLuminance > 0);
    std::string frontSum = r1.render().checksum;
    r1.setView(1);
    check("side view differs", r1.render().checksum != frontSum);
    r1.setView(0);
    r1.setQuality(0);
    check("eco budget raster",
          r1.render().width == 64 && r1.render().height == 36);
    r1.setQuality(2);
    check("high budget raster",
          r1.render().width == 160 && r1.render().height == 90);
    r1.setQuality(1);
    r1.setBeamCount(20);
    r1.setQuality(0);  // eco caps at 8 rendered
    check("quality beam budget truncates",
          r1.render().beamsRendered == 8 &&
              r1.render().beamsTruncated == 12);
    BeamScene single; single.setBeamCount(1);
    BeamScene overlap; overlap.setBeamCount(2);
    BeamFixture a = overlap.beams()[0], bb = overlap.beams()[1];
    a.origin = bb.origin = {0, 6, -2};
    a.panDeg = bb.panDeg = 0; a.tiltDeg = bb.tiltDeg = 20;
    a.color = {0, 0.9, 0.9}; bb.color = {0.9, 0, 0.9};
    overlap.setBeam(0, a); overlap.setBeam(1, bb);
    single.setBeam(0, a);
    check("overlap brighter than single",
          overlap.render().meanLuminance > single.render().meanLuminance);
    double litMean = overlap.render().meanLuminance;
    double litMax = overlap.render().maxLuminance;
    overlap.setShutter(0, 0); overlap.setShutter(1, 0);
    check("shutters closed darken render",
          overlap.render().meanLuminance < litMean &&
              overlap.render().maxLuminance < litMax * 0.3);
    // Strobe off-phase darkens vs on-phase.
    BeamScene strobe; strobe.setBeamCount(2);
    strobe.setStrobe(0, 10, 0.25); strobe.setStrobe(1, 10, 0.25);
    strobe.setTime(0.01);
    double onMean = strobe.render().meanLuminance;
    double onMax = strobe.render().maxLuminance;
    strobe.setTime(0.05);
    check("strobe off-phase darkens",
          strobe.render().meanLuminance < onMean &&
              strobe.render().maxLuminance < onMax * 0.3);

    // Validation / atomic rejection.
    BeamScene v;
    std::string before = v.saveJson();
    check("reject pan", !v.setPanTilt(0, 999, 0) && v.saveJson() == before);
    check("reject inner>=outer via setBeam", [&] {
        BeamFixture bad = v.beams()[0];
        bad.innerDeg = 30; bad.outerDeg = 20;
        return !v.setBeam(0, bad) && v.saveJson() == before;
    }());
    check("reject color>1", !v.setColor(0, 2, 0, 0));
    check("reject strobe hz", !v.setStrobe(0, 99, 0.5));
    check("reject gobo id", !v.setGobo(0, 64));
    check("reject index", !v.setIntensity(99, 0.5));
    check("reject count", !v.setBeamCount(0) && !v.setBeamCount(33));
    check("reject view/quality", !v.setView(2) && !v.setQuality(3));
    check("error labelled", !v.lastError().empty());

    // JSON round-trip preserves state + checksum.
    BeamScene j;
    j.setBeamCount(4);
    j.setPanTilt(1, -33, 47);
    j.setColor(1, 0.1, 0.2, 0.9);
    j.setStrobe(2, 7.5, 0.3);
    j.setGobo(3, 12);
    j.setView(1); j.setQuality(2); j.selectBeam(2); j.setTime(1.25);
    std::string saved = j.saveJson();
    BeamScene j2;
    check("json load ok", j2.loadJson(saved));
    check("json round-trip identical", j2.saveJson() == saved);
    check("json round-trip checksum",
          j2.render().checksum == j.render().checksum);
    // Invalid JSON rejected atomically (state unchanged).
    std::string keep = j2.saveJson();
    check("reject garbage json", !j2.loadJson("not json") &&
                                     j2.saveJson() == keep);
    check("reject wrong version",
          !j2.loadJson("{\"version\":2,\"view\":0,\"quality\":1,"
                       "\"selected\":0,\"timeS\":0,\"beams\":[]}") &&
              j2.saveJson() == keep);
    std::string tampered = saved;
    size_t pos = tampered.find("\"intensity\":");
    tampered.replace(pos, 14, "\"intensity\":9");
    check("reject out-of-range json value",
          !j2.loadJson(tampered) && j2.saveJson() == keep);
    check("reject empty beams",
          !j2.loadJson("{\"version\":1,\"view\":0,\"quality\":1,"
                       "\"selected\":0,\"timeS\":0,\"beams\":[]}") &&
              j2.saveJson() == keep);

    // State JSON carries geometry + disclaimer.
    std::string state = s.stateJson();
    check("state has disclaimer",
          state.find("no DMX/network output") != std::string::npos);
    check("state has geometry",
          state.find("\"ellipseMajor\"") != std::string::npos &&
              state.find("\"surface\"") != std::string::npos);
    check("state has checksum",
          state.find(s.render().checksum) != std::string::npos);

    // C ABI smoke.
    void* h = lumen_beams_create_demo();
    check("C ABI create/state", h && std::string(lumen_beams_state_json(h))
                                         .find("\"beamCount\":6") !=
                                         std::string::npos);
    check("C ABI mutate", lumen_beams_set_pan_tilt(h, 0, 10, 40) == 1 &&
                              lumen_beams_set_pan_tilt(h, 0, 999, 0) == 0);
    std::string cabiSave = lumen_beams_save(h);
    check("C ABI save/load", lumen_beams_load(h, cabiSave.c_str()) == 1 &&
                                 lumen_beams_load(h, "{}") == 0);
    lumen_beams_destroy(h);
    check("C ABI null safe", lumen_beams_set_view(nullptr, 0) == 0);

    std::printf("beams: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

// Standalone tests: g++ -std=c++20 -O1 -g -fsanitize=address,undefined
//   -Iinclude src/lightpool/lightpool.cpp tests/lightpool/main.cpp -o /tmp/lp
#include "lumen/lightpool/lightpool.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>

using namespace lumen::lightpool;
static int checks = 0, failures = 0;
static void check(const char* name, bool cond, double extra = 0) {
    checks++;
    if (!cond) { failures++; std::printf("FAIL %s (%.6g)\n", name, extra); }
}
static bool near(double a, double b, double eps) { return std::abs(a - b) <= eps; }
static Engine blank() {
    Engine e; e.clearFixtures(); e.clearOccluders(); return e;
}
static Fixture down(double x, double z, double aimX, double aimZ,
                    double angle = 30, double inten = 0.8) {
    Fixture f; f.pos = {x, 6, z}; f.aim = {aimX, 0, aimZ};
    f.beamAngleDeg = angle; f.intensity = inten; f.color = {1, 1, 1};
    return f;
}
// Floor cell nearest world (x,z) for default venue 16x12, grid 96x64.
static double floorAt(const Frame& fr, double x, double z) {
    auto& r = fr.surfaces[0];
    int c = (int)((x + 8) / 16 * r.cols), row = (int)((z + 6) / 12 * r.rows);
    return r.luminance(std::clamp(c, 0, r.cols - 1),
                       std::clamp(row, 0, r.rows - 1));
}

int main() {
    // --- demo scene sanity
    {
        Engine e;
        const Frame& fr = e.render();
        check("demo fixtures", e.fixtureCount() == 8);
        check("demo occluders", e.occluderCount() == 4);
        check("demo pools floor+wall", fr.pools.size() >= 8, fr.pools.size());
        bool wallPool = false, floorPool = false;
        for (auto& p : fr.pools) {
            if (p.surface == Surface::BackWall) wallPool = true;
            if (p.surface == Surface::Floor) floorPool = true;
            check("pool radii sane", p.radiusMajor >= p.radiusMinor &&
                  p.radiusMinor > 0 && std::isfinite(p.rotationDeg));
            check("pool peak <= intensity", p.peak <= 0.9 + 1e-9, p.peak);
        }
        check("demo has floor pool", floorPool);
        check("demo has back-wall pool", wallPool);
        check("demo lit cells", fr.litCells > 200, fr.litCells);
        check("demo shadowed cells", fr.shadowedCells > 20, fr.shadowedCells);
        check("demo peak clamped", fr.peak <= 1 && fr.peak > 0.1, fr.peak);
        check("demo grids declared", fr.surfaces[0].cols == 96 &&
              fr.surfaces[0].rows == 64 && fr.surfaces[1].cols == 96 &&
              fr.surfaces[1].rows == 32 && fr.surfaces[2].cols == 48 &&
              fr.totalCells == 96 * 64 + 96 * 32 + 2 * 48 * 32);
        bool finite = true;
        for (auto& s : fr.surfaces)
            for (auto& px : s.rgb)
                for (float v : px)
                    if (!std::isfinite(v) || v < 0 || v > 1) finite = false;
        check("demo no NaN/inf, clamped", finite);
        std::string cs = fr.checksum;
        Engine e2;
        check("deterministic checksum", e2.render().checksum == cs);
        check("state json", e.stateJson().find("\"floor\"") != std::string::npos &&
              e.stateJson().find("no photometric") != std::string::npos);
    }
    // --- single fixture: peak bound, centre > edge, ellipse elongation
    {
        Engine e = blank();
        check("add straight down", e.addFixture(down(0, 0, 0, 0)) == Error::Ok);
        const Frame& fr = e.render();
        check("peak <= intensity", fr.peak <= 0.8 + 1e-6, fr.peak);
        check("peak near intensity*incidence*distF", fr.peak > 0.4, fr.peak);
        double centre = floorAt(fr, 0, 0), edge = floorAt(fr, 1.4, 0),
               outside = floorAt(fr, 3.5, 0);
        check("centre > edge > outside", centre > edge && edge > outside,
              centre - edge);
        check("outside cone dark", outside < 0.01, outside);
        bool circ = false;
        for (auto& p : fr.pools)
            if (p.surface == Surface::Floor)
                circ = near(p.radiusMajor, p.radiusMinor, 0.05) &&
                       near(p.centerU, 8, 0.2) && near(p.centerV, 6, 0.2);
        check("straight-down pool circular at centre", circ);
        Engine t = blank();
        t.addFixture(down(0, 3, 0, -3));  // tilted: ellipse elongates in z
        bool elong = false;
        for (auto& p : t.render().pools)
            if (p.surface == Surface::Floor)
                elong = p.radiusMajor > p.radiusMinor * 1.3 &&
                        std::abs(std::abs(p.rotationDeg) - 90) < 5;
        check("tilted pool elliptical, major along throw", elong);
        check("tilted centre lit", floorAt(t.render(), 0, -3) > 0.05);
    }
    // --- walls: back + side pools actually rasterize
    {
        Engine e = blank();
        Fixture f; f.pos = {0, 3, 4}; f.aim = {0, 2.5, -6};
        f.beamAngleDeg = 30; f.intensity = 1; f.color = {1, 0.2, 0.2};
        e.addFixture(f);
        const Frame& fr = e.render();
        auto& back = fr.surfaces[1];
        check("back wall pool lit", back.luminance(48, 16) > 0.05,
              back.luminance(48, 16));
        check("back wall corner dark", back.luminance(2, 2) < 0.01);
        Engine s = blank();
        Fixture g; g.pos = {4, 3, 0}; g.aim = {-8, 2, 0};
        g.beamAngleDeg = 25; g.intensity = 1;
        s.addFixture(g);
        check("left wall pool lit", s.render().surfaces[2].luminance(24, 16) > 0.03,
              s.render().surfaces[2].luminance(24, 16));
        Engine r = blank();
        Fixture h; h.pos = {-4, 3, 0}; h.aim = {8, 2, 0};
        h.beamAngleDeg = 25; h.intensity = 1;
        r.addFixture(h);
        check("right wall pool lit", r.render().surfaces[3].luminance(24, 16) > 0.03);
    }
    // --- occlusion: shadow dimmer, partial opacity, toggle, behind-box
    {
        Engine open = blank(); open.addFixture(down(0, 3, 0, -2));
        double lit = floorAt(open.render(), 0, -2);
        Engine e = blank(); e.addFixture(down(0, 3, 0, -2));
        Occluder deck{{-2, 0, -1.5}, {2, 1.5, 0.5}, 1.0, "deck"};
        check("add occluder", e.addOccluder(deck) == Error::Ok);
        const Frame& fr = e.render();
        double shaded = floorAt(fr, 0, -2);
        check("occluded cell much dimmer", shaded < lit * 0.35, shaded);
        check("shadowed cells counted", fr.shadowedCells > 10, fr.shadowedCells);
        e.setOccludersEnabled(false);
        check("occluders off restores", near(floorAt(e.render(), 0, -2), lit, 1e-6));
        e.setOccludersEnabled(true);
        Engine half = blank(); half.addFixture(down(0, 3, 0, -2));
        deck.opacity = 0.5; half.addOccluder(deck);
        double mid = floorAt(half.render(), 0, -2);
        check("partial opacity between", mid > shaded && mid < lit, mid);
        // Box behind the pool (beyond floor point) must not shadow it.
        Engine behind = blank(); behind.addFixture(down(0, 3, 0, -2));
        behind.addOccluder({{-2, 0, -5}, {2, 2, -4}, 1.0, "backline"});
        check("box beyond pool no shadow",
              near(floorAt(behind.render(), 0, -2), lit, 1e-6));
        // Box beside the beam must not shadow.
        Engine beside = blank(); beside.addFixture(down(0, 3, 0, -2));
        beside.addOccluder({{5, 0, -1}, {7, 3, 1}, 1.0, "box"});
        check("box beside beam no shadow",
              near(floorAt(beside.render(), 0, -2), lit, 1e-6));
    }
    // --- additive blending + saturation clamp; colour channels
    {
        Engine e = blank();
        for (int i = 0; i < 6; i++) e.addFixture(down(0, 0, 0, 0, 30, 1));
        check("additive saturates at 1", near(e.render().peak, 1, 1e-6),
              e.render().peak);
        Engine c = blank();
        Fixture f = down(0, 0, 0, 0); f.color = {1, 0, 0};
        c.addFixture(f);
        auto& ras = c.render().surfaces[0];
        check("red-only pool", ras.at(48, 32, 0) > 0.3 && ras.at(48, 32, 1) == 0);
    }
    // --- master / blackout scaling (linear, exact)
    {
        Engine e = blank(); e.addFixture(down(0, 0, 0, 0));
        double full = floorAt(e.render(), 0, 0);
        check("set master", e.setMaster(0.5) == Error::Ok);
        check("GM halves pool", near(floorAt(e.render(), 0, 0), full / 2, 1e-6));
        e.setBlackout(true);
        check("blackout zero", e.render().peak == 0 && e.render().litCells == 0);
        e.setBlackout(false); e.setMaster(1);
        check("restore after blackout", near(floorAt(e.render(), 0, 0), full, 1e-6));
        check("master invalid rejected", e.setMaster(1.5) == Error::InvalidMaster &&
              e.setMaster(std::numeric_limits<double>::quiet_NaN()) ==
                  Error::InvalidMaster && e.master() == 1);
    }
    // --- typed validation, atomic rejection
    {
        Engine e = blank();
        Fixture bad = down(0, 0, 0, 0);
        bad.beamAngleDeg = 0;
        check("angle 0 rejected", e.addFixture(bad) == Error::InvalidFixture);
        bad.beamAngleDeg = 121;
        check("angle >120 rejected", e.addFixture(bad) == Error::InvalidFixture);
        bad = down(0, 0, 0, 0); bad.intensity = -0.1;
        check("negative intensity rejected", e.addFixture(bad) == Error::InvalidFixture);
        bad = down(0, 0, 0, 0); bad.color = {2, 0, 0};
        check("colour >1 rejected", e.addFixture(bad) == Error::InvalidFixture);
        bad = down(0, 0, 0, 0); bad.aim = bad.pos;
        check("aim==pos rejected", e.addFixture(bad) == Error::InvalidFixture);
        bad = down(0, 0, 0, 0);
        bad.pos.x = std::numeric_limits<double>::infinity();
        check("inf pos rejected", e.addFixture(bad) == Error::InvalidFixture);
        bad = down(0, 0, 0, 0);
        bad.intensity = std::numeric_limits<double>::quiet_NaN();
        check("NaN intensity rejected", e.addFixture(bad) == Error::InvalidFixture);
        check("rejections atomic (still empty)", e.fixtureCount() == 0);
        Occluder o{{-1, 0, -1}, {1, 1, 1}, 1, "deck"};
        Occluder b2 = o; b2.mn.x = 2;
        check("inverted box rejected", e.addOccluder(b2) == Error::InvalidOccluder);
        b2 = o; b2.opacity = 1.5;
        check("opacity >1 rejected", e.addOccluder(b2) == Error::InvalidOccluder);
        check("occluder rejections atomic", e.occluderCount() == 0);
        check("venue invalid", e.setVenue(0, 12, 7) == Error::InvalidVenue &&
              e.setVenue(16, 12, std::numeric_limits<double>::quiet_NaN()) ==
                  Error::InvalidVenue);
        check("grid invalid", e.setGrid(2, 64, 96, 32, 48, 32) == Error::InvalidGrid);
        check("remove missing", e.removeFixture(9) == Error::NotFound &&
              e.removeOccluder(9) == Error::NotFound);
        check("demo count invalid", e.setDemoFixtureCount(0) ==
                  Error::InvalidParameter && e.setDemoFixtureCount(25) ==
                  Error::InvalidParameter);
        check("demo angle/intensity/shift invalid",
              e.setDemoBeamAngle(0) == Error::InvalidParameter &&
              e.setDemoIntensity(-1) == Error::InvalidParameter &&
              e.setDemoAimShift(99) == Error::InvalidParameter);
        Engine many = blank();
        Error last = Error::Ok;
        for (size_t i = 0; i <= Engine::kMaxFixtures; i++)
            last = many.addFixture(down(0, 0, 0, 0));
        check("fixture cap typed", last == Error::TooManyFixtures &&
              many.fixtureCount() == Engine::kMaxFixtures);
    }
    // --- save/load round-trip + corrupt atomic
    {
        Engine e;
        e.setMaster(0.7);
        std::string saved = e.saveJson(), cs = e.render().checksum;
        Engine f = blank();
        check("load ok", f.loadJson(saved) == Error::Ok);
        check("round-trip checksum", f.render().checksum == cs);
        check("round-trip master", near(f.master(), 0.7, 1e-9));
        check("corrupt rejected", f.loadJson("{nope") == Error::InvalidJson &&
              f.loadJson("") == Error::InvalidJson);
        check("corrupt atomic", f.render().checksum == cs);
        std::string tampered = saved;
        size_t p = tampered.find("\"angle\":");
        tampered.replace(p, 12, "\"angle\":999");
        check("tampered values rejected", f.loadJson(tampered) == Error::InvalidJson &&
              f.render().checksum == cs);
    }
    // --- demo controls move pools
    {
        Engine e;
        std::string cs0 = e.render().checksum;
        check("aim shift moves pools", e.setDemoAimShift(2) == Error::Ok &&
              e.render().checksum != cs0);
        check("beam angle widens lit area", [&] {
            e.setDemoBeamAngle(12); int narrow = e.render().litCells;
            e.setDemoBeamAngle(45); return e.render().litCells > narrow;
        }());
        check("fixture count", e.setDemoFixtureCount(16) == Error::Ok &&
              e.fixtureCount() == 16);
    }
    // --- perf: declared grids, 8 / 16 / 24 fixtures with occluders
    for (int n : {8, 16, 24}) {
        Engine e; e.setDemoFixtureCount(n);
        auto t0 = std::chrono::steady_clock::now();
        const int reps = 20;
        for (int i = 0; i < reps; i++) {
            e.setBlackout(i % 2 == 0);  // force re-render
            e.render();
        }
        double ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - t0).count() / reps;
        std::printf("perf: %d fixtures, %d cells, %.3f ms/frame\n", n,
                    e.render().totalCells, ms);
        check("perf under 50ms", ms < 50, ms);
    }
    std::printf("lightpool: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

// M8.01 scene3d tests: camera math, orbit invariants, picking, culling,
// LOD, damping, JSON round-trip + atomic rejection. Plain checks, exit!=0
// on failure (same convention as other suites).
#include "lumen/scene3d/scene3d.hpp"

#include <cmath>
#include <cstdio>
#include <string>

using namespace lumen::scene3d;
static int checks = 0, failures = 0;
static void check(const char* name, bool cond) {
    ++checks;
    if (!cond) { ++failures; std::printf("FAIL %s\n", name); }
}
static bool near(double a, double b, double eps = 1e-6) {
    return std::abs(a - b) <= eps;
}

int main() {
    Scene3D s;
    // Demo scene graph composition.
    check("demo nodes >= 20", s.nodes().size() >= 20);
    int fixtures = 0, performers = 0;
    bool hasFloor = false, hasLed = false, hasTruss = false;
    for (const auto& n : s.nodes()) {
        if (n.kind == NodeKind::Fixture) ++fixtures;
        if (n.kind == NodeKind::Performer) ++performers;
        if (n.kind == NodeKind::Floor) hasFloor = true;
        if (n.kind == NodeKind::LedWall) hasLed = true;
        if (n.kind == NodeKind::Truss) hasTruss = true;
    }
    check("12 fixtures", fixtures == 12);
    check("2 performers", performers == 2);
    check("floor+ledwall+truss present", hasFloor && hasLed && hasTruss);
    // Parent chain: fixture 10 hangs under front-truss group at y=6.
    const Node* fx = s.find(10);
    check("fixture world y = 6-0.55", fx && near(s.worldPosition(*fx).y, 5.45));
    check("fixture world z = 0.5", fx && near(s.worldPosition(*fx).z, 0.5));

    // Camera basis orthonormal + look-at invariant.
    check("forward unit", near(length(s.forward()), 1));
    check("right unit", near(length(s.right()), 1));
    check("up unit", near(length(s.up()), 1));
    check("forward perp right", near(dot(s.forward(), s.right()), 0, 1e-9));
    check("forward perp up", near(dot(s.forward(), s.up()), 0, 1e-9));
    check("camera dist to target", near(length(s.cameraPosition() -
                                               s.camera().target),
                                        s.camera().dist));
    check("front preset camera +z of target",
          s.cameraPosition().z > s.camera().target.z);

    // Orbit invariants: dist preserved, yaw wraps, pitch clamps.
    s.orbit(370, 0); s.settle();
    check("orbit yaw wraps to 10", near(s.camera().yawDeg, 10));
    check("orbit keeps dist", near(s.camera().dist, 18));
    s.orbit(0, 500); s.settle();
    check("pitch clamps to 82", near(s.camera().pitchDeg, 82));
    s.orbit(0, -500); s.settle();
    check("pitch clamps to -35", near(s.camera().pitchDeg, -35));

    // Zoom/dolly clamps + FOV clamp.
    s.applyPreset(Preset::Front); s.settle();
    s.zoom(2); s.settle();
    check("zoom x2 halves dist", near(s.camera().dist, 9));
    s.dolly(3); s.settle();
    check("dolly +3 closer", near(s.camera().dist, 6));
    s.dolly(100); s.settle();
    check("dist clamps min 2.5", near(s.camera().dist, 2.5));
    s.setFov(500); s.settle();
    check("fov clamps 100", near(s.camera().fovDeg, 100));
    s.setFov(45); s.settle();
    check("near/far reject inverted", !s.setNearFar(10, 5));
    check("near/far reject zero near", !s.setNearFar(0, 5));
    check("near/far accept", s.setNearFar(0.5, 120));
    check("near applied immediately", near(s.camera().nearM, 0.5));
    s.setNearFar(0.1, 200);

    // Pan moves target along camera right; lookAt sets target.
    s.applyPreset(Preset::Front); s.settle();
    Vec3 t0 = s.camera().target;
    s.pan(2, 0); s.settle();
    check("pan right moves target +x (front view)",
          s.camera().target.x > t0.x + 1.9);
    s.lookAt({1, 3, -3}); s.settle();
    check("lookAt target", near(s.camera().target.x, 1) &&
                           near(s.camera().target.y, 3));

    // Presets.
    check("preset top", s.applyPreset(Preset::Top));
    s.settle();
    check("top pitch 78", near(s.camera().pitchDeg, 78));
    check("top camera above target",
          s.cameraPosition().y > s.camera().target.y + 15);
    s.applyPreset(Preset::Side); s.settle();
    check("side yaw 90 camera +x", s.cameraPosition().x > 10);
    s.applyPreset(Preset::Foh); s.settle();
    check("foh dist 31 fov 40", near(s.camera().dist, 31) &&
                                near(s.camera().fovDeg, 40));
    check("bad preset rejected",
          !s.applyPreset(static_cast<Preset>(9)));

    // Damping: goal moves first, current converges monotonically.
    s.applyPreset(Preset::Front); s.settle();
    s.orbit(60, 0);
    check("damping: current unchanged before step",
          near(s.camera().yawDeg, 0));
    check("damping: not settled", !s.settled());
    double prev = 0;
    bool monotonic = true;
    for (int i = 0; i < 200 && !s.settled(); ++i) {
        s.step(1.0 / 60);
        if (s.camera().yawDeg < prev - 1e-9) monotonic = false;
        prev = s.camera().yawDeg;
    }
    check("damping monotonic converge", monotonic && s.settled());
    check("damping lands on goal", near(s.camera().yawDeg, 60, 1e-3));

    // Projection: target projects to screen centre; behind camera fails.
    s.applyPreset(Preset::Front); s.settle(); s.setAspect(1600, 1000);
    double sx, sy, depth, rn;
    check("project target ok",
          s.project(s.camera().target, sx, sy, depth, rn));
    check("target at centre", near(sx, 0.5, 1e-9) && near(sy, 0.5, 1e-9));
    check("target depth = dist", near(depth, s.camera().dist, 1e-6));
    Vec3 behind = s.cameraPosition() - s.forward() * 5;
    check("behind camera rejected", !s.project(behind, sx, sy, depth, rn));

    // Picking: aim at fixture 13's projected position -> selects it.
    const Node* target = s.find(13);
    s.project(s.worldPosition(*target), sx, sy, depth, rn);
    int picked = s.pick(sx * 2 - 1, 1 - sy * 2);
    check("pick fixture 13", picked == 13);
    check("pick sets selection", s.selectedId() == 13);
    check("pick empty sky misses", s.pick(0, 0.98) == -1);
    check("pick miss clears selection", s.selectedId() == -1);
    check("select unknown rejected", !s.select(9999));
    check("select ok", s.select(30) && s.selectedId() == 30);

    // Frustum culling: front view sees stage, FOH desk behind camera culled;
    // turning around (yaw 180) culls the LED wall instead.
    s.applyPreset(Preset::Front); s.settle();
    check("led wall visible from front", !s.isCulled(*s.find(2)));
    check("foh desk culled from front (behind)", s.isCulled(*s.find(35)));
    check("culled+visible = nodes",
          s.culledCount() + s.visibleCount() == int(s.nodes().size()));
    // Far-plane culling: tight far plane culls the back wall, not fixtures.
    s.setNearFar(0.1, 12);
    check("led wall culled beyond far plane", s.isCulled(*s.find(2)));
    s.setNearFar(0.1, 200);
    check("led wall back after far restore", !s.isCulled(*s.find(2)));
    s.setVisible(2, false);
    check("hidden node counts culled", s.isCulled(*s.find(2)));
    s.setVisible(2, true);
    check("setVisible unknown rejected", !s.setVisible(9999, true));

    // LOD by distance: close camera -> high, FOH -> lower tiers exist.
    s.applyPreset(Preset::Front); s.settle();
    s.zoom(6); s.settle();  // dist 3
    check("close fixture LOD high", s.lodOf(*s.find(13)) == Lod::High);
    s.applyPreset(Preset::Foh); s.settle();
    check("foh ledwall LOD low/medium",
          s.lodOf(*s.find(2)) != Lod::High);

    // JSON round-trip: camera + selection + visibility + node pos.
    s.applyPreset(Preset::Side); s.settle();
    s.setFov(52); s.settle();
    s.select(31);
    s.setVisible(33, false);
    std::string saved = s.saveJson();
    Scene3D s2;
    check("load round-trip ok", s2.loadJson(saved));
    check("round-trip yaw", near(s2.camera().yawDeg, 90));
    check("round-trip fov", near(s2.camera().fovDeg, 52));
    check("round-trip selection", s2.selectedId() == 31);
    check("round-trip visibility", !s2.find(33)->visible);
    check("round-trip node pos",
          near(s2.find(10)->position.x, s.find(10)->position.x));

    // Atomic rejection: corrupt loads leave state untouched.
    double yawBefore = s2.camera().yawDeg;
    check("load garbage rejected", !s2.loadJson("not json"));
    check("load bad version rejected",
          !s2.loadJson("{\"version\":2}"));
    std::string bad = saved;
    size_t p = bad.find("\"dist\":");
    bad.replace(p, 12, "\"dist\":9999");
    check("load out-of-range dist rejected", !s2.loadJson(bad));
    std::string badId = saved;
    p = badId.find("\"id\":10");
    badId.replace(p, 7, "\"id\":999");
    check("load unknown node id rejected", !s2.loadJson(badId));
    check("state untouched after rejected loads",
          near(s2.camera().yawDeg, yawBefore) && s2.selectedId() == 31);

    // stateJson shape.
    std::string st = s.stateJson();
    check("state has camera+counts+nodes",
          st.find("\"camera\"") != std::string::npos &&
          st.find("\"culled\"") != std::string::npos &&
          st.find("\"screen\"") != std::string::npos &&
          st.find("\"lod\"") != std::string::npos);

    // C ABI smoke.
    void* eng = lumen_scene3d_create_demo();
    check("cabi create", eng != nullptr);
    check("cabi preset", lumen_scene3d_preset(eng, 3) == 1);
    lumen_scene3d_settle(eng);
    check("cabi state json",
          std::string(lumen_scene3d_state_json(eng)).find("\"foh\"") !=
              std::string::npos);
    check("cabi pick returns id or -1",
          lumen_scene3d_pick(eng, 0, 0) >= -1);
    check("cabi save/load",
          lumen_scene3d_load(eng, lumen_scene3d_save(eng)) == 1);
    lumen_scene3d_destroy(eng);
    check("cabi null-safe", lumen_scene3d_preset(nullptr, 0) == 0);

    std::printf("scene3d: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

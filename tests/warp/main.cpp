// Warp tests (S20.04): homography exactness/inverse, quad validation,
// mesh forward/inverse, edge-blend complement sums, polygon mask feather,
// uniformity, deterministic render, JSON round-trip + atomic rejection,
// engine edits + undo/redo, C ABI. Demo/virtual only.
#include "lumen/warp/warp.hpp"

#include <cmath>
#include <cstdio>
#include <string>

using namespace lumen::warp;

static int checks = 0, failures = 0;
static void check(const char* name, bool cond) {
    ++checks;
    if (!cond) { ++failures; std::printf("FAIL %s\n", name); }
}
static bool near(double a, double b, double eps = 1e-9) {
    return std::abs(a - b) <= eps;
}
static bool near(Vec2 a, Vec2 b, double eps = 1e-9) {
    return near(a.x, b.x, eps) && near(a.y, b.y, eps);
}

int main() {
    const std::array<Vec2, 4> unit{Vec2{0, 0}, Vec2{1, 0}, Vec2{1, 1}, Vec2{0, 1}};
    const std::array<Vec2, 4> quad{Vec2{0.10, 0.20}, Vec2{0.85, 0.05},
                                   Vec2{0.95, 0.90}, Vec2{0.05, 0.80}};

    // Homography: exact at corners, inverse consistency inside.
    std::string err;
    auto h = solveHomography(unit, quad, &err);
    check("homography solves", h.has_value());
    for (int i = 0; i < 4; ++i)
        check("homography exact at corner", h && h->apply(unit[i]) &&
              near(*h->apply(unit[i]), quad[i], 1e-9));
    auto hinv = h ? h->inverse() : std::nullopt;
    check("homography inverse exists", hinv.has_value());
    for (Vec2 p : {Vec2{0.5, 0.5}, Vec2{0.25, 0.75}, Vec2{0.9, 0.1},
                   Vec2{0.01, 0.99}}) {
        auto fwd = h->apply(p);
        auto back = fwd ? hinv->apply(*fwd) : std::nullopt;
        check("homography inverse consistency", back && near(*back, p, 1e-9));
    }
    // Identity and pure-scale homographies.
    auto hid = solveHomography(unit, unit);
    check("identity homography", hid && hid->apply({0.3, 0.7}) &&
          near(*hid->apply({0.3, 0.7}), {0.3, 0.7}));
    const std::array<Vec2, 4> scaled{Vec2{0, 0}, Vec2{2, 0}, Vec2{2, 3}, Vec2{0, 3}};
    auto hs = solveHomography(unit, scaled);
    check("scale homography", hs && hs->apply({0.5, 0.5}) &&
          near(*hs->apply({0.5, 0.5}), {1.0, 1.5}));
    // Degenerate correspondences rejected.
    const std::array<Vec2, 4> collinear{Vec2{0, 0}, Vec2{1, 0}, Vec2{2, 0}, Vec2{3, 0}};
    check("collinear correspondences rejected",
          !solveHomography(unit, collinear, &err) && !err.empty());

    // Quad validation.
    check("valid quad", validateQuad(quad));
    check("bow-tie quad rejected",
          !validateQuad({Vec2{0, 0}, Vec2{1, 1}, Vec2{1, 0}, Vec2{0, 1}}, &err));
    check("degenerate quad rejected",
          !validateQuad({Vec2{0, 0}, Vec2{0.001, 0}, Vec2{0.001, 0.001},
                         Vec2{0, 0.001}}, &err));
    check("concave quad rejected",
          !validateQuad({Vec2{0, 0}, Vec2{1, 0}, Vec2{0.4, 0.4}, Vec2{0, 1}}, &err));
    check("collinear-corner quad rejected",
          !validateQuad({Vec2{0, 0}, Vec2{0.5, 0}, Vec2{1, 0}, Vec2{0, 1}}, &err));
    check("quad area sign/magnitude", near(quadArea(unit), 1.0));

    // Patterns + bilinear sampling.
    Raster white = makePattern(Pattern::White, 16, 16);
    check("white pattern", near(white.sampleBilinear(0.5, 0.5).r, 1.0));
    Raster grad = makePattern(Pattern::Gradient, 101, 101);
    check("gradient bilinear centre",
          near(grad.sampleBilinear(0.5, 0.5).r, 0.5, 1e-6) &&
          near(grad.sampleBilinear(0.5, 0.5).g, 0.5, 1e-6));
    check("bilinear clamps outside",
          near(grad.sampleBilinear(-3, 5).r, 0.0) &&
          near(grad.sampleBilinear(2, 0).r, 1.0));
    Raster grid = makePattern(Pattern::Grid, 256, 256);
    check("grid corner marker red", grid.at(2, 2).r > 0.9 && grid.at(2, 2).g < 0.3);
    check("pattern names round-trip",
          patternFromName("crosshatch") == Pattern::Crosshatch &&
          !patternFromName("nope").has_value());

    // Mesh warp: identity, dragged point, inverse consistency.
    MeshWarp mesh = MeshWarp::identity(4, 4);
    check("mesh identity forward", near(mesh.forwardMap(0.3, 0.6), {0.3, 0.6}, 1e-12));
    check("mesh identity inverse",
          mesh.inverseMap({0.3, 0.6}) && near(*mesh.inverseMap({0.3, 0.6}),
                                              {0.3, 0.6}, 1e-9));
    check("mesh drag point", mesh.setPoint(1, 1, {0.45, 0.30}, &err));
    check("mesh dragged node maps exactly",
          near(mesh.forwardMap(1.0 / 3, 1.0 / 3), {0.45, 0.30}, 1e-12));
    for (Vec2 uv : {Vec2{0.2, 0.2}, Vec2{0.5, 0.4}, Vec2{0.8, 0.9},
                    Vec2{0.05, 0.95}}) {
        Vec2 warped = mesh.forwardMap(uv.x, uv.y);
        auto back = mesh.inverseMap(warped);
        check("mesh inverse consistency", back && near(*back, uv, 1e-6));
    }
    check("mesh point out of bounds rejected",
          !mesh.setPoint(0, 0, {3.0, 0.0}, &err));
    check("mesh point index rejected", !mesh.setPoint(9, 0, {0.5, 0.5}, &err));
    MeshWarp mesh8 = MeshWarp::identity(8, 8);
    mesh8.setPoint(4, 4, {0.62, 0.44});
    Vec2 w8 = mesh8.forwardMap(0.55, 0.5);
    check("8x8 mesh inverse consistency",
          mesh8.inverseMap(w8) && near(*mesh8.inverseMap(w8), {0.55, 0.5}, 1e-6));
    check("mesh outside inverse empty", !mesh.inverseMap({2.0, 2.0}).has_value());

    // Edge blending: complementary neighbours sum to 1 for any gamma.
    for (double gamma : {0.5, 1.0, 2.2, 3.5}) {
        EdgeBlend leftProj;  leftProj.right = 0.3; leftProj.gamma = gamma;
        EdgeBlend rightProj; rightProj.left = 0.3; rightProj.gamma = gamma;
        for (double s : {0.0, 0.25, 0.5, 0.75, 1.0}) {
            double wl = leftProj.weight(0.7 + 0.3 * s, 0.5);
            double wr = rightProj.weight(0.3 * s, 0.5);
            check("blend neighbours sum to 1", near(wl + wr, 1.0, 1e-12));
        }
    }
    EdgeBlend blend; blend.left = 0.25; blend.gamma = 2.2;
    check("blend zero at edge", near(blend.weight(0.0, 0.5), 0.0));
    check("blend one past feather", near(blend.weight(0.5, 0.5), 1.0));
    check("blend monotonic", blend.weight(0.05, 0.5) < blend.weight(0.15, 0.5));
    EdgeBlend badBlend; badBlend.left = 0.6;
    check("blend width >0.5 rejected", !badBlend.valid(&err));
    EdgeBlend badGamma; badGamma.gamma = 9.0;
    check("blend gamma rejected", !badGamma.valid(&err));

    // Polygon mask: inside/outside/feather/invert/self-intersect.
    Mask mask;
    mask.polygon = {{0.25, 0.25}, {0.75, 0.25}, {0.75, 0.75}, {0.25, 0.75}};
    mask.feather = 0.1;
    check("mask valid", mask.valid(&err));
    check("mask inside alpha 1", near(mask.alpha(0.5, 0.5), 1.0));
    check("mask outside alpha 0", near(mask.alpha(0.05, 0.5), 0.0));
    double edgeAlpha = mask.alpha(0.25, 0.5);
    check("mask feather mid-edge ~0.5", edgeAlpha > 0.4 && edgeAlpha < 0.6);
    check("mask feather monotonic",
          mask.alpha(0.20, 0.5) < mask.alpha(0.25, 0.5) &&
          mask.alpha(0.25, 0.5) < mask.alpha(0.30, 0.5));
    Mask inv = mask; inv.invert = true;
    check("mask invert", near(inv.alpha(0.5, 0.5), 0.0) &&
          near(inv.alpha(0.05, 0.5), 1.0));
    Mask hard = mask; hard.feather = 0.0;
    check("mask hard edge", near(hard.alpha(0.5, 0.5), 1.0) &&
          near(hard.alpha(0.1, 0.5), 0.0));
    Mask bowtie; bowtie.polygon = {{0, 0}, {1, 1}, {1, 0}, {0, 1}};
    check("self-intersecting mask rejected", !bowtie.valid(&err));
    Mask tiny; tiny.polygon = {{0, 0}, {1, 0}};
    check("2-point mask rejected", !tiny.valid(&err));

    // Uniformity.
    Uniformity uni; uni.brightness = 0.5; uni.gainR = 2.0;
    Color uc = uni.apply({0.5, 0.5, 0.5});
    check("uniformity gains", near(uc.r, 0.5) && near(uc.g, 0.25));
    Uniformity ug; ug.gamma = 2.0;
    check("uniformity gamma", near(ug.apply({0.5, 0.5, 0.5}).r, 0.25));
    Uniformity ubad; ubad.brightness = 3.0;
    check("uniformity range rejected", !ubad.valid(&err));

    // Engine: demo, deterministic render, dest->source.
    WarpEngine engine = WarpEngine::demo();
    check("demo valid, 2 surfaces", engine.valid(&err) && engine.surfaces.size() == 2);
    Raster r1 = engine.render(96, 54), r2 = engine.render(96, 54);
    check("render deterministic", r1.checksum() == r2.checksum());
    check("render non-blank", r1.checksum() !=
          Raster{96, 54, std::vector<Color>(96 * 54, {0.03, 0.03, 0.05})}.checksum());
    auto uv = engine.surfaces[0].destToSource({0.3, 0.5});
    check("destToSource inside", uv && uv->x > 0 && uv->x < 1);
    check("destToSource outside empty",
          !engine.surfaces[0].destToSource({0.99, 0.02}).has_value());

    // Corner-pin render: white pattern fills quad, background outside.
    WarpEngine single;
    Surface sf;
    sf.quad = quad; sf.pattern = Pattern::White;
    single.surfaces = {sf};
    Raster rs = single.render(64, 64);
    check("white quad centre bright", rs.at(32, 32).r > 0.95);
    check("outside quad dark", rs.at(1, 1).r < 0.1);

    // Edits + validation + undo/redo.
    check("setCorner ok", engine.setCorner(0, 0, {0.08, 0.14}));
    check("setCorner bow-tie rejected atomically",
          !engine.setCorner(0, 0, {0.70, 0.95}) &&
          near(engine.surfaces[0].quad[0], {0.08, 0.14}));
    check("undo restores corner", engine.undo() &&
          near(engine.surfaces[0].quad[0], {0.04, 0.10}));
    check("redo reapplies corner", engine.redo() &&
          near(engine.surfaces[0].quad[0], {0.08, 0.14}));
    check("setPattern", engine.setPattern(0, Pattern::White) &&
          engine.surfaces[0].pattern == Pattern::White);
    engine.setPattern(0, Pattern::Grid);
    std::uint32_t preMesh = engine.render(64, 36).checksum();
    check("mesh enable + drag", engine.setMeshEnabled(0, true, 4, 4) &&
          engine.setMeshPoint(0, 1, 1, {0.42, 0.28}));
    Raster rm = engine.render(64, 36);
    check("mesh render differs from unmeshed", rm.checksum() != preMesh);
    check("mesh render deterministic",
          rm.checksum() == engine.render(64, 36).checksum());
    check("setBlend invalid rejected",
          !engine.setBlend(0, badBlend));
    check("setMask", engine.setMask(0, true, false, 0.05) &&
          engine.surfaces[0].masks.size() == 1);
    check("setUniformity invalid rejected", !engine.setUniformity(0, ubad));
    check("add/remove surface", engine.addSurface() &&
          engine.surfaces.size() == 3 && engine.removeSurface(2) &&
          engine.surfaces.size() == 2);
    check("select surface", engine.selectSurface(1) && engine.active == 1);
    check("select out of range rejected", !engine.selectSurface(9));

    // JSON round-trip + atomic rejection.
    std::string json = engine.toJson();
    WarpEngine loaded;
    check("json loads", loaded.fromJson(json));
    check("json round-trip identical", loaded.toJson() == json);
    check("json render identical",
          loaded.render(48, 27).checksum() == engine.render(48, 27).checksum());
    std::string before = loaded.toJson();
    check("garbage json rejected atomically",
          !loaded.fromJson("{not json") && loaded.toJson() == before);
    std::string degenerate =
        "{\"active\":0,\"surfaces\":[{\"name\":\"X\",\"pattern\":\"grid\","
        "\"quad\":[[0,0],[1,1],[1,0],[0,1]]}]}";
    check("bow-tie json rejected atomically",
          !loaded.fromJson(degenerate) && loaded.toJson() == before &&
          !loaded.lastError.empty());
    std::string badPattern =
        "{\"surfaces\":[{\"pattern\":\"laser\",\"quad\":"
        "[[0,0],[1,0],[1,1],[0,1]]}]}";
    check("unknown pattern json rejected", !loaded.fromJson(badPattern) &&
          loaded.toJson() == before);
    check("empty surfaces json rejected",
          !loaded.fromJson("{\"surfaces\":[]}") && loaded.toJson() == before);

    // State JSON for QML: preview pixels + surfaces.
    std::string state = engine.stateJson(32, 18);
    check("state json has pixels", state.find("\"pixels\"") != std::string::npos &&
          state.find("\"checksum\"") != std::string::npos);

    // C ABI smoke.
    void* abi = lumen_warp_create_demo();
    check("c abi create", abi != nullptr);
    check("c abi state", std::string(lumen_warp_state_json(abi)).size() > 100);
    check("c abi set corner", lumen_warp_set_corner(abi, 0, 1, 0.55, 0.08) == 1);
    check("c abi bad corner rejected",
          lumen_warp_set_corner(abi, 0, 1, 0.01, 0.99) == 0 &&
          std::string(lumen_warp_last_error(abi)).size() > 0);
    std::string saved = lumen_warp_save(abi);
    check("c abi load round-trip", lumen_warp_load(abi, saved.c_str()) == 1);
    check("c abi undo", lumen_warp_undo(abi) == 1);
    lumen_warp_destroy(abi);

    std::printf("warp tests: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

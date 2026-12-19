// Fixture Studio depth tests. Standalone until CMake globs src/fstudio +
// tests/fstudio (see tests/fstudio/README.md for the build line).
#include "lumen/fstudio/fstudio.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>

using namespace lumen::fstudio;
using lumen::modules::BuilderMode;
using lumen::modules::FixtureBuilder;
using lumen::modules::GeometryPart;
using lumen::modules::PartRole;
using lumen::modules::PrimitiveKind;

static int g_checks = 0, g_fails = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fails; \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); } } while (0)
static bool near(double a, double b, double eps = 1e-6) { return std::abs(a - b) < eps; }
static bool nearV(Vec3 a, Vec3 b, double eps = 1e-6) {
    return near(a.x, b.x, eps) && near(a.y, b.y, eps) && near(a.z, b.z, eps);
}
template <typename F> static double benchMs(F&& f, int iters) {
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < iters; ++i) f();
    auto t1 = std::chrono::steady_clock::now();
    return std::chrono::duration<double, std::milli>(t1 - t0).count() / iters;
}

int main() {
    // ---- parametric geometry ----
    {
        PrimitiveParams box; box.kind = PrimitiveKind::Box; box.sizeM = {0.4, 0.2, 0.6};
        Mesh m = generateMesh(box);
        CHECK(m.triangleCount() == 12);
        CHECK(m.triangleCount() == estimateTriangles(box));
        CHECK(!m.hasDegenerateTriangles());
        CHECK(m.normalsUnit());
        CHECK(nearV(m.bounds().size(), {0.4, 0.2, 0.6}, 1e-9));
        CHECK(near(primitiveVolumeM3(box), 0.048, 1e-9));
        box.heightSegments = 3;
        CHECK(generateMesh(box).triangleCount() == estimateTriangles(box));
    }
    for (auto kind : {PrimitiveKind::Cylinder, PrimitiveKind::Cone, PrimitiveKind::Sphere,
                      PrimitiveKind::Torus, PrimitiveKind::Plane}) {
        PrimitiveParams p; p.kind = kind; p.sizeM = {0.3, 0.4, 0.3};
        p.radiusM = 0.15; p.tubeRadiusM = 0.05; p.radialSegments = 24; p.rings = 12;
        Mesh m = generateMesh(p);
        CHECK(m.triangleCount() == estimateTriangles(p));
        CHECK(m.normalsUnit(1e-5));
        CHECK(m.bounds().valid);
        if (kind != PrimitiveKind::Sphere) CHECK(!m.hasDegenerateTriangles(1e-14));
    }
    {
        PrimitiveParams bad; bad.kind = PrimitiveKind::Torus; bad.radiusM = 0.1; bad.tubeRadiusM = 0.2;
        CHECK(!bad.validate().empty());
        PrimitiveParams huge; huge.kind = PrimitiveKind::Sphere;
        huge.radialSegments = 100000; huge.rings = 100000;
        CHECK(huge.sanitized().radialSegments == kMaxRadialSegments);
        CHECK(estimateTriangles(huge) <= kMaxTrianglesPerPart);
        PrimitiveParams half; half.kind = PrimitiveKind::Cylinder; half.arcDeg = 180;
        CHECK(generateMesh(half).bounds().size().x <= half.radiusM + 1e-9); // 180deg sweep: x in [0,r]
        CHECK(near(primitiveVolumeM3(half) * 2,
                   primitiveVolumeM3(PrimitiveParams{PrimitiveKind::Cylinder, half.sizeM,
                       half.radiusM, 0.05, 24, 1, 16, true, 360}), 1e-9));
    }

    // ---- Mat4 / pivot / hierarchy ----
    {
        auto d = FixtureBuilder::fromTemplate("moving-head-spot", "Acme", "Spot 1", BuilderMode::Guided);
        CHECK(d.has_value());
        auto hr = resolveWorld(d->parts);
        CHECK(hr.ok);
        Aabb wb = worldBounds(d->parts);
        CHECK(wb.valid && wb.size().y > 0.3);
        // pivot rotation: head tilts about its pivot, lens (child) moves
        auto before = worldMatrix(d->parts, "lens");
        for (auto& p : d->parts) if (p.id == "head") p.transform.rotationDeg.x = 90;
        auto after = worldMatrix(d->parts, "lens");
        CHECK(before && after);
        CHECK((after->point({}) - before->point({})).length() > 0.05);
        // matrix inverse round-trip + decompose round-trip
        Mat4 m = localMatrix(Transform{{1, 2, 3}, {10, 40, -20}, {2, 1, 0.5}}, {0.1, 0, 0});
        auto inv = m.inverse();
        CHECK(inv && nearV((m * *inv).point({5, 6, 7}), {5, 6, 7}, 1e-9));
        auto dec = decompose(localMatrix(Transform{{1, 2, 3}, {10, 40, -20}, {2, 1, 0.5}}, {}));
        CHECK(dec && nearV(dec->position, {1, 2, 3}, 1e-9));
        CHECK(dec && near(dec->scale.x, 2, 1e-9) && near(dec->rotationDeg.y, 40, 1e-6));
        // Euler convention matches modules::rotateEulerXyz
        Vec3 v{0.3, -0.2, 0.7}, rot{15, -35, 80};
        CHECK(nearV(Mat4::rotationEulerXyz(rot).point(v),
                    lumen::modules::rotateEulerXyz(v, rot), 1e-12));
        // cycle / missing parent detected
        auto parts = d->parts;
        parts[0].parentId = "head";
        CHECK(!resolveWorld(parts).ok);
        CHECK(depthOf(d->parts, "lens") == 3);
        CHECK(subtreeIds(d->parts, "yoke").size() == 3);
        // reparent preserving world
        auto parts2 = d->parts;
        auto lensWorld = worldMatrix(parts2, "lens")->point({});
        std::string err;
        CHECK(reparentPreservingWorld(parts2, "lens", "base", &err));
        CHECK(nearV(worldMatrix(parts2, "lens")->point({}), lensWorld, 1e-9));
        CHECK(!reparentPreservingWorld(parts2, "base", "lens", &err)); // cycle
    }

    // ---- gizmos / snap / mirror / align ----
    {
        CHECK(near(snapValue(0.37, 0.1), 0.4));
        CHECK(near(snapAngleDeg(187, 15), -180 + 0, 1e-9) || near(snapAngleDeg(187, 15), 180, 1e-9));
        CHECK(near(normalizeAngleDeg(540), 180));
        Transform t{{0, 0, 0}, {0, 170, 0}, {1, 1, 1}};
        auto moved = applyGizmo(t, GizmoMode::Move, Axis::X, {0.37, 5, 5}, 0.1);
        CHECK(nearV(moved.position, {0.4, 0, 0}));
        auto plane = applyGizmo(t, GizmoMode::Move, Axis::XZ, {1, 9, 2});
        CHECK(nearV(plane.position, {1, 0, 2}));
        auto rot = applyGizmo(t, GizmoMode::Rotate, Axis::Y, {30, 0, 0}, 15);
        CHECK(near(rot.rotationDeg.y, -160));
        auto scl = applyGizmo(t, GizmoMode::Scale, Axis::Uniform, {2, 0, 0});
        CHECK(nearV(scl.scale, {2, 2, 2}));
        auto sclAxis = applyGizmo(t, GizmoMode::Scale, Axis::Y, {0.5, 0, 0});
        CHECK(nearV(sclAxis.scale, {1, 0.5, 1}));
        auto sclNeg = applyGizmo(t, GizmoMode::Scale, Axis::Uniform, {-3, 0, 0});
        CHECK(sclNeg.scale.x > 0 && sclNeg.scale.x <= 0.001 + 1e-9); // clamped, no flip
        auto d = FixtureBuilder::fromTemplate("moving-head-beam", "A", "B", BuilderMode::Advanced);
        auto mir = mirrorSubtree(d->parts, "yoke", Axis::X, 0.5);
        CHECK(mir.size() == 3);
        CHECK(mir[0].id == "yoke-mir" && mir[1].parentId == "yoke-mir");
        CHECK(mir[0].transform.scale.x < 0);
        auto parts = d->parts;
        alignParts(parts, {"base", "yoke"}, Axis::Y, AlignMode::Min);
        CHECK(near(parts[0].transform.position.y, parts[1].transform.position.y));
        double shift = restOnFloor(parts, 0);
        CHECK(near(worldBounds(parts).min.y, 0, 1e-9));
        (void)shift;
        Vec3 c = selectionCentroid(d->parts, {"base", "yoke"});
        CHECK(c.y > 0);
    }

    // ---- builder state machines ----
    {
        auto quick = BuilderSession::fromTemplate("led-par", "Acme", "Par", BuilderMode::Quick);
        CHECK(quick && quick->steps().size() == 2);
        CHECK(quick->canEdit(Step::Identity) && !quick->canEdit(Step::Geometry));
        CHECK(quick->advance()); // identity valid -> review
        CHECK(quick->step() == Step::Review);
        CHECK(!quick->mutate("geo", [](auto& d) { d.parts.clear(); })); // Review not editable
        CHECK(quick->finalize().has_value());
        auto guided = BuilderSession::fromTemplate("moving-head-wash", "Acme", "Wash", BuilderMode::Guided);
        CHECK(guided && guided->steps().size() == 7);
        CHECK(!guided->jumpTo(Step::Dmx));      // too far ahead
        CHECK(guided->jumpTo(Step::Geometry));  // one ahead, identity valid
        CHECK(guided->back());
        guided->mutate("rename", [](auto& d) { d.model = "Wash Pro"; });
        CHECK(guided->definition().model == "Wash Pro" && guided->dirty());
        CHECK(guided->undo() && guided->definition().model == "Wash");
        CHECK(guided->redo() && guided->definition().model == "Wash Pro");
        guided->markSaved(); CHECK(!guided->dirty());
        // invalid identity blocks advance + finalize
        guided->mutate("break", [](auto& d) { d.manufacturer.clear(); });
        CHECK(!guided->canAdvance());
        std::vector<Issue> issues;
        CHECK(!guided->finalize(&issues).has_value());
        CHECK(!issues.empty());
        guided->undo();
        CHECK(guided->progress01() > 0.5);
        // mode switch keeps data, clamps step
        guided->setMode(BuilderMode::Quick);
        CHECK(guided->steps().size() == 2 && guided->definition().model == "Wash Pro");
        guided->setMode(BuilderMode::Advanced);
        CHECK(guided->jumpTo(Step::Review));
        CHECK(!guided->canEdit(Step::Review));
    }

    // ---- materials ----
    {
        auto presets = materialPresets();
        CHECK(presets.size() >= 7);
        MaterialLibrary lib;
        for (auto& m : presets) CHECK(lib.add(m));
        CHECK(!lib.add(presets[0])); // duplicate
        auto d = FixtureBuilder::fromTemplate("led-par", "A", "P", BuilderMode::Advanced);
        std::string err;
        CHECK(!lib.remove("matte-black", &*d, &err)); // in use
        CHECK(lib.rename("matte-black", "housing", &*d, &err));
        CHECK(d->parts[0].material == "housing");
        CHECK(!lib.unusedIn(*d).empty());
        StudioMaterial chrome = *lib.find("chrome");
        CHECK(chrome.f0().r > 0.8); // metal F0 ~ base color
        StudioMaterial glass = *lib.find("lens-glass");
        CHECK(glass.transparent() && glass.f0().r < 0.1);
        auto round = StudioMaterial::fromModule(glass.toModule());
        CHECK(round.name == "lens-glass" && near(round.opacity, 0.35));
        StudioMaterial bad; bad.roughness = 2;
        CHECK(!bad.validate().empty());
        lib.syncTo(*d);
        CHECK(d->materials.size() == presets.size());
    }

    // ---- emitters / optics ----
    {
        CHECK(near(beamRadiusM(90, 10), 10, 1e-9));
        double cd = candelaFromLumens(10000, 30);
        CHECK(near(lumensFromCandela(cd, 30), 10000, 1e-6));
        lumen::modules::EmitterDef e; e.id = "main"; e.partId = "head";
        e.beamAngleDeg = 10; e.fieldAngleDeg = 20;
        auto o = opticsAt(e, 10000, 10);
        CHECK(o.illuminanceLux > 0 && o.fieldRadiusM > o.beamRadiusM);
        CHECK(near(throwDistanceM(10000, 20, o.illuminanceLux), 10, 1e-6));
        CHECK(validateEmitterDeep(e).empty());
        e.direction = {0, 0, 2};
        CHECK(!validateEmitterDeep(e).empty());
        auto grid = emitterGrid("body", 5, 5, 0.08, 0.08);
        CHECK(grid.size() == 25 && grid[0].pixelIndex == 0 && grid[24].pixelIndex == 24);
        CHECK(near(grid[12].localPosition.x, 0) && near(grid[12].localPosition.y, 0));
        CHECK(emitterRing("body", 8, 0.2).size() == 8);
        CHECK(emitterLine("body", 12, 0.08).size() == 12);
        auto d = FixtureBuilder::fromTemplate("moving-head-spot", "A", "S", BuilderMode::Guided);
        CHECK(near(zoomBeamAngleDeg(*d, 0), d->zoomMinDeg, 1e-9));
        CHECK(near(zoomBeamAngleDeg(*d, 1), d->zoomMaxDeg, 1e-9));
        CHECK(zoomBeamAngleDeg(*d, 0.5) > d->zoomMinDeg && zoomBeamAngleDeg(*d, 0.5) < d->zoomMaxDeg);
        auto warm = kelvinToRgb(2700), cool = kelvinToRgb(6500);
        CHECK(warm.r > warm.b && cool.b > warm.b);
        d->emitters[0].lensPartId.clear();
        CHECK(nearestLens(*d, d->emitters[0]) == "lens");
        auto sum = summarizeOptics(*d);
        CHECK(sum.emitters == 1 && !sum.allLensed);
    }

    // ---- LOD ----
    {
        auto d = FixtureBuilder::fromTemplate("moving-head-spot", "A", "S", BuilderMode::Guided);
        GeometryPart knob; knob.id = "knob"; knob.parentId = "base";
        knob.role = PartRole::Accessory; knob.sizeM = {0.01, 0.01, 0.01};
        knob.transform.position = {0.2, 0.1, 0}; knob.material = "matte-black";
        d->parts.push_back(knob);
        auto chain = defaultLodChain();
        CHECK(chain.size() == 3);
        std::size_t near_ = lodTriangleBudget(*d, chain[0]);
        std::size_t far_ = lodTriangleBudget(*d, chain[2]);
        CHECK(near_ > far_ && far_ > 0);
        CHECK(chooseLod(chain, 5) == 0 && chooseLod(chain, 20) == 1 && chooseLod(chain, 100) == 2);
        CHECK(chooseLod(chain, 8.5, 0, 1.0) == 0);  // hysteresis holds
        CHECK(chooseLod(chain, 12, 0, 1.0) == 1);
        CHECK(near(projectedHeightPx(1, 10, 60, 1080),
                   1.0 / (2 * 10 * std::tan(30 * 3.141592653589793 / 180)) * 1080, 1e-6));
        CHECK(chooseLodByScreenSize(chain, 500) == 0);
        CHECK(chooseLodByScreenSize(chain, 20) == 2);
        auto visFar = lodVisibleParts(*d, chain[2]);
        CHECK(std::find(visFar.begin(), visFar.end(), "knob") == visFar.end());
        CHECK(lodVisibleParts(*d, chain[0]).size() == d->parts.size());
    }

    // ---- animated preview ----
    {
        Track tr; tr.channel = "pan";
        tr.setKey(0, 0); tr.setKey(2, 1); tr.setKey(2, 0.8); // replace same-time
        CHECK(tr.keys.size() == 2 && near(tr.evaluate(2), 0.8));
        CHECK(near(tr.evaluate(1), 0.4, 1e-9)); // smoothstep midpoint
        CHECK(tr.moveKey(2, 4) && near(tr.evaluate(4), 0.8));
        CHECK(tr.removeKey(4) && !tr.removeKey(4));
        auto clip = makeAnimClip("pan-sweep");
        CHECK(clip.validate().empty());
        CHECK(near(clip.evaluate("pan", 0), 0.15));
        CHECK(near(clip.evaluate("pan", 4), 0.15));   // loop wrap
        CHECK(near(clip.evaluate("pan", 6), clip.evaluate("pan", 2)));
        clip.loop = LoopMode::PingPong;
        CHECK(near(clip.evaluate("pan", 6), clip.evaluate("pan", 2)));
        clip.loop = LoopMode::Once;
        CHECK(near(clip.evaluate("pan", 99), 0.15));
        auto baked = makeAnimClip("dimmer-pulse").bake("dimmer", 5);
        CHECK(baked.size() == 5 && near(baked[1], 1) && near(baked[2], 0));
        auto blended = blendClips(makeAnimClip("dimmer-pulse"), makeAnimClip("zoom-breath"), 0.5);
        CHECK(blended.validate().empty());
        CHECK(blended.evaluate("dimmer", 1) > 0.4);
        // pose application clamps + moves yoke/head, zoom rescales beam
        auto d = FixtureBuilder::fromTemplate("moving-head-spot", "A", "S", BuilderMode::Guided);
        auto pose = applyPose(*d, makeAnimClip("orbit-show"), 4);
        bool yokeMoved = false, headMoved = false;
        for (auto& p : pose.def.parts) {
            if (p.role == PartRole::Yoke) yokeMoved = std::abs(p.transform.rotationDeg.y) > 100;
            if (p.role == PartRole::Head) headMoved = std::abs(p.transform.rotationDeg.x) > 10;
        }
        CHECK(yokeMoved && headMoved);
        CHECK(pose.def.emitters[0].beamAngleDeg > d->emitters[0].beamAngleDeg);
        CHECK(!pose.channels.empty());
        AnimClip bad; bad.durationSec = 0;
        CHECK(!bad.validate().empty());
    }

    // ---- GLB import integration ----
    {
        CHECK(inferRoleFromName("Head_Lens") == PartRole::Lens);
        CHECK(inferRoleFromName("yoke_arm") == PartRole::Yoke);
        CHECK(inferRoleFromName("Base") == PartRole::Base);
        auto glb = lumen::modules::makeSyntheticGlb("head", {-0.15, 0, -0.15}, {0.15, 0.6, 0.15});
        auto rep = importGlb(glb);
        CHECK(rep.ok);
        CHECK(rep.unitGuess == "m");
        CHECK(!rep.proposal.parts.empty());
        CHECK(rep.proposal.parts[0].primitive == PrimitiveKind::CustomMesh);
        CHECK(rep.proposal.validate().empty());
        // mm-scale model auto-detected
        auto glbMm = lumen::modules::makeSyntheticGlb("body", {-150, 0, -150}, {150, 600, 150});
        auto repMm = importGlb(glbMm);
        CHECK(repMm.unitGuess == "mm" && near(repMm.detectedScale, 0.001));
        // garbage rejected
        auto repBad = importGlb({1, 2, 3});
        CHECK(!repBad.ok && !repBad.errors.empty());
        auto repJson = importGltfJson("{\"asset\":{\"version\":\"2.0\"},\"nodes\":[],\"meshes\":[]}");
        CHECK(!repJson.ok);
        // auto-scale to target height
        ImportOptions opts; opts.autoScaleToHeightM = true; opts.targetHeightM = 1.2;
        auto repScaled = importGlb(glb, opts);
        CHECK(near(repScaled.detectedScale, 2.0, 1e-9));
        // proposal feeds a builder session
        BuilderSession session(rep.proposal, BuilderMode::Advanced);
        CHECK(session.finalize().has_value());
    }

    // ---- AI hooks ----
    {
        auto p = describeToProposal("moving head beam 200W, 3 degree beam, pan 540 tilt 270, RGBW");
        CHECK(p.ok && p.templateId == "moving-head-beam");
        CHECK(p.confidence > 0.5 && p.confidence <= 0.99);
        CHECK(near(p.definition.powerW, 200));
        CHECK(near(p.definition.emitters[0].beamAngleDeg, 3));
        CHECK(near(p.definition.panRangeDeg, 540));
        CHECK(!p.explanation.empty() && !p.diffSummary.empty());
        auto bar = describeToProposal("LED bar with 12 pixel RGB");
        CHECK(bar.ok && bar.templateId == "led-bar");
        CHECK(bar.definition.emitters.size() == 12);
        CHECK(bar.definition.validate().empty());
        auto par = describeToProposal("static wash parcan for uplight");
        CHECK(par.ok && par.templateId == "led-par");
        auto none = describeToProposal("something shiny please");
        CHECK(!none.ok && !none.alternatives.empty());
        // apply = one undoable checkpoint
        auto session = BuilderSession::fromTemplate("led-par", "A", "P", BuilderMode::Quick);
        std::string err;
        CHECK(applyProposal(*session, p, &err));
        CHECK(session->definition().templateId == "moving-head-beam");
        CHECK(session->undo() && session->definition().templateId == "led-par");
        CHECK(!applyProposal(*session, none, &err));
        auto sug = suggestImprovements(p.definition);
        CHECK(!sug.empty()); // e.g. weight not set
    }

    // ---- perf budgets (generous CI-safe ceilings, printed) ----
    {
        PrimitiveParams sphere; sphere.kind = PrimitiveKind::Sphere;
        sphere.radiusM = 0.2; sphere.radialSegments = 64; sphere.rings = 32;
        double meshMs = benchMs([&] { auto m = generateMesh(sphere); (void)m.triangleCount(); }, 50);
        std::printf("perf mesh sphere64x32: %.3f ms/gen (budget 5)\n", meshMs);
        CHECK(meshMs < 5);
        std::vector<GeometryPart> many;
        for (int i = 0; i < 1000; ++i) {
            GeometryPart p; p.id = "p" + std::to_string(i);
            if (i) p.parentId = "p" + std::to_string(i - 1);
            p.transform.position = {0, 0.01, 0};
            many.push_back(p);
        }
        double hierMs = benchMs([&] { auto r = resolveWorld(many); (void)r.ok; }, 20);
        std::printf("perf hierarchy 1000-chain: %.3f ms (budget 20)\n", hierMs);
        CHECK(hierMs < 20);
        auto clip = makeAnimClip("orbit-show");
        auto d = FixtureBuilder::fromTemplate("moving-head-spot", "A", "S", BuilderMode::Guided);
        double poseMs = benchMs([&] { auto pose = applyPose(*d, clip, 1.3); (void)pose.channels.size(); }, 200);
        std::printf("perf pose eval: %.4f ms (budget 1)\n", poseMs);
        CHECK(poseMs < 1);
        double aiMs = benchMs([&] { auto p = describeToProposal("moving head wash 300W RGBW zoom"); (void)p.ok; }, 20);
        std::printf("perf ai describe: %.3f ms (budget 50)\n", aiMs);
        CHECK(aiMs < 50);
    }

    std::printf("fstudio: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}

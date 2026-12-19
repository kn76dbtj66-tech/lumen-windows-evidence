// render2 tests: numeric checks + benchmarks. No deps.
#include "lumen/render2/volumetric.hpp"
#include "lumen/render2/shadow_map.hpp"
#include "lumen/render2/material_probe.hpp"
#include "lumen/render2/camera_path.hpp"
#include "lumen/render2/render_queue.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
using namespace lumen::render2;
static int checks = 0, fails = 0;
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { ++fails; \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); } } while (0)
#define NEAR(a, b, tol, msg) CHECK(std::abs((a) - (b)) <= (tol), msg)
static double lum(ColorRgb c) { return 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b; }
static bool contains(const std::string& s, const std::string& w) {
    return s.find(w) != std::string::npos;
}
template <typename F> static double benchMs(const char* name, F&& fn) {
    auto t0 = std::chrono::steady_clock::now();
    fn();
    double ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - t0).count();
    std::printf("BENCH %-34s %8.2f ms\n", name, ms);
    return ms;
}

int main() {
    // ---------------------------------------------------------- volumetric
    BeamCone beam;
    beam.apex = {0, 6, 0}; beam.direction = {0, -1, 0};
    beam.lengthM = 6; beam.intensity = 1;
    {
        CHECK(beamRadiusAt(beam, 3) > beamCoreRadiusAt(beam, 3), "field wider than core");
        NEAR(beamRadiusAt(beam, 0), beam.startRadiusM, 1e-9, "radius at lens");
        double axis = beamShapeAt(beam, {0, 3, 0});
        double edge = beamShapeAt(beam, {0.6, 3, 0});
        CHECK(axis > edge && edge > 0, "core brighter than edge");
        CHECK(beamShapeAt(beam, {2, 3, 0}) == 0, "outside cone zero");
        CHECK(beamShapeAt(beam, {0, 7, 0}) == 0, "behind apex zero");
        CHECK(beamShapeAt(beam, {0, -1, 0}) == 0, "past truncation zero");
        CHECK(beamShapeAt(beam, {0, 5.5, 0}) > beamShapeAt(beam, {0, 1, 0}),
              "axial falloff");
        BeamCone noisy = beam; noisy.noiseAmount = 0.8;
        double n1 = beamShapeAt(noisy, {0.1, 3, 0.1}, 1.0);
        CHECK(n1 == beamShapeAt(noisy, {0.1, 3, 0.1}, 1.0), "noise deterministic");
        CHECK(valueNoise3({1.2, 3.4, 5.6}) >= 0 && valueNoise3({1.2, 3.4, 5.6}) <= 1,
              "noise range");
        auto prof = axialProfile(beam, 8);
        CHECK(prof.size() == 8 && prof.front() > prof.back(), "axial profile decays");
    }
    {
        auto hit = rayConeIntersect({0, 3, 10}, {0, 0, -1}, beam);
        CHECK(hit.hit && !hit.startsInside, "side ray hits cone");
        NEAR(hit.tExit - hit.tEnter, 2 * beamRadiusAt(beam, 3), 0.05, "chord = diameter");
        CHECK(!rayConeIntersect({5, 3, 10}, {0, 0, -1}, beam).hit, "missing ray");
        auto axial = rayConeIntersect({0, 10, 0}, {0, -1, 0}, beam);
        CHECK(axial.hit, "axial ray hits");
        NEAR(axial.tEnter, 4, 0.05, "axial enter at apex");
        NEAR(axial.tExit, 10, 0.05, "axial exit at truncation");
        auto inside = rayConeIntersect({0, 3, 0}, {1, 0, 0}, beam);
        CHECK(inside.hit && inside.startsInside && inside.tEnter < 1e-6,
              "ray starting inside");
        CHECK(!rayConeIntersect({0, 3, 10}, {0, 0, 1}, beam).hit, "ray away misses");
    }
    {
        VolumetricParams p; p.maxSteps = 48;
        auto r = integrateBeams({0, 3, 10}, {0, 0, -1}, 30, {beam}, p);
        CHECK(r.beamsHit == 1 && lum(r.inscatter) > 0.01, "inscatter positive");
        CHECK(r.transmittance < 1 && r.transmittance > 0, "extinction applied");
        CHECK(r.stepsUsed <= 48 && r.opticalDepth > 0, "step budget + optical depth");
        auto none = integrateBeams({0, 3, 10}, {0, 0, -1}, 30, {}, p);
        CHECK(none.transmittance == 1 && lum(none.inscatter) == 0, "no beams = clear");
        auto miss = integrateBeams({5, 3, 10}, {0, 0, -1}, 30, {beam}, p);
        CHECK(miss.beamsHit == 0 && miss.transmittance == 1, "missed beam = clear");
        // Forward scattering: same beam aimed toward the camera reads
        // brighter with positive anisotropy g than with negative g.
        BeamCone toward = beam; toward.apex = {0, 6, -4};
        toward.direction = {0, -0.7, 0.7}; toward.lengthM = 8;
        VolumetricParams pf = p; pf.anisotropyG = 0.6;
        VolumetricParams pb = p; pb.anisotropyG = -0.6;
        auto fwd = integrateBeams({0, 2, 10}, {0, 0, -1}, 30, {toward}, pf);
        auto back = integrateBeams({0, 2, 10}, {0, 0, -1}, 30, {toward}, pb);
        CHECK(fwd.beamsHit == 1 && lum(fwd.inscatter) > lum(back.inscatter),
              "HG forward scattering");
        // Shadowing the beam volume dims it.
        VolumetricParams sp = p; sp.shadowed = true;
        auto occ = std::vector<lumen::stage2::Occluder>{
            lumen::stage2::Occluder::sphere({0, 4.5, 0}, 1.2)};
        auto lit = integrateBeams({0, 3, 10}, {0, 0, -1}, 30, {beam}, sp);
        auto shd = integrateBeams({0, 3, 10}, {0, 0, -1}, 30, {beam}, sp, occ);
        CHECK(lum(shd.inscatter) < lum(lit.inscatter), "occluder dims volumetrics");
        // Colour carries through.
        BeamCone red = beam; red.color = {1, 0, 0};
        auto rr = integrateBeams({0, 3, 10}, {0, 0, -1}, 30, {red}, p);
        CHECK(rr.inscatter.r > 0 && rr.inscatter.g == 0, "beam colour preserved");
        // Beam selection under budget.
        std::vector<BeamCone> many(5, beam);
        for (int i = 0; i < 5; ++i) many[i].intensity = i + 1;
        auto top = selectTopBeams(many, {0, 3, 10}, 2);
        CHECK(top.size() == 2 && top[0] == 4 && top[1] == 3, "top beams by importance");
        auto mesh = buildBeamMesh(beam, 16, 5, {0, 3, 10});
        CHECK(mesh.vertices.size() == 80, "beam mesh vertices");
        CHECK(mesh.triangleCount() == 4 * 16 * 2, "beam mesh triangles");
        double aFirst = 0, aLast = 0;
        for (int i = 0; i < 16; ++i) aFirst += mesh.vertices[i].alpha;
        for (int i = 64; i < 80; ++i) aLast += mesh.vertices[i].alpha;
        CHECK(aFirst > aLast, "beam mesh alpha tapers");
        lumen::stage2::BeamSource src;
        src.position = {1, 5, 0}; src.beamAngleDeg = 10; src.fieldAngleDeg = 20;
        auto conv = beamConeFromSource(src, 9);
        NEAR(conv.beamHalfAngleDeg, 5, 1e-9, "source full->half angle");
        CHECK(conv.lengthM == 9, "source length");
    }

    // ---------------------------------------------------------- shadow maps
    {
        CHECK(boxTriangles({0,0,0}, {1,1,1}).size() == 12, "box 12 tris");
        CHECK(quadTriangles({0,0,0}, {1,0,0}, {0,0,1}, 2, 2).size() == 2, "quad 2 tris");
        CHECK(cylinderTriangles({0,0,0}, 0.3, 1.8, 12).size() == 36, "cylinder tris");
        ShadowCamera cam; cam.position = {0, 6, 0}; cam.direction = {0, -1, 0};
        cam.fovDeg = 60; cam.farM = 20;
        auto casters = boxTriangles({0, 3, 0}, {1, 1, 1});
        auto map = buildShadowMap(cam, casters, 256);
        CHECK(map.valid() && map.trianglesRasterized == 12, "shadow map rasterized");
        CHECK(map.coverageFraction() > 0.001 && map.coverageFraction() < 0.9,
              "shadow coverage sane");
        ShadowSampleParams hard; hard.pcfRadiusTexels = 0;
        CHECK(sampleVisibility(map, {0, 0, 0}, {0, 1, 0}, hard) < 0.05,
              "point under box shadowed");
        CHECK(sampleVisibility(map, {3, 0, 0}, {0, 1, 0}, hard) > 0.95,
              "point beside box lit");
        CHECK(sampleVisibility(map, {30, 0, 0}, {0, 1, 0}, hard) == 1,
              "outside map lit");
        ShadowSampleParams pcf; pcf.pcfRadiusTexels = 2;
        // Perspective magnification puts the shadow edge near x=1.2.
        double edgeVis = sampleVisibility(map, {1.18, 0, 0}, {0, 1, 0}, pcf);
        CHECK(edgeVis > 0 && edgeVis < 1, "PCF softens shadow edge");
        CHECK(sampleVisibilityPcss(map, {0, 0, 0}, {0, 1, 0}, 0.2, hard) < 0.2,
              "PCSS shadowed centre");
        CHECK(sampleVisibilityPcss(map, {3, 0, 0}, {0, 1, 0}, 0.2, hard) == 1,
              "PCSS lit point");
        CHECK(map.texelWorldSizeAt(10) > map.texelWorldSizeAt(5),
              "perspective texel grows with distance");
        // Translucent caster -> partial shadow.
        auto scrim = buildShadowMap(cam, boxTriangles({0,3,0}, {1,1,1}, 0, 0.5), 256);
        double vis = sampleVisibility(scrim, {0, 0, 0}, {0, 1, 0}, hard);
        NEAR(vis, 0.5, 0.05, "translucent caster partial shadow");
        // VSM.
        auto vsm = buildShadowMap(cam, casters, 256, true);
        CHECK(sampleVisibilityVsm(vsm, {0, 0, 0}, {0, 1, 0}) < 0.2, "VSM shadowed");
        CHECK(sampleVisibilityVsm(vsm, {3, 0, 0}, {0, 1, 0}) > 0.95, "VSM lit");
        // Orthographic.
        ShadowCamera ortho; ortho.projection = ShadowProjection::Orthographic;
        ortho.position = {0, 10, 0}; ortho.direction = {0, -1, 0};
        ortho.orthoHalfExtentM = 5; ortho.farM = 30;
        auto omap = buildShadowMap(ortho, casters, 256);
        CHECK(sampleVisibility(omap, {0, 0, 0}, {0, 1, 0}, hard) < 0.05, "ortho shadow");
        CHECK(sampleVisibility(omap, {3, 0, 0}, {0, 1, 0}, hard) > 0.95, "ortho lit");
        NEAR(omap.texelWorldSizeAt(1), omap.texelWorldSizeAt(20), 1e-12,
             "ortho texel constant");
        // Static/dynamic merge.
        auto empty = buildShadowMap(cam, {}, 256);
        auto merged = mergeShadowMaps(empty, map);
        CHECK(merged && sampleVisibility(*merged, {0,0,0}, {0,1,0}, hard) < 0.05,
              "merged overlay occludes");
        CHECK(!mergeShadowMaps(empty, buildShadowMap(cam, casters, 128)).has_value(),
              "merge rejects size mismatch");
        // Cube shadow.
        auto cube = buildCubeShadow({0, 0, 0}, boxTriangles({2,0,0}, {1,1,1}), 128, 20);
        CHECK(cube.valid(), "cube shadow built");
        CHECK(sampleCubeVisibility(cube, {4,0,0}, {-1,0,0}, hard) < 0.05,
              "cube shadow occluded");
        CHECK(sampleCubeVisibility(cube, {-4,0,0}, {1,0,0}, hard) > 0.95,
              "cube shadow lit opposite side");
        // Cascades.
        auto casc = buildCascades({0,-1,0}, {0,0,0}, {4, 12},
                                  boxTriangles({0,2,0}, {2,1,2}), 256);
        CHECK(casc.maps.size() == 2, "two cascades");
        CHECK(sampleCascadeVisibility(casc, {0,0,0}, {0,1,0}, 5, hard) < 0.05,
              "cascade shadow near");
        CHECK(sampleCascadeVisibility(casc, {3,0,0}, {0,1,0}, 5, hard) > 0.95,
              "cascade lit near");
        CHECK(sampleCascadeVisibility(casc, {0,0,0}, {0,1,0}, 25, hard) < 0.05,
              "cascade shadow far split");
        auto proj = projectToShadowMap(map, {0, 0, 0});
        CHECK(proj.inside, "projection inside");
        NEAR(proj.u, 0.5, 0.02, "projection centred u");
        NEAR(proj.depthM, 6, 1e-9, "projection depth");
    }

    // ---------------------------------------------------- materials / probes
    {
        auto presets = materialPresets();
        CHECK(presets.size() >= 10, "material presets");
        auto truss = findMaterialPreset("truss-aluminium");
        CHECK(truss && truss->metallic == 1, "truss preset metallic");
        CHECK(!findMaterialPreset("nope").has_value(), "unknown preset");
        Material bad; bad.roughness = 5; bad.metallic = -1; bad.name = "";
        CHECK(validateMaterial(bad).size() >= 3, "validation flags bad material");
        Material fixed = sanitizeMaterial(bad);
        CHECK(fixed.roughness <= 1 && fixed.metallic >= 0, "sanitize clamps");
        CHECK(ggxDistribution(1, 0.1) > ggxDistribution(1, 0.9), "GGX sharp peak");
        CHECK(ggxDistribution(0.5, 0.5) > 0, "GGX positive off-peak");
        auto fNormal = fresnelSchlick(1, {0.04, 0.04, 0.04});
        auto fGrazing = fresnelSchlick(0, {0.04, 0.04, 0.04});
        NEAR(fNormal.r, 0.04, 1e-9, "Fresnel at normal incidence");
        NEAR(fGrazing.r, 1, 1e-9, "Fresnel at grazing");
        Material metal; metal.albedo = {1, 0.2, 0.1}; metal.metallic = 1;
        metal.roughness = 0.3;
        NEAR(materialF0(metal).r, 1, 1e-9, "metal F0 = albedo");
        ColorRgb brdf = evaluateBrdf(metal, {0,1,0}, {0,1,0.2}, {0,1,-0.2});
        CHECK(brdf.r > brdf.b, "coloured metal reflection");
        Material matte; matte.albedo = {0.8, 0.8, 0.8}; matte.roughness = 0.9;
        CHECK(lum(evaluateBrdf(matte, {0,1,0}, {0,1,0}, {0,1,0})) > 0,
              "diffuse BRDF positive");
        CHECK(lum(evaluateBrdf(matte, {0,1,0}, {0,1,0}, {0,-1,0})) == 0,
              "light below surface = black");
        DirectLight point; point.type = DirectLight::Type::Point;
        point.position = {0, 3, 0}; point.intensity = 20;
        auto nearShade = shadePoint(matte, {0,0,0}, {0,1,0}, {0,1.6,4}, {point});
        DirectLight far = point; far.position = {0, 12, 0};
        auto farShade = shadePoint(matte, {0,0,0}, {0,1,0}, {0,1.6,4}, {far});
        CHECK(lum(nearShade) > lum(farShade) && lum(farShade) > 0,
              "inverse-square falloff");
        DirectLight spot; spot.type = DirectLight::Type::Spot;
        spot.position = {0, 6, 0}; spot.direction = {0,-1,0};
        spot.spotHalfAngleDeg = 10; spot.intensity = 50;
        CHECK(lum(shadePoint(matte, {0,0,0}, {0,1,0}, {0,1.6,4}, {spot})) > 0,
              "spot centre lit");
        CHECK(lum(shadePoint(matte, {4,0,0}, {0,1,0}, {0,1.6,4}, {spot})) == 0,
              "outside spot cone dark");
        Material emissive = matte; emissive.emissive = {0,1,0};
        emissive.emissiveIntensity = 2;
        CHECK(shadePoint(emissive, {0,0,0}, {0,1,0}, {0,1,4}, {}).g >= 2,
              "emissive term");
    }
    {
        auto dirs = fibonacciDirections(64);
        CHECK(dirs.size() == 64, "fibonacci count");
        NEAR(dirs[0].length(), 1, 1e-9, "fibonacci unit");
        // Constant environment: irradiance = pi * L in every direction.
        std::vector<std::pair<Vec3, ColorRgb>> samples;
        std::vector<double> weights;
        for (auto& d : dirs) {
            samples.push_back({d, {0.2, 0.3, 0.4}});
            weights.push_back(4 * 3.141592653589793 / dirs.size());
        }
        auto envProbe = bakeProbeFromSamples({0,0,0}, samples, weights);
        NEAR(envProbe.irradiance({0,1,0}).g, 3.14159265 * 0.3, 0.05,
             "constant env irradiance = pi L");
        NEAR(envProbe.averageRadiance().b, 0.4, 0.02, "average radiance");
        // Ambient-only probe.
        auto amb = bakeProbeFromLights({0,0,0}, {}, {0.1, 0.1, 0.1});
        NEAR(amb.irradiance({0,1,0}).r, 3.14159265 * 0.1, 1e-6, "ambient probe");
        NEAR(amb.irradiance({1,0,0}).r, amb.irradiance({0,1,0}).r, 1e-9,
             "ambient isotropic");
        // Light above -> up-facing brighter, dominant direction up.
        DirectLight above; above.type = DirectLight::Type::Point;
        above.position = {0, 4, 0}; above.intensity = 30;
        auto probe = bakeProbeFromLights({0,0,0}, {above}, {0.01,0.01,0.01});
        CHECK(probe.irradiance({0,1,0}).r > probe.irradiance({0,-1,0}).r,
              "probe directional irradiance");
        CHECK(probe.dominantDirection().y > 0.9, "probe dominant direction up");
        CHECK(contains(describeProbe(probe), "probe at"), "probe describe");
        // Grid.
        auto grid = buildProbeGrid({-4,0,-4}, {4,4,4}, 2, {above});
        CHECK(grid.valid() && grid.nx == 5 && grid.ny == 3, "probe grid dims");
        CHECK(grid.nearestProbe({0,0,0}) != nullptr, "nearest probe");
        ColorRgb irr = grid.sampleIrradiance({0,1,0}, {0,1,0});
        CHECK(irr.r > 0, "grid irradiance positive");
        ColorRgb irrOut = grid.sampleIrradiance({100,100,100}, {0,1,0});
        CHECK(irrOut.r >= 0, "grid clamps outside bounds");
        Material matte; matte.albedo = {0.8,0.8,0.8}; matte.roughness = 0.9;
        auto withProbe = shadePointWithProbe(matte, {0,0,0}, {0,1,0},
                                             {0,1.6,4}, {}, probe);
        CHECK(lum(withProbe) > 0, "shade with probe");
    }

    // ------------------------------------------------------------ cameras
    {
        Camera cam; cam.position = {0, 1.6, 12}; cam.target = {0, 1.5, 0};
        auto centre = projectPoint(cam, cam.target, 1920, 1080);
        CHECK(centre.inside && std::abs(centre.ndcX) < 0.01, "target projects centre");
        NEAR(centre.x, 960, 20, "target screen x");
        CHECK(projectPoint(cam, {0, 1.6, 20}, 1920, 1080).behind, "behind camera");
        Vec3 ray = rayDirectionThroughPixel(cam, 960, 540, 1920, 1080);
        Vec3 fwd = cameraBasis(cam).forward;
        CHECK(ray.dot(fwd) > 0.999, "centre ray = forward");
        Vec3 cornerRay = rayDirectionThroughNdc(cam, 1, 1);
        CHECK(cornerRay.dot(fwd) < ray.dot(fwd), "corner ray diverges");
        auto frustum = makeFrustum(cam);
        CHECK(frustum.containsPoint(cam.target), "frustum contains target");
        CHECK(frustum.intersectsSphere({0, 1.5, 0}, 1), "frustum sphere in front");
        CHECK(!frustum.intersectsSphere({0, 1.6, 30}, 1), "frustum sphere behind culled");
        CHECK(!frustum.intersectsSphere({50, 1.5, 0}, 1), "frustum sphere aside culled");
        auto corners = frustumCorners(cam);
        NEAR((corners[0] - cam.position).dot(fwd), cam.nearM, 1e-6, "near corner depth");
        NEAR((corners[7] - cam.position).dot(fwd), cam.farM, 1e-6, "far corner depth");
        Camera rolled = cam; rolled.rollDeg = 90;
        auto rb = cameraBasis(rolled);
        NEAR(rb.right.dot(cameraBasis(cam).up), 1, 0.01, "roll rotates basis");
    }
    {
        auto dolly = presetDollyIn({0,2,20}, {0,2,5}, {0,1.5,0}, 10);
        NEAR(dolly.sample(0).position.z, 20, 1e-9, "dolly start");
        NEAR(dolly.sample(10).position.z, 5, 1e-9, "dolly end");
        NEAR(dolly.sample(99).position.z, 5, 1e-9, "clamp past end");
        NEAR(dolly.pathLength(), 15, 0.1, "dolly path length");
        NEAR(dolly.sampleByDistance(7.5).position.z, 12.5, 0.2, "sample by distance");
        NEAR(dolly.sampleConstantSpeed(5).position.z, 12.5, 0.2, "constant speed mid");
        CHECK(dolly.speedAt(5) > 0, "speed positive");
        CHECK(applyEase(Ease::Hold, 0.5) == 0 && applyEase(Ease::Hold, 1) == 1,
              "hold ease");
        NEAR(applyEase(Ease::SmoothStep, 0.5), 0.5, 1e-9, "smoothstep midpoint");
        auto orbit = presetOrbit({0,1.5,0}, 10, 5, 20, 1);
        for (double t : {0.0, 5.0, 11.0, 17.0}) {
            Vec3 p = orbit.sample(t).position;
            double r = std::hypot(p.x, p.z);
            CHECK(r > 8.5 && r < 11.5, "orbit radius roughly constant");
        }
        NEAR(orbit.sample(20).position.x, orbit.sample(0).position.x, 0.5,
             "orbit loops");
        CameraPath ping = dolly; ping.loop = LoopMode::PingPong;
        NEAR(ping.sample(15).position.z, ping.sample(5).position.z, 1e-6,
             "pingpong mirrors");
        CameraPath messy; messy.keys = {
            {5, {0,0,5}, {0,0,0}, 200, 0, Ease::Linear},
            {0, {0,0,10}, {0,0,0}, 50, 0, Ease::Linear},
            {5, {1,0,5}, {0,0,0}, 50, 0, Ease::Linear}};
        auto clean = sanitizePath(messy);
        CHECK(clean.keys.size() == 2 && clean.keys[0].timeSec == 0, "sanitize sorts/dedupes");
        CHECK(clean.keys[1].fovDeg <= 170, "sanitize clamps fov");
        lumen::modules::Aabb keepOut;
        keepOut.expand(Vec3{-1,-1,-1}); keepOut.expand(Vec3{1,1,1});
        CameraPath bad; bad.keys = {{0, {0,0,0}, {0,0,0}, 50, 0, Ease::Linear}};
        auto issues = validatePath(bad, {keepOut});
        CHECK(issues.size() >= 2, "validate flags keep-out + target==position");
        CHECK(validatePath(dolly).empty(), "valid path no issues");
        ShakeParams shake; shake.amplitudeM = 0.05;
        Camera base; base.position = {0,1.6,12}; base.target = {0,1.5,0};
        auto s1 = applyShake(base, 1.3, shake);
        auto s2 = applyShake(base, 1.3, shake);
        CHECK(s1.position == s2.position, "shake deterministic");
        CHECK((s1.position - base.position).length() > 0, "shake moves camera");
        ShakeParams noShake; noShake.amplitudeM = 0; noShake.amplitudeDeg = 0;
        CHECK(applyShake(base, 1.3, noShake).position == base.position,
              "zero shake identity");
        for (auto& name : cameraPresetNames()) {
            auto preset = makeCameraPreset(name, {-6,0,-4}, {6,5,4}, 12);
            CHECK(preset && preset->keys.size() >= 2, "camera preset builds");
            CHECK(preset && validatePath(*preset).empty(), "camera preset valid");
        }
        CHECK(!makeCameraPreset("nope", {}, {}).has_value(), "unknown preset rejected");
        auto quad = layoutViewports(LayoutKind::Quad, 1920, 1080);
        CHECK(quad.size() == 4, "quad layout");
        for (auto& r : quad)
            CHECK(r.x + r.w <= 1920 && r.y + r.h <= 1080 && r.w > 0, "quad rects fit");
        CHECK(layoutViewports(LayoutKind::Single, 800, 600).size() == 1, "single layout");
        CHECK(layoutViewports(LayoutKind::PictureInPicture, 800, 600).size() == 2,
              "pip layout");
        CHECK(layoutViewports(LayoutKind::Triple, 800, 600).size() == 3, "triple layout");
    }

    // ------------------------------------------------- queue + quality
    {
        CHECK(qualityParams(QualityTier::Ultra).shadowMapSize >
              qualityParams(QualityTier::Potato).shadowMapSize, "tier shadow sizes");
        CHECK(qualityParams(QualityTier::Ultra).volumetricSteps >
              qualityParams(QualityTier::Low).volumetricSteps, "tier volumetric steps");
        CHECK(qualityTierFromString("pi") == QualityTier::Potato, "pi tier alias");
        CHECK(!qualityTierFromString("bogus").has_value(), "bad tier string");
        CHECK(stepTier(QualityTier::Ultra, 1) == QualityTier::Ultra, "tier step clamps");
        CHECK(lodForDistance(5) == 0 && lodForDistance(25) == 1 &&
              lodForDistance(80) == 2, "lod thresholds");
        CHECK(lodForDistance(25, 2.0) == 0, "lod bias keeps detail");
    }
    {
        Camera cam; cam.position = {0, 1.6, 12}; cam.target = {0, 1.5, 0};
        auto item = [](std::uint64_t id, DrawKind kind, Vec3 pos,
                       std::uint64_t mesh = 1, std::uint64_t mat = 1) {
            DrawItem d; d.id = id; d.kind = kind; d.boundsCenter = pos;
            d.meshId = mesh; d.materialId = mat; d.triangles = 1000;
            return d;
        };
        std::vector<DrawItem> items = {
            item(1, DrawKind::Opaque, {0, 1.5, 0}),
            item(2, DrawKind::Opaque, {1, 1.5, -2}),          // same mesh/mat
            item(3, DrawKind::Opaque, {0, 1.6, 30}),          // behind camera
            item(4, DrawKind::Transparent, {0, 1.5, 2}),
            item(5, DrawKind::Transparent, {0, 1.5, 6}),      // nearer transparent
            item(6, DrawKind::Beam, {0, 3, 0}),
            item(7, DrawKind::Overlay, {0, 1.6, 30}),         // overlay: no frustum cull
            item(8, DrawKind::Opaque, {-2, 1.5, 0}, 2, 9),
        };
        items[7].layerMask = 2; // will be layer-culled below via mask=1? no: set later
        items[7].layerMask = 1;
        DrawItem hidden = item(9, DrawKind::Opaque, {0, 1.5, 0});
        hidden.layerMask = 4;
        items.push_back(hidden);
        auto q = buildRenderQueue(items, cam, qualityParams(QualityTier::High), 1);
        CHECK(q.stats.submitted == 9, "queue submitted");
        CHECK(q.stats.culledFrustum == 1, "queue frustum cull");
        CHECK(q.stats.culledLayer == 1, "queue layer cull");
        CHECK(q.stats.queued == 7, "queue kept count");
        CHECK(q.transparent.size() == 2 &&
              q.transparent[0].item.id == 4 && q.transparent[1].item.id == 5,
              "transparent back-to-front");
        auto ordered = q.ordered();
        CHECK(ordered.front().item.kind == DrawKind::Opaque, "opaque first");
        CHECK(ordered.back().item.kind == DrawKind::Overlay, "overlay last");
        bool beamAfterTransparent = false;
        for (size_t i = 0; i + 1 < ordered.size(); ++i)
            if (ordered[i].item.kind == DrawKind::Transparent &&
                ordered[i + 1].item.kind == DrawKind::Beam)
                beamAfterTransparent = true;
        CHECK(beamAfterTransparent, "beams after transparent");
        CHECK(q.stats.instancedBatches >= 1, "instanced batch formed");
        CHECK(q.stats.triangles > 0 && q.stats.triangles <= 7000, "queue triangles");
        CHECK(contains(explainQueue(q), "queue:"), "explain queue");
        // Distance cull.
        QualityParams shortQ = qualityParams(QualityTier::Potato);
        shortQ.maxDrawDistanceM = 5;
        auto q2 = buildRenderQueue(items, cam, shortQ, 1);
        CHECK(q2.stats.culledDistance > 0, "distance cull");
        // Cost model + budget planner.
        FrameCostInput in; in.drawItems = 500; in.triangles = 800000;
        in.volumetricBeams = 64; in.shadowCastingLights = 8;
        double ultraMs = estimateFrameMs(in, qualityParams(QualityTier::Ultra));
        double potatoMs = estimateFrameMs(in, qualityParams(QualityTier::Potato));
        CHECK(ultraMs > potatoMs && potatoMs > 0, "cost model tier ordering");
        FrameCostInput more = in; more.volumetricBeams = 128;
        CHECK(estimateFrameMs(more, qualityParams(QualityTier::Ultra)) >= ultraMs,
              "more beams cost more (capped)");
        auto planBig = planFrameBudget(in, 1000);
        CHECK(planBig.tier == QualityTier::Ultra && planBig.fits, "big budget = ultra");
        auto planTiny = planFrameBudget(in, 0.1);
        CHECK(planTiny.tier == QualityTier::Potato && !planTiny.fits &&
              !planTiny.sheds.empty(), "tiny budget = potato + sheds");
        auto planMid = planFrameBudget(in, 16.7);
        CHECK(planMid.estimatedMs <= 16.7 || planMid.tier == QualityTier::Potato,
              "mid budget plan consistent");
        auto ci = costInputFromQueue(q, 1920, 1080, 10, 4);
        CHECK(ci.drawItems == q.stats.queued, "cost input from queue");
    }
    {
        QualityGovernor gov; gov.tier = QualityTier::High;
        for (int i = 0; i < 2000; ++i) gov.update(40); // overloaded
        CHECK(gov.totalChanges > 0, "governor reacts to overload");
        CHECK(gov.tier < QualityTier::High || gov.dynamicResScale < 1,
              "governor sheds quality");
        CHECK(gov.emaFrameMs > 30, "governor EMA tracks");
        QualityGovernor locked; locked.setTierManual(QualityTier::Ultra);
        for (int i = 0; i < 2000; ++i) locked.update(50);
        CHECK(locked.tier == QualityTier::Ultra && locked.totalChanges == 0,
              "manual lock pins tier");
        locked.unlock();
        for (int i = 0; i < 2000; ++i) locked.update(50);
        CHECK(locked.totalChanges > 0, "unlock resumes governing");
        QualityGovernor up; up.tier = QualityTier::Low;
        for (int i = 0; i < 4000; ++i) up.update(4); // lots of headroom
        CHECK(up.tier > QualityTier::Low, "governor upgrades with headroom");
        QualityGovernor steady; steady.tier = QualityTier::High;
        for (int i = 0; i < 2000; ++i) steady.update(15);
        CHECK(steady.totalChanges == 0, "governor stable near budget (hysteresis)");
        CHECK(steady.effectiveParams().resolutionScale <= 1.0, "effective params sane");
    }

    // ------------------------------------------------------------ bench
    {
        std::vector<BeamCone> beams;
        for (int i = 0; i < 32; ++i) {
            BeamCone b = beam;
            b.apex = {-8 + i * 0.5, 6, -2};
            b.color = {0.3 + 0.02 * i, 0.5, 1.0 - 0.02 * i};
            beams.push_back(b);
        }
        VolumetricParams p; p.maxSteps = 48;
        double sink = 0;
        double ms = benchMs("volumetric 256 rays x 32 beams", [&] {
            for (int i = 0; i < 256; ++i) {
                double x = -8 + i * 0.0625;
                auto r = integrateBeams({x, 2, 12}, {0, 0.1, -1}, 30, beams, p);
                sink += lum(r.inscatter);
            }
        });
        CHECK(sink > 0 && ms < 5000, "volumetric bench sane");
    }
    {
        std::vector<Triangle> casters;
        for (int i = 0; i < 200; ++i)
            appendTriangles(casters, boxTriangles(
                {-9.0 + (i % 20), 1 + (i / 20) * 0.4, -3.0 + (i % 5)},
                {0.6, 0.6, 0.6}, i * 7.0));
        ShadowCamera cam; cam.position = {0, 8, 6};
        cam.direction = {0, -0.8, -0.6}; cam.fovDeg = 70; cam.farM = 40;
        ShadowMap map;
        double ms = benchMs("shadow map 512, 2400 tris", [&] {
            map = buildShadowMap(cam, casters, 512);
        });
        CHECK(map.valid() && ms < 5000, "shadow bench sane");
        double vis = 0;
        benchMs("shadow sample 20k PCF", [&] {
            ShadowSampleParams p; p.pcfRadiusTexels = 1;
            for (int i = 0; i < 20000; ++i)
                vis += sampleVisibility(map, {-8 + (i % 160) * 0.1, 0,
                                              -4 + (i / 160) * 0.05},
                                        {0, 1, 0}, p);
        });
        CHECK(vis > 0, "shadow sampling bench sane");
    }
    {
        Camera cam; cam.position = {0, 2, 16}; cam.target = {0, 1.5, 0};
        std::vector<DrawItem> items;
        for (int i = 0; i < 10000; ++i) {
            DrawItem d; d.id = i;
            d.kind = i % 5 == 0 ? DrawKind::Beam
                   : i % 5 == 1 ? DrawKind::Transparent : DrawKind::Opaque;
            d.boundsCenter = {-10 + (i % 100) * 0.2, 1.0 + (i / 100) % 5,
                              -6 + (i % 40) * 0.2};
            d.meshId = i % 40; d.materialId = i % 25; d.triangles = 800;
            items.push_back(d);
        }
        RenderQueue q;
        double ms = benchMs("render queue 10k items", [&] {
            q = buildRenderQueue(items, cam, qualityParams(QualityTier::High));
        });
        CHECK(q.stats.queued > 5000 && ms < 2000, "queue bench sane");
        std::printf("  queue: %s\n", explainQueue(q).c_str());
    }
    {
        std::vector<DirectLight> lights;
        for (int i = 0; i < 24; ++i) {
            DirectLight l; l.type = DirectLight::Type::Spot;
            l.position = {-8 + i * 0.7, 6, 0}; l.direction = {0, -1, 0.2};
            l.intensity = 40; lights.push_back(l);
        }
        ProbeGrid grid;
        double ms = benchMs("probe grid bake 9x4x7, 24 lights", [&] {
            grid = buildProbeGrid({-8, 0, -6}, {8, 6, 6}, 2, lights);
        });
        CHECK(grid.valid() && ms < 2000, "probe bake bench sane");
        Material matte; matte.albedo = {0.8, 0.8, 0.8}; matte.roughness = 0.9;
        double sink = 0;
        benchMs("shade 20k points, 24 lights", [&] {
            for (int i = 0; i < 20000; ++i)
                sink += lum(shadePoint(matte, {-8 + (i % 160) * 0.1, 0, 0},
                                       {0, 1, 0}, {0, 1.6, 12}, lights));
        });
        CHECK(sink > 0, "shading bench sane");
    }

    std::printf("render2: %d checks, %d fails\n", checks, fails);
    return fails ? 1 : 0;
}

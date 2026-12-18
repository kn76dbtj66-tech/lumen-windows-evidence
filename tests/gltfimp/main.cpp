// LUMEN gltfimp tests — M8.06 glTF import depth. Standalone, stdlib only.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "lumen/gltfimp/gltfimp.hpp"
#include "lumen/gltfimp/gltfimp_c.h"

using namespace lumen::gltfimp;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        ++g_checks;                                                     \
        if (!(cond)) {                                                  \
            ++g_failures;                                               \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                               \
    } while (0)
static bool near(double a, double b, double eps = 1e-9) {
    return std::abs(a - b) < eps;
}
static bool nearVec(const Vec3& v, double x, double y, double z) {
    return near(v.x, x, 1e-6) && near(v.y, y, 1e-6) && near(v.z, z, 1e-6);
}

int main() {
    // --- demo venue: counts, hierarchy, bbox, validation ---
    ParseResult demo = parseDemo();
    CHECK(demo.ok);
    const Document& d = demo.document;
    CHECK(d.asset.version == "2.0");
    CHECK(d.scenes.size() == 1 && d.nodes.size() == 6 && d.meshes.size() == 3);
    CHECK(d.materials.size() == 3 && d.accessors.size() == 7);
    CHECK(d.cameras.size() == 1 && d.animations.size() == 1);
    CHECK(d.textures.size() == 1 && d.images.size() == 1 && d.samplerCount == 1);
    CHECK(d.rootNodes() == std::vector<int>{0});
    CHECK(d.nodes[1].parent == 0 && d.nodes[0].parent == -1);
    CHECK(d.nodeDepth(0) == 0 && d.nodeDepth(5) == 1 && d.maxDepth() == 1);
    CHECK(d.subtreeNodeCount(0) == 6 && d.subtreeNodeCount(2) == 1);
    CHECK(demo.report.errors() == 0);
    CHECK(demo.report.warnings() == 0);
    CHECK(demo.report.ok());
    CHECK(d.meshVertexCount() == 72 && d.meshTriangleCount() == 36);
    CHECK(d.sceneVertexCount() == 96 && d.sceneTriangleCount() == 48);
    BBox box = d.sceneBBox();
    CHECK(box.valid);
    CHECK(nearVec(box.min, -6.75, 0.0, -4.3));
    CHECK(nearVec(box.max, 6.75, 7.0, 4.0));
    CHECK(nearVec(box.size(), 13.5, 7.0, 8.3));
    CHECK(box.contains({0, 1, 0}) && !box.contains({0, 8, 0}));
    CHECK(near(d.meshBBox(1).size().y, 6.0));
    CHECK(nearVec(d.nodeWorldBBox(3).min, 6.25, 1.0, -0.25));
    CHECK(!d.nodeWorldBBox(5).valid);            // camera node: no mesh
    CHECK(nearVec(d.worldMatrix(4).translationPart(), 0, 1, -4.2));
    CHECK(d.materials[0].baseColorTexture == 0);
    CHECK(near(d.materials[1].metallicFactor, 0.9));
    CHECK(d.materials[2].doubleSided);
    CHECK(d.summaryText().find("48 triangles") != std::string::npos);

    // --- conversion plan: axis rotation + units ---
    ConversionPlan plan = makeConversionPlan(Unit::Meters, Unit::Meters);
    CHECK(near(plan.scale, 1.0) && near(plan.determinant, 1.0));
    CHECK(!plan.flipsWinding);
    CHECK(nearVec(plan.convertPoint({1, 2, 3}), 1, -3, 2));  // Y-up -> Z-up
    BBox stage = plan.convertBBox(box);
    CHECK(nearVec(stage.min, -6.75, -4.0, 0.0));
    CHECK(nearVec(stage.max, 6.75, 4.3, 7.0));
    CHECK(near(makeConversionPlan(Unit::Meters, Unit::Centimeters).scale, 100.0));
    CHECK(near(makeConversionPlan(Unit::Centimeters, Unit::Meters).scale, 0.01));
    CHECK(near(makeConversionPlan(Unit::Feet, Unit::Meters).scale, 0.3048));
    CHECK(near(makeConversionPlan(Unit::Meters, Unit::Feet).scale, 1.0 / 0.3048, 1e-6));
    CHECK(std::string(unitName(Unit::Millimeters)) == "mm");
    CHECK(plan.description.find("winding preserved") != std::string::npos);

    // --- summary encode/decode roundtrip + rejection ---
    Summary s = summarize(d, demo.report);
    CHECK(s.nodes == 6 && s.triangles == 48 && s.vertices == 96 && s.bboxValid);
    std::string encoded = encodeSummary(s);
    Summary back;
    std::string err;
    CHECK(decodeSummary(encoded, back, &err));
    CHECK(back == s);
    CHECK(!decodeSummary("nope\n", back, &err) && !err.empty());
    CHECK(!decodeSummary(encoded + "bogus=1\n", back));
    CHECK(!decodeSummary(encoded + "nodes=6\n", back));       // duplicate key
    std::string tampered = encoded;
    tampered.replace(tampered.find("nodes=6"), 7, "nodes=x");
    CHECK(!decodeSummary(tampered, back));
    CHECK(!decodeSummary("", back));

    // --- transforms: TRS rotation/scale, matrix node, nested world ---
    const char* trs = R"({
      "asset": {"version": "2.0"}, "scene": 0,
      "scenes": [{"nodes": [0]}],
      "nodes": [
        {"name": "Root", "translation": [10, 0, 0],
         "rotation": [0, 0, 0.7071067811865476, 0.7071067811865476],
         "children": [1, 2]},
        {"name": "Child", "mesh": 0, "translation": [1, 0, 0], "scale": [2, 1, 1]},
        {"name": "MatrixNode", "mesh": 0,
         "matrix": [1,0,0,0, 0,1,0,0, 0,0,1,0, 5,6,7,1]}
      ],
      "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "indices": 1}]}],
      "accessors": [
        {"componentType": 5126, "count": 3, "type": "VEC3",
         "min": [0,0,0], "max": [1,1,0]},
        {"componentType": 5123, "count": 3, "type": "SCALAR"}],
      "buffers": [{"byteLength": 64}],
      "bufferViews": [{"buffer": 0, "byteLength": 64}]
    })";
    ParseResult t = parse(trs);
    CHECK(t.ok);
    // Root rotates +90 deg about Z: child offset (1,0,0) -> (0,1,0) + (10,0,0).
    CHECK(nearVec(t.document.worldMatrix(1).translationPart(), 10, 1, 0));
    // Child world bbox: local x[0,1] scaled x2 then rotated to +Y.
    BBox childBox = t.document.nodeWorldBBox(1);
    CHECK(near(childBox.min.x, 9.0, 1e-6) && near(childBox.max.x, 10.0, 1e-6));
    CHECK(near(childBox.min.y, 1.0, 1e-6) && near(childBox.max.y, 3.0, 1e-6));
    // Matrix node is child of rotated root: translation (5,6,7) rotates to
    // (-6,5,7), then + root offset (10,0,0) = (4,5,7).
    CHECK(nearVec(t.document.worldMatrix(2).translationPart(), 4, 5, 7));
    CHECK(t.document.sceneTriangleCount() == 2);  // two instances of 1 tri
    CHECK(t.report.hasCode("buffer.embedded"));   // info, GLB-style buffer

    // --- primitive modes / accessor helpers ---
    CHECK(std::string(componentTypeName(5126)) == "FLOAT");
    CHECK(std::string(componentTypeName(9999)) == "UNKNOWN");
    CHECK(componentTypeBytes(5123) == 2 && componentTypeBytes(1) == 0);
    CHECK(typeComponentCount("VEC3") == 3 && typeComponentCount("MAT4") == 16);
    CHECK(typeComponentCount("NOPE") == 0);
    CHECK(std::string(primitiveModeName(5)) == "TRIANGLE_STRIP");
    Accessor acc;
    acc.componentType = 5126; acc.type = "VEC3"; acc.count = 24;
    CHECK(accessorByteSize(acc) == 288);
    const char* modes = R"({"asset": {"version": "2.0"},
      "meshes": [{"primitives": [
        {"attributes": {"POSITION": 0}, "mode": 5},
        {"attributes": {"POSITION": 0}, "mode": 6},
        {"attributes": {"POSITION": 0}, "mode": 1}]}],
      "accessors": [{"componentType": 5126, "count": 10, "type": "VEC3",
                     "min": [0,0,0], "max": [1,1,1]}]})";
    ParseResult mo = parse(modes);
    CHECK(mo.ok && mo.document.meshTriangleCount() == 16);  // 8 + 8 + 0 lines
    CHECK(mo.document.meshVertexCount() == 30);

    // --- validation: semantic errors are reported, not fatal ---
    const char* bad = R"({"asset": {},
      "scene": 5, "scenes": [{"nodes": [0, 99]}],
      "nodes": [{"mesh": 7, "children": [1, 1], "rotation": [0,0,0,2]},
                {"children": [0],
                 "matrix": [1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1],
                 "translation": [1,0,0], "scale": [0,-1,1]}],
      "meshes": [{"primitives": [{"attributes": {"POSITION": 9},
                   "indices": 0, "material": 3, "mode": 9}]}],
      "materials": [{"alphaMode": "GLOW",
                     "pbrMetallicRoughness": {"metallicFactor": 2}}],
      "accessors": [{"bufferView": 0, "componentType": 5126, "count": 100,
                     "type": "VEC3", "min": [5,0,0], "max": [1,1,1]}],
      "bufferViews": [{"buffer": 0, "byteOffset": 90, "byteLength": 50}],
      "buffers": [{"uri": "x.bin", "byteLength": 100}],
      "extensionsUsed": [], "extensionsRequired": ["ACME_magic"]})";
    ParseResult b = parse(bad);
    CHECK(b.ok);  // syntactically fine
    CHECK(!b.report.ok() && b.report.errors() >= 8);
    for (const char* code : {"asset.version.missing", "scene.range",
                             "scene.node.range", "node.mesh.range",
                             "node.transform.both", "node.hierarchy.cycle",
                             "node.parent.multiple", "primitive.attribute.range",
                             "primitive.material.range", "primitive.mode.range",
                             "material.alphaMode.invalid", "accessor.minmax.inverted",
                             "accessor.overflow.bufferView",
                             "bufferView.overflow.buffer",
                             "extensions.required.notUsed"})
        CHECK(b.report.hasCode(code));
    for (const char* code : {"node.rotation.notNormalized", "node.scale.zero",
                             "material.factor.range",
                             "extensions.required.unknown"})
        CHECK(b.report.hasCode(code));
    CHECK(b.report.toText().find("ERROR") != std::string::npos);

    // --- syntax errors + guards ---
    CHECK(!parse("").ok);
    CHECK(!parse("{").ok);
    CHECK(!parse(R"({"a": 1,})").ok);            // trailing comma
    CHECK(!parse(R"({"a": tru})").ok);
    CHECK(!parse("[1,2]").ok);                   // root must be object
    CHECK(!parse(R"({"a":1} extra)").ok);        // trailing data
    CHECK(!parse(R"({"a": "unterminated})").ok);
    CHECK(!parse(R"({"a": 01})").ok);
    ParseResult deep = parse(R"({"a":{"a":{"a":{"a":1}}}})", 1 << 20, 3);
    CHECK(!deep.ok && deep.error.find("deep") != std::string::npos);
    CHECK(!parse(std::string(100, ' '), 10).ok);  // size cap
    ParseResult esc = parse(
        "{\"asset\":{\"version\":\"2.0\",\"generator\":\"A\\u0042\\nC\"}}");
    CHECK(esc.ok && esc.document.asset.generator == "AB\nC");
    ParseResult num = parse(R"({"asset":{"version":"2.0"},
        "buffers":[{"byteLength":1e3}]})");
    CHECK(num.ok && num.document.buffers[0].byteLength == 1000);

    // --- C API ---
    CHECK(lumen_gltfimp_node_count(nullptr) == 0);
    lumen_gltfimp_destroy(nullptr);
    lumen_gltfimp_t* h = lumen_gltfimp_create();
    CHECK(h != nullptr);
    CHECK(lumen_gltfimp_has_document(h) == 0);
    CHECK(lumen_gltfimp_seed_demo(h) == 0);
    CHECK(lumen_gltfimp_has_document(h) == 1);
    CHECK(lumen_gltfimp_node_count(h) == 6 && lumen_gltfimp_mesh_count(h) == 3);
    CHECK(lumen_gltfimp_material_count(h) == 3);
    CHECK(lumen_gltfimp_accessor_count(h) == 7);
    CHECK(lumen_gltfimp_scene_count(h) == 1 && lumen_gltfimp_camera_count(h) == 1);
    CHECK(lumen_gltfimp_animation_count(h) == 1);
    CHECK(lumen_gltfimp_max_depth(h) == 1);
    CHECK(lumen_gltfimp_triangle_count(h) == 48);
    CHECK(lumen_gltfimp_vertex_count(h) == 96);
    CHECK(lumen_gltfimp_error_count(h) == 0 && lumen_gltfimp_warning_count(h) == 0);
    CHECK(lumen_gltfimp_bbox_valid(h) == 1);
    double mn[3] = {}, mx[3] = {};
    CHECK(lumen_gltfimp_bbox(h, mn, mx) == 0);
    CHECK(near(mn[0], -6.75) && near(mx[1], 7.0));
    char buf[4096];
    CHECK(lumen_gltfimp_summary(h, buf, sizeof buf) > 0);
    CHECK(std::strstr(buf, "48 triangles") != nullptr);
    CHECK(lumen_gltfimp_validation(h, buf, sizeof buf) > 0);
    CHECK(std::strstr(buf, "0 errors") != nullptr);
    CHECK(lumen_gltfimp_conversion(h, buf, sizeof buf) > 0);
    CHECK(std::strstr(buf, "stage bbox") != nullptr);
    CHECK(lumen_gltfimp_encode_summary(h, buf, sizeof buf) > 0);
    CHECK(lumen_gltfimp_decode_check(h, buf) == 0);
    CHECK(lumen_gltfimp_decode_check(h, "garbage") == -1);
    char tiny[8];
    CHECK(lumen_gltfimp_summary(h, tiny, sizeof tiny) == 7 && tiny[7] == '\0');
    CHECK(lumen_gltfimp_parse_text(h, "{bad") == -1);
    CHECK(lumen_gltfimp_has_document(h) == 0);
    CHECK(lumen_gltfimp_last_error(h, buf, sizeof buf) > 0);
    CHECK(lumen_gltfimp_parse_text(h, nullptr) == -1);
    lumen_gltfimp_clear(h);
    CHECK(lumen_gltfimp_node_count(h) == 0);
    lumen_gltfimp_destroy(h);

    std::printf("gltfimp: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}

// LUMEN gltfimp — M8.06 stage/venue 3D import, glTF depth (PARTIAL, w4).
// Original, dependency-free parser for a practical subset of glTF 2.0 JSON
// (the .gltf text form; binary GLB containers and external buffer/image
// payloads are inventoried, never loaded). It builds a model of scenes,
// nodes/hierarchy, meshes, materials, accessors, bufferViews, buffers,
// cameras, skins, animations and textures; derives bounding boxes from
// POSITION accessor min/max; runs a semantic validation report; and plans
// unit/axis conversion into LUMEN stage coordinates. No external assets,
// no rendering, no output path of any kind. C++20 stdlib only.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::gltfimp {

// ---------- math ----------
struct Vec3 {
    double x = 0.0, y = 0.0, z = 0.0;
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(double s) const { return {x * s, y * s, z * s}; }
    double length() const;
};

struct Quat { double x = 0.0, y = 0.0, z = 0.0, w = 1.0; double norm() const; };

// Row-major 4x4, column-vector convention: p' = M * p.
struct Mat4 {
    std::array<double, 16> m{};
    static Mat4 identity();
    double at(int r, int c) const { return m[static_cast<std::size_t>(r * 4 + c)]; }
    Vec3 transformPoint(const Vec3& p) const;
    Vec3 translationPart() const { return {at(0, 3), at(1, 3), at(2, 3)}; }
};
Mat4 multiply(const Mat4& a, const Mat4& b);            // a after b
Mat4 fromTRS(const Vec3& t, const Quat& q, const Vec3& s);
Mat4 fromColumnMajor(const std::array<double, 16>& cm); // glTF node.matrix

struct BBox {
    Vec3 min{}, max{};
    bool valid = false;
    Vec3 center() const { return (min + max) * 0.5; }
    Vec3 size() const { return valid ? max - min : Vec3{}; }
    double diagonal() const { return size().length(); }
    double volume() const { Vec3 s = size(); return s.x * s.y * s.z; }
    bool contains(const Vec3& p) const;
    void expand(const Vec3& p);
    void expand(const BBox& o);
    BBox transformed(const Mat4& m) const;  // 8-corner re-fit
};

// ---------- glTF model ----------
struct AssetInfo {
    std::string version, minVersion, generator, copyright;
};

struct Node {
    std::string name;
    int mesh = -1, camera = -1, skin = -1;
    std::vector<int> children;
    int parent = -1;                 // filled after parse (-1 = root/orphan)
    Vec3 translation{0, 0, 0};
    Quat rotation{};
    Vec3 scale{1, 1, 1};
    bool hasMatrix = false;
    std::array<double, 16> matrix{}; // column-major as stored in glTF
    bool hasTRS = false;             // any of translation/rotation/scale given
    std::size_t weightCount = 0;
    Mat4 localMatrix() const;
};

struct Primitive {
    std::vector<std::pair<std::string, int>> attributes; // semantic -> accessor
    int indices = -1;
    int material = -1;
    int mode = 4;                    // 4 = TRIANGLES
    int attribute(const std::string& semantic) const;    // accessor or -1
};

struct Mesh {
    std::string name;
    std::vector<Primitive> primitives;
    std::size_t weightCount = 0;
};

struct Material {
    std::string name;
    std::array<double, 4> baseColorFactor{1, 1, 1, 1};
    double metallicFactor = 1.0, roughnessFactor = 1.0;
    std::array<double, 3> emissiveFactor{0, 0, 0};
    std::string alphaMode = "OPAQUE";  // OPAQUE | MASK | BLEND
    double alphaCutoff = 0.5;
    bool doubleSided = false;
    int baseColorTexture = -1;
};

struct Accessor {
    int bufferView = -1;
    std::int64_t byteOffset = 0;
    int componentType = 0;           // 5120..5126
    std::int64_t count = 0;
    std::string type;                // SCALAR/VEC2/VEC3/VEC4/MAT2/MAT3/MAT4
    bool normalized = false;
    bool hasMinMax = false;
    std::vector<double> minValues, maxValues;
};

struct BufferView {
    int buffer = -1;
    std::int64_t byteOffset = 0, byteLength = 0;
    int byteStride = 0;              // 0 = tightly packed
    int target = 0;                  // 34962 array / 34963 element array
};

struct Buffer {
    std::int64_t byteLength = 0;
    std::string uri;                 // empty = GLB-embedded (inventoried only)
    bool isDataUri = false;
};

struct Scene {
    std::string name;
    std::vector<int> nodes;          // root node indices
};

struct Camera {
    std::string name, type;          // perspective | orthographic
    double yfov = 0.0, aspectRatio = 0.0, znear = 0.0, zfar = 0.0;
    double xmag = 0.0, ymag = 0.0;
};

struct Skin {
    std::string name;
    std::vector<int> joints;
    int inverseBindMatrices = -1, skeleton = -1;
};

struct Animation {
    std::string name;
    std::size_t channelCount = 0, samplerCount = 0;
    std::vector<int> channelTargetNodes;
    std::vector<int> samplerInputs, samplerOutputs;
};

struct Texture { int source = -1, sampler = -1; };
struct ImageInfo { std::string name, uri, mimeType; int bufferView = -1; };

// ---------- validation ----------
enum class Severity { Info, Warning, Error };
struct Issue {
    Severity severity = Severity::Info;
    std::string code;      // stable machine code, e.g. "node.mesh.range"
    std::string path;      // e.g. "nodes[3].mesh"
    std::string message;
};
struct ValidationReport {
    std::vector<Issue> issues;
    std::size_t count(Severity s) const;
    std::size_t errors() const { return count(Severity::Error); }
    std::size_t warnings() const { return count(Severity::Warning); }
    std::size_t infos() const { return count(Severity::Info); }
    bool ok() const { return errors() == 0; }
    bool hasCode(const std::string& code) const;
    std::string toText() const;
};

// ---------- unit / axis conversion ----------
// glTF: right-handed, +Y up, +Z toward viewer, units are metres.
// LUMEN stage: +X stage-right, +Y upstage (depth), +Z up.
// Mapping (x,y,z) -> (x,-z,y) is a proper rotation (det +1): triangle
// winding and handedness are preserved, no mirror needed.
enum class Unit { Meters, Centimeters, Millimeters, Feet, Inches };
double metersPerUnit(Unit u);
const char* unitName(Unit u);

struct ConversionPlan {
    Unit sourceUnit = Unit::Meters;  // assumed authoring unit (spec: metres)
    Unit targetUnit = Unit::Meters;
    double scale = 1.0;              // multiply source coords by this
    std::array<double, 9> axis{};    // row-major 3x3, before scale
    double determinant = 1.0;
    bool flipsWinding = false;
    std::string description;
    Vec3 convertPoint(const Vec3& p) const;
    BBox convertBBox(const BBox& b) const;
};
ConversionPlan makeConversionPlan(Unit sourceAssumed, Unit target);

// ---------- document ----------
struct Document {
    AssetInfo asset;
    int scene = -1;                  // default scene index (-1 = none given)
    std::vector<Scene> scenes;
    std::vector<Node> nodes;
    std::vector<Mesh> meshes;
    std::vector<Material> materials;
    std::vector<Accessor> accessors;
    std::vector<BufferView> bufferViews;
    std::vector<Buffer> buffers;
    std::vector<Camera> cameras;
    std::vector<Skin> skins;
    std::vector<Animation> animations;
    std::vector<Texture> textures;
    std::vector<ImageInfo> images;
    std::size_t samplerCount = 0;
    std::vector<std::string> extensionsUsed, extensionsRequired;
    std::vector<Issue> parseIssues;  // extraction-time type/shape problems

    bool empty() const { return nodes.empty() && meshes.empty() && scenes.empty(); }
    std::vector<int> rootNodes() const;        // default scene roots, else orphans
    int nodeDepth(int node) const;             // -1 invalid, 0 = root level
    int maxDepth() const;
    std::size_t subtreeNodeCount(int node) const;
    Mat4 worldMatrix(int node) const;          // identity if invalid/cyclic
    BBox meshBBox(int mesh) const;             // from POSITION accessor min/max
    BBox nodeWorldBBox(int node) const;        // own mesh only, world space
    BBox sceneBBox() const;                    // whole default scene, world space
    std::int64_t primitiveVertexCount(const Primitive& p) const;
    std::int64_t primitiveTriangleCount(const Primitive& p) const;
    std::int64_t meshVertexCount() const;      // sum over mesh definitions
    std::int64_t meshTriangleCount() const;
    std::int64_t sceneVertexCount() const;     // sum over node instances
    std::int64_t sceneTriangleCount() const;
    ValidationReport validate() const;
    std::string summaryText() const;
};

// ---------- parsing ----------
struct ParseResult {
    bool ok = false;                 // JSON syntactically parsed + extracted
    Document document;
    std::string error;               // syntax error text when !ok
    std::size_t errorPos = 0;        // byte offset of syntax error
    ValidationReport report;         // semantic validation (when ok)
};
// Limits guard against hostile files: input cap + nesting depth cap.
ParseResult parse(std::string_view json, std::size_t maxBytes = 64u << 20,
                  int maxDepth = 128);

// Synthetic original demo venue (stage deck, two trusses, back wall, FOH
// camera) as glTF JSON text — generated in code, no external asset.
std::string demoDocumentJson();
ParseResult parseDemo();

// ---------- summary encode/decode ----------
struct Summary {
    std::int64_t nodes = 0, meshes = 0, materials = 0, accessors = 0, scenes = 0;
    std::int64_t triangles = 0, vertices = 0;   // scene-instance counts
    std::int64_t errors = 0, warnings = 0;
    bool bboxValid = false;
    Vec3 bboxMin{}, bboxMax{};
    bool operator==(const Summary& o) const;
};
Summary summarize(const Document& doc, const ValidationReport& report);
std::string encodeSummary(const Summary& s);          // "gltfimp-summary/1" text
bool decodeSummary(std::string_view text, Summary& out, std::string* error = nullptr);

// ---------- naming helpers ----------
const char* componentTypeName(int componentType);
int componentTypeBytes(int componentType);            // 0 = unknown
int typeComponentCount(const std::string& type);      // 0 = unknown
const char* primitiveModeName(int mode);
std::int64_t accessorByteSize(const Accessor& a);     // packed size, 0 unknown

}  // namespace lumen::gltfimp

#pragma once
// FixtureStudio: fixture definition builder data model (quick/guided/advanced),
// parametric primitives, hierarchy/pivots, emitter/lens association, animated
// preview keyframes, and a GLB/glTF header parser+validator.
// Demo mode only; definitions are data, never physical output.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::modules {

enum class BuilderMode { Quick, Guided, Advanced };
enum class PrimitiveKind { Box, Cylinder, Sphere, Cone, Torus, Plane, CustomMesh };
enum class PartRole { Body, Yoke, Head, Lens, Emitter, Base, Accessory, Generic };

struct MaterialDef {
    std::string name = "matte-black";
    ColorRgb baseColor{0.08, 0.08, 0.09};
    double roughness = 0.7, metalness = 0.2, opacity = 1.0;
    bool emissive = false;
};

struct GeometryPart {
    std::string id;
    std::string parentId;                 // empty = root
    PartRole role = PartRole::Generic;
    PrimitiveKind primitive = PrimitiveKind::Box;
    Vec3 sizeM{0.3, 0.3, 0.3};            // parametric dimensions
    double radiusM = 0.0;                 // cylinder/sphere/cone/torus
    Transform transform{};
    Vec3 pivot{};                         // local pivot offset (e.g. tilt axis)
    std::string material;                 // MaterialDef name
    std::string meshRef;                  // for CustomMesh (e.g. glTF node name)
    [[nodiscard]] Aabb localBounds() const;
};

struct EmitterDef {
    std::string id;
    std::string partId;                   // part carrying the emitter
    std::string lensPartId;               // associated lens part (may be empty)
    Vec3 localPosition{};
    Vec3 direction{0, 0, 1};
    double beamAngleDeg = 15.0, fieldAngleDeg = 24.0;
    double colorTempK = 6500.0;
    int pixelIndex = -1;                  // -1 = main emitter
};

struct DmxAttributeDef {
    std::string name;                     // e.g. "Pan", "Dimmer", "ColorRGB_R"
    int bits = 8;                         // 8/16/24/32
    double rangeMin = 0, rangeMax = 1;    // physical range (deg, %, ...)
    std::string unit;
    double defaultValue = 0;              // normalized
};

struct FixtureDefinition {
    // identity
    std::string id, manufacturer, model, category; // category: beam/spot/wash/...
    std::string templateId;               // builder template used
    BuilderMode mode = BuilderMode::Guided;
    double weightKg = 0, powerW = 0;
    // geometry/materials/optics
    std::vector<GeometryPart> parts;
    std::vector<MaterialDef> materials;
    std::vector<EmitterDef> emitters;
    double panRangeDeg = 540, tiltRangeDeg = 270;
    double zoomMinDeg = 5, zoomMaxDeg = 40;
    // DMX
    std::vector<DmxAttributeDef> dmxAttributes;
    [[nodiscard]] int dmxFootprintChannels() const;
    [[nodiscard]] Aabb bounds() const;    // parts at rest transform
    [[nodiscard]] const GeometryPart* part(const std::string& id) const;
    [[nodiscard]] std::vector<std::string> validate() const; // empty = valid
    [[nodiscard]] std::string toJson() const;
    static std::optional<FixtureDefinition> fromJson(const std::string& text, std::string* error = nullptr);
};

// Builder: templates seed a definition; quick = template+identity only,
// guided adds geometry/optics steps, advanced allows full editing.
class FixtureBuilder {
public:
    static std::vector<std::string> templateIds();
    static std::optional<FixtureDefinition> fromTemplate(const std::string& templateId,
                                                         const std::string& manufacturer,
                                                         const std::string& model,
                                                         BuilderMode mode);
    // Guided steps (return false + error on invalid input)
    static bool setIdentity(FixtureDefinition& d, std::string manufacturer, std::string model,
                            std::string category, std::string* error = nullptr);
    static bool addPart(FixtureDefinition& d, GeometryPart part, std::string* error = nullptr);
    static bool addEmitter(FixtureDefinition& d, EmitterDef e, std::string* error = nullptr);
    static bool associateLens(FixtureDefinition& d, const std::string& emitterId,
                              const std::string& lensPartId, std::string* error = nullptr);
    static bool addDmxAttribute(FixtureDefinition& d, DmxAttributeDef a, std::string* error = nullptr);
    static bool setOptics(FixtureDefinition& d, double beamDeg, double fieldDeg,
                          double zoomMin, double zoomMax, std::string* error = nullptr);
};

// Animated preview: keyframes over named channels (pan/tilt/dimmer/zoom/...),
// linear or smoothstep interpolation, looping.
struct PreviewKeyframe { double timeSec = 0; std::string channel; double value = 0; };
struct PreviewClip {
    std::string name;
    double durationSec = 4.0;
    bool loop = true;
    bool smooth = true;
    std::vector<PreviewKeyframe> keys;
    [[nodiscard]] double evaluate(const std::string& channel, double timeSec, double fallback = 0) const;
    [[nodiscard]] std::vector<std::string> channels() const;
};
PreviewClip makePreviewClip(const std::string& name); // "pan-sweep","tilt-nod","dimmer-pulse","zoom-breath"

// ---- GLB / glTF ----
struct GltfNode { std::string name; int mesh = -1; std::vector<int> children; Vec3 translation{}; Vec3 scale{1,1,1}; };
struct GltfMesh { std::string name; int primitiveCount = 0; std::vector<int> materialIndices; };
struct GltfMaterial { std::string name; ColorRgb baseColor{1,1,1}; double opacity = 1; };
struct GltfInfo {
    bool ok = false;
    std::string error;
    std::string assetVersion, generator;
    std::vector<GltfNode> nodes;
    std::vector<GltfMesh> meshes;
    std::vector<GltfMaterial> materials;
    int accessorCount = 0, bufferViewCount = 0, sceneCount = 0;
    Aabb bbox; // from POSITION accessor min/max (node transforms applied for translation/scale)
    std::vector<std::string> warnings;
};
// Parse GLB binary container (header + JSON chunk; BIN chunk not decoded).
GltfInfo parseGlb(const std::vector<std::uint8_t>& bytes);
// Parse plain .gltf JSON text.
GltfInfo parseGltfJson(const std::string& text);
// Build a minimal synthetic GLB (for tests / placeholder export).
std::vector<std::uint8_t> makeSyntheticGlb(const std::string& nodeName, const Vec3& bboxMin, const Vec3& bboxMax);

} // namespace lumen::modules

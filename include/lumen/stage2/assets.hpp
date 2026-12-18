#pragma once
// LUMEN stage2 — parametric 3D asset library. Original procedural geometry
// (no vendor models), visualization only, demo mode.
#include "lumen/modules/common.hpp"
#include "lumen/stage2/stage.hpp"
#include "lumen/fixtures/matching.hpp"
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace lumen::stage2 {
using modules::Aabb;
using modules::ColorRgb;
using modules::Vec3;

enum class AssetKind { Beam, Spot, Wash, Par, Bar, Blinder, Strobe, Followspot,
                       Profile, Fresnel, Generic };
const char* toString(AssetKind k);
std::optional<AssetKind> assetKindFromString(const std::string& s);
enum class Lod { High, Medium, Low };

struct MeshPart { std::string name; std::uint32_t indexStart = 0, indexCount = 0;
  Vec3 pivot; ColorRgb color{0.2,0.2,0.24}; bool emissive = false; };
struct Mesh {
  std::vector<Vec3> positions, normals;
  std::vector<std::uint32_t> indices;
  std::vector<MeshPart> parts;
  std::map<std::string, Vec3> pivots; // named: base, pan, tilt, lens, hang...
  Aabb bounds;
  [[nodiscard]] size_t triangleCount() const { return indices.size()/3; }
  [[nodiscard]] size_t vertexCount() const { return positions.size(); }
  void recomputeBounds();
};

struct AssetParams {
  AssetKind kind = AssetKind::Spot;
  double widthM = 0.36, heightM = 0.62, depthM = 0.40; // overall envelope
  double lensDiameterM = 0.16;
  int pixelCount = 1;              // bar/blinder/matrix emitters
  double panDeg = 0, tiltDeg = 0;  // posed head (moving kinds)
  ColorRgb bodyColor{0.13,0.14,0.18};
  ColorRgb lensColor{0.65,0.85,1.0};
};
// Procedural mesh: base/yoke/head/lens (moving), can+yoke (par), bar+lens row,
// blinder cells, strobe box+reflector, followspot barrel+stand, etc.
// Local origin = mounting/hang point; lens faces +Z at pan=tilt=0.
Mesh generateAsset(const AssetParams& p, Lod lod = Lod::High);
AssetParams defaultAssetParams(AssetKind k);

struct AssetCatalogEntry { AssetKind kind; std::string name; AssetParams defaults;
  size_t trianglesHigh = 0, trianglesLow = 0; Vec3 sizeM; };
std::vector<AssetCatalogEntry> assetCatalog();

// Primitive builders (append into mesh, return part). Exposed for reuse/tests.
MeshPart appendBox(Mesh& m, const std::string& name, Vec3 center, Vec3 size,
                   ColorRgb color, double rotYDeg = 0, bool emissive = false);
MeshPart appendCylinder(Mesh& m, const std::string& name, Vec3 center, double radius,
                        double height, int segments, ColorRgb color,
                        Vec3 axis = {0,1,0}, bool capped = true, bool emissive = false);
MeshPart appendCone(Mesh& m, const std::string& name, Vec3 apex, Vec3 baseCenter,
                    double baseRadius, int segments, ColorRgb color, bool emissive = false);
MeshPart appendSphere(Mesh& m, const std::string& name, Vec3 center, double radius,
                      int widthSeg, int heightSeg, ColorRgb color, bool emissive = false);
MeshPart appendDisc(Mesh& m, const std::string& name, Vec3 center, double radius,
                    int segments, ColorRgb color, Vec3 normal = {0,0,1}, bool emissive = false);

// ------------------------------------------------------------------ export
std::string exportObj(const Mesh& m, const std::string& objectName = "lumen_asset");
// glTF 2.0 JSON with embedded base64 buffer (positions/normals/indices),
// one primitive per part, node per part translated to its pivot, extras
// carrying pivots + bounds. Self-contained, no external files.
std::string exportGltfJson(const Mesh& m, const std::string& objectName = "lumen_asset");
std::string base64Encode(const std::vector<std::uint8_t>& data);

// ---------------------------------------------------- smart matching glue
// Classify a fixture definition into an asset kind from categories/model/
// matrix/optics (keywords only; unknown -> Generic, never guessed brand data).
AssetKind classifyAsset(const fixtures::FixtureDefinition& def);
AssetKind classifyAssetText(const std::string& categoriesAndModel, int pixelCount,
                            double beamAngleDeg /*0=unknown*/);
// Params from a definition: physical dims (mm->m) when present and sane,
// lens from beam angle class, pixels from matrix/emitters.
AssetParams assetParamsFor(const fixtures::FixtureDefinition& def);
struct MatchedAsset { Mesh mesh; AssetParams params; std::string matchKind;
  bool isApproximate = false; std::string approximation; std::string sourceName; };
// Full pipeline: MatchResult -> parametric asset. Approximate matches stay
// flagged; a None match yields a Generic asset explicitly labelled as such.
MatchedAsset assetForMatch(const fixtures::MatchResult& match, Lod lod = Lod::Medium);

} // namespace lumen::stage2

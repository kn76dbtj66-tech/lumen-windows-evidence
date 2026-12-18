#pragma once
// S17.02 — Fixture 3D model library (original low-poly).
// Procedurally generated, original fixture meshes (no copied models,
// no GLB/vendor data): moving-head spot/wash/beam, PAR, profile, LED
// bar, blinder, strobe. Each model is a set of named parts
// (base/yoke/head/lens/...) with vertex/face meshes in metres, pivot
// points, beam origin/direction and pan/tilt ranges, in high/low LOD
// variants, with mesh validation, vertex-clustering decimation and
// JSON export/import. Deterministic: same family+LOD -> identical mesh.
// Planning/visualisation only, demo mode: no DMX/network output, and
// dimensions/masses are nominal originals, not manufacturer data.
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::fixmodel {

struct Vec3 { double x = 0, y = 0, z = 0; };  // metres, y up, +z = beam side
struct Face { int a = 0, b = 0, c = 0; };

enum class Lod { Low, High };

struct Part {
  std::string name;   // e.g. "base", "yoke-left", "head", "lens"
  std::string role;   // base | yoke | head | lens | body | detail
  Vec3 pivot{};       // rotation pivot of this part (model space)
  std::vector<Vec3> vertices;
  std::vector<Face> faces;
};

struct FixtureModel {
  std::string id;          // e.g. "lumen-spot-01"
  std::string family;      // registry key, e.g. "moving-head-spot"
  std::string displayName;
  Lod lod = Lod::High;
  Vec3 dimensionsM{};      // bounding-box extents (w,h,d), metres
  Vec3 bboxMin{}, bboxMax{};
  double massKg = 0;       // nominal, original estimate
  Vec3 beamOrigin{};       // lens centre, model space
  Vec3 beamDirection{0, 0, 1};  // normalised
  double beamAngleDeg = 0;
  Vec3 panPivot{}, tiltPivot{};
  double panMinDeg = 0, panMaxDeg = 0, tiltMinDeg = 0, tiltMaxDeg = 0;
  std::vector<Part> parts;
  std::size_t vertexCount() const;
  std::size_t faceCount() const;
};

struct Diagnostic { std::string code, message; };

// Registry: canonical family keys, in display order.
std::vector<std::string> families();
// Resolve aliases / patch profile names ("moving-head", "rgbw", "par64",
// "led-bar", ...) to a canonical family; "" when unknown.
std::string resolveFamily(const std::string& nameOrAlias);
// Generate a model. Unknown family -> empty model (parts empty).
FixtureModel generate(const std::string& familyOrAlias, Lod lod);

// Mesh validation: finite vertices, face indices in range, no
// degenerate faces, non-empty parts, bbox consistent with dimensions,
// beam direction normalised, pivots finite. Empty result = valid.
std::vector<Diagnostic> validate(const FixtureModel& m);
bool isValid(const FixtureModel& m);

// Vertex-clustering decimation: merge vertices sharing a grid cell of
// `cellM` metres, drop degenerate/duplicate faces, recompute bbox.
// cellM <= 0 returns the model unchanged.
FixtureModel decimate(const FixtureModel& m, double cellM);

// JSON export/import ("lumen-fixture-model" v1). Import validates and
// reports the first error; round-trip preserves geometry exactly at
// the printed precision (1e-6 m).
std::string toJson(const FixtureModel& m);
bool fromJson(const std::string& text, FixtureModel& out, std::string& error);
// Catalog summary JSON for every family (both LOD counts, dims, parts).
std::string catalogJson();
// FNV-1a hash of the exported JSON — determinism evidence.
std::uint64_t modelHash(const FixtureModel& m);

}  // namespace lumen::fixmodel

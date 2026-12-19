#pragma once
// LUMEN stage5 — 2D stage canvas wired to patch fixtures (M7.01),
// truss/venue geometry (M7.02) and venue/room builder (S16.02).
// The canvas owns one VenueInstance (walls/stage/FOH zones) and one
// TrussLayout, and one Placement per patched fixture (synced from the
// patch by fixture id; positions survive re-sync, vanished fixtures are
// dropped, new ones auto-place on the front truss / stage grid).
// place/move/rotate honour grid + angle snap and venue-bounds clamping;
// moving near a flown truss run hangs the fixture on it (y = trim).
// stageGraph() exports venue->zones, truss runs and fixture positions
// as nodes/edges for downstream consumers (visualizer, paperwork).
// Project persistence: toJson/fromJson + atomic file save/load of the
// whole stage section (venue, truss, grid, fixture meta + placements).
// PLANNING / VISUALIZATION ONLY (venue/truss disclaimers apply); demo
// mode, no physical output. Coordinates: metres, x right, y up,
// z toward audience, downstage edge z=0 (as venue.hpp).
#include "lumen/stage5/truss.hpp"
#include "lumen/stage5/venue.hpp"
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::stage5 {
// F1 loader cap: venue/truss canvas JSON; 16 MiB holds far more pieces
// than any real stage plan while bounding a crafted file.
inline constexpr std::uintmax_t kMaxCanvasFileBytes = 16u * 1024 * 1024;

struct CanvasFixture {           // mirror of a patched fixture (core patch)
  int id = 0;
  std::string name, profileId, modeName;
  int universe = 1, address = 1, footprint = 0;
};

struct Placement {
  int fixtureId = 0;
  Vec3 position{};               // world metres (y = hang/floor height)
  double yawDeg = 0;             // (-180,180]
  std::string hangRun;           // truss run name, "" = floor/stage
  bool placed = false;
};

struct SyncReport { int added = 0, removed = 0, kept = 0, total = 0; };

// Multi-select batch editing (Stage Designer): every op validates the
// WHOLE selection first (non-empty, unique, all on canvas, finite
// params) and only then mutates — a bad id rejects the batch atomically,
// nothing moves. Align/distribute need >=2 / >=3 fixtures. Results go
// through the same snap + venue clamp + hang-attach as moveFixture, so
// grid snap may quantize exact alignment (documented, by design).
enum class BatchOp { AlignLeft, AlignCenterX, AlignRight,
                     AlignBack, AlignCenterZ, AlignFront,
                     DistributeX, DistributeZ,
                     MirrorX, MirrorZ, Nudge, RotateGroup };
bool batchOpFromString(const std::string& name, BatchOp* out);

struct GraphNode { std::string id, kind, label; Vec3 position; };
struct GraphEdge { std::string from, to, kind; };
struct StageGraph {
  std::vector<GraphNode> nodes;
  std::vector<GraphEdge> edges;
  const GraphNode* node(const std::string& id) const;
  std::string toJson() const;
};

class StageCanvas {
 public:
  StageCanvas();  // proscenium venue + box truss sized to the stage

  // ---- venue/room builder (S16.02): rebuild walls/stage/FOH zones.
  // kind accepts EN+IT names (venueKindFromString); non-positive sizes
  // keep the template default. Placements are re-clamped to new bounds.
  bool setVenue(const std::string& kind, double stageWidthM = 0,
                double stageDepthM = 0, double roomWidthM = 0,
                double roomDepthM = 0, double ceilingHeightM = 0,
                double fohDistanceM = 0);
  // ---- truss geometry (M7.02): rebuild layout; hang refs to vanished
  // runs are cleared (fixture drops to stage height, position kept).
  bool setTruss(const std::string& kind, double widthM = 0,
                double depthM = 0, double trimHeightM = 0);

  // ---- patch wiring: reconcile placements with the patched fixtures.
  SyncReport syncPatch(const std::vector<CanvasFixture>& fixtures);

  // ---- canvas editing (M7.01): snap + clamp + hang-attach.
  bool moveFixture(int fixtureId, double xM, double zM);
  bool rotateFixture(int fixtureId, double yawDeg);
  bool hangFixture(int fixtureId, const std::string& runName,
                   double distAlongM);
  // Evenly hang every fixture on a run (hangPointsAlong); returns count.
  int distributeOnRun(const std::string& runName);
  // Batch transform over an explicit selection; dx/dz used by Nudge
  // (metres) and RotateGroup (dx = yaw delta deg about the centroid,
  // fixture yaw follows). Mirror reflects about the selection centroid
  // axis and mirrors yaw. Returns fixtures moved, 0 = rejected
  // (lastError says why, canvas untouched).
  int batchTransform(const std::vector<int>& fixtureIds, BatchOp op,
                     double dx = 0, double dz = 0);
  // Spatial selection queries (rubber-band / lasso in the Stage
  // Designer): pure queries over placed fixtures, sorted by id, no
  // placement/history mutation — the result feeds batchTransform.
  // Rect corners may arrive in any drag direction; edges inclusive.
  // Polygon is a freeform lasso: >=3 finite points (cap 4096),
  // even-odd fill (self-intersecting paths select by parity),
  // boundary counts as inside. Invalid input returns empty and sets
  // lastError; a valid query with no hits returns empty, error clear.
  std::vector<int> selectInRect(double x0, double z0, double x1, double z1);
  std::vector<int> selectInPolygon(
      const std::vector<std::pair<double, double>>& pointsXZ);
  // Undo/redo of placement edits (move/rotate/hang/distribute/batch),
  // snapshot stack capped at 64, labelled. Venue/truss rebuild, patch
  // removal and project load clear history (placements would no longer
  // match the geometry they were recorded against).
  bool undo(); bool redo();
  bool canUndo() const { return !undo_.empty(); }
  bool canRedo() const { return !redo_.empty(); }
  std::string undoLabel() const { return undo_.empty() ? "" : undo_.back().label; }
  std::string redoLabel() const { return redo_.empty() ? "" : redo_.back().label; }
  size_t undoDepth() const { return undo_.size(); }
  size_t redoDepth() const { return redo_.size(); }
  void setGrid(double gridM, bool enabled, double angleStepDeg = 15);
  // Grid line positions (x lines, z lines) inside venue bounds, capped.
  std::vector<double> gridLinesX() const;
  std::vector<double> gridLinesZ() const;
  double snapValue(double v) const;   // grid snap (identity if disabled)
  double snapYaw(double deg) const;   // angle snap + normalize

  // ---- stage graph: positions feed downstream consumers.
  StageGraph stageGraph() const;
  // Diagnostics: truss-vs-venue validation + unplaced/out-of-bounds.
  std::vector<std::string> diagnostics() const;

  // ---- project persistence (stage section).
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  bool saveToFile(const std::string& path, std::string* error = nullptr) const;
  bool loadFromFile(const std::string& path, std::string* error = nullptr);
  // Full QML-facing state: venue zones, truss runs, placements, grid,
  // graph summary, diagnostics, disclaimer.
  std::string stateJson() const;

  const VenueInstance& venue() const { return venue_; }
  const TrussLayout& truss() const { return truss_; }
  const std::map<int, CanvasFixture>& fixtures() const { return fixtures_; }
  const std::map<int, Placement>& placements() const { return placements_; }
  const Placement* placement(int fixtureId) const;
  double gridM() const { return gridM_; }
  bool snapEnabled() const { return snap_; }
  double angleStepDeg() const { return angleStep_; }
  const std::string& lastError() const { return error_; }

 private:
  struct HistoryEntry { std::string label;
                        std::map<int, Placement> placements; };
  void pushHistory(const std::string& label);
  void clearHistory() { undo_.clear(); redo_.clear(); }
  void applyMove(Placement& p, double xM, double zM);  // snap/clamp/hang
  void rebuildDefaultTruss();
  void clampPlacement(Placement& p) const;
  double floorHeightAt(double x, double z) const;  // stage top or 0
  Vec3 autoPlace(int index, int total) const;      // front truss / grid

  VenueInstance venue_;
  TrussLayout truss_;
  std::map<int, CanvasFixture> fixtures_;
  std::map<int, Placement> placements_;
  double gridM_ = 0.25;
  bool snap_ = true;
  double angleStep_ = 15;
  std::string error_;
  std::vector<HistoryEntry> undo_, redo_;
};

} // namespace lumen::stage5

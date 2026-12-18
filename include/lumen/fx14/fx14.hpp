#pragma once
// LUMEN fx14 — spatial intelligence & constrained choreography (depth 14).
// Model layer only (demo-safe: pure computation, no output of any kind).
// fx13 synthesises from space/rhythm/physics with fixtures assumed upright.
// fx14 knows fixtures are MOUNTED, shapes have VOLUME, rigs have TOPOLOGY
// and movement has LIMITS:
//   * Orientation — yaw/pitch/roll mounts (tilted truss, floor, side):
//     rotation matrices, oriented pan/tilt aiming and its exact inverse.
//   * SDF volumes — sphere/box/capsule/torus/plane signed-distance shapes
//     with union/intersect/subtract/smooth-min, sampled over a layout as
//     solid / shell / glow looks, optionally colourised (fx13 palette).
//   * Voronoi cells — drifting seeded sites, F1/F2 distances, edge glow
//     (F2-F1), per-cell colour; the stained-glass look.
//   * Rig graph — kNN/radius neighbour graph, Dijkstra shortest paths,
//     Prim minimum spanning tree, heat diffusion and wavefront arrival
//     over the graph, chase order along the tree (DFS).
//   * Assignment — Hungarian optimal fixture->target matching (rectangular,
//     padded), greedy baseline for comparison, and an assigned-aim bake
//     with periodic re-assignment + hysteresis so fixtures do not swap
//     targets on every frame.
//   * Paths — Catmull-Rom splines (open/closed) with arc-length
//     reparameterisation: constant-speed travelling targets, tangents.
//   * Constraints — keep-out volumes (sphere/box) a target is projected
//     out of, minimum beam-separation relaxation, and an allocation-free
//     velocity/acceleration limiter bank for pan/tilt (motor honesty),
//     also applicable to a whole bake.
//   * Cloth — verlet membrane (pins, gravity, wind, constraint iterations)
//     sampled bilinearly onto fixtures; step() allocates nothing.
// Everything is deterministic (splitmix64, no <random>). NaN means "not
// driven" and is preserved where a function consumes a bake. Positions are
// metres, right-handed (fx13): x stage-right, y up, z toward the audience.
// Angles in degrees unless a name says Rad.
#include "lumen/fx13/fx13.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::fx14 {

using fx2::AttributeId;
using fx2::Issue;
namespace attr = fx2::attr;
namespace fx9 = lumen::fx9;
namespace fx13 = lumen::fx13;
using fx13::Layout13;
using fx13::Palette13;
using fx13::Vec3;

inline constexpr double kPerfBudgetClothMs = 2.0;    // 33x33 cloth step
inline constexpr double kPerfBudgetSdfMs = 250.0;    // 256 fx x 1800 fr
inline constexpr double kPerfBudgetHungarianMs = 5.0; // 64x64 assignment
inline constexpr int kMaxFrames14 = 36000;           // 20 min @ 30 fps
inline constexpr int kMaxGraphNodes = 4096;
inline constexpr int kMaxAssign = 256;
inline constexpr int kMaxClothSide = 129;

// ------------------------------------------------------------- orientation
// Mount orientation as intrinsic yaw->pitch->roll (degrees). Identity =
// fx13 upright fixture: pan 0.5 faces +z, tilt 0.5 horizontal, >0.5 up.
// Yaw rotates about +y (toward +x), pitch about +x (nose down positive,
// so pitch=90 hangs pointing at the floor), roll about the beam axis +z.
struct Mount14 {
    double yawDeg = 0, pitchDeg = 0, rollDeg = 0;
    bool operator==(const Mount14&) const = default;
};
struct Mat3 {
    double m[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};  // row-major
    bool operator==(const Mat3&) const = default;
};
// R = Ry(yaw) * Rx(pitch) * Rz(roll): local (fixture) -> world.
[[nodiscard]] Mat3 mountMatrix(const Mount14& mount) noexcept;
[[nodiscard]] Mat3 transpose14(const Mat3& a) noexcept;
[[nodiscard]] Vec3 applyMat(const Mat3& a, Vec3 v) noexcept;
[[nodiscard]] Mat3 multiplyMat(const Mat3& a, const Mat3& b) noexcept;
[[nodiscard]] double determinant14(const Mat3& a) noexcept;

struct OrientedFixture14 {
    fx13::FixturePos13 base;   // position + pan/tilt travel + home heading
    Mount14 mount;
    bool operator==(const OrientedFixture14&) const = default;
};
using OrientedLayout14 = std::vector<OrientedFixture14>;
[[nodiscard]] OrientedLayout14 orientLayout(const Layout13& layout,
                                            const Mount14& mount);
// Pan/tilt aiming an oriented fixture at a world target. The world
// direction is rotated into the fixture frame first, then fx13's aim
// convention applies (panHomeDeg still honoured in the local frame).
[[nodiscard]] fx13::Aim13 aimOriented(const OrientedFixture14& fixture,
                                      Vec3 target) noexcept;
// Exact inverse: world beam direction for normalised pan/tilt (unit vec).
// aimOriented(f, f.base.pos + dir*d) returns the same pan/tilt when the
// aim is inside travel (proven in tests, incl. rolled mounts).
[[nodiscard]] Vec3 beamDirection14(const OrientedFixture14& fixture,
                                   double pan01, double tilt01) noexcept;
// Angle (degrees) between two fixtures' beams at given pan/tilt pairs.
[[nodiscard]] double beamSeparationDeg(const OrientedFixture14& a, double panA,
                                       double tiltA,
                                       const OrientedFixture14& b, double panB,
                                       double tiltB) noexcept;

// --------------------------------------------------------------------- SDF
enum class SdfKind14 { Sphere, Box, Capsule, Torus, Plane };
[[nodiscard]] std::string_view sdfKindName(SdfKind14 k) noexcept;
[[nodiscard]] bool sdfKindFromName(std::string_view name, SdfKind14& out) noexcept;
struct SdfShape14 {
    SdfKind14 kind = SdfKind14::Sphere;
    Vec3 centre{};                 // sphere/box/torus centre; capsule start
    Vec3 end{0, 2, 0};             // capsule end
    Vec3 halfExtents{1, 1, 1};     // box
    Vec3 normal{0, 1, 0};          // plane (normalised internally)
    double radius = 1.0;           // sphere/capsule/torus tube
    double ringRadius = 2.0;       // torus ring (in x-z plane, axis +y)
    bool operator==(const SdfShape14&) const = default;
};
// Signed distance: negative inside, 0 on surface, positive outside.
[[nodiscard]] double sdfDistance(const SdfShape14& shape, Vec3 p) noexcept;
enum class SdfOp14 { Union, Intersect, Subtract, SmoothUnion };
[[nodiscard]] std::string_view sdfOpName(SdfOp14 o) noexcept;
[[nodiscard]] bool sdfOpFromName(std::string_view name, SdfOp14& out) noexcept;
// Combine two distances. Subtract = a minus b. SmoothUnion blends with
// radius k (k<=0 degrades to Union).
[[nodiscard]] double sdfCombine(double a, double b, SdfOp14 op,
                                double smoothK = 0.5) noexcept;

enum class SdfLook14 { Solid, Shell, Glow };
[[nodiscard]] std::string_view sdfLookName(SdfLook14 l) noexcept;
[[nodiscard]] bool sdfLookFromName(std::string_view name, SdfLook14& out) noexcept;
struct SdfConfig14 {
    SdfShape14 a;                       // primary shape
    SdfShape14 b;                       // secondary (when useB)
    bool useB = false;
    SdfOp14 op = SdfOp14::Union;
    double smoothK = 0.5;
    SdfLook14 look = SdfLook14::Shell;
    double softnessM = 0.6;             // falloff width around the surface
    Vec3 velocity{};                    // m/s drift of both shapes
    Vec3 orbitCentre{};                 // orbit around this (y axis) if set
    double orbitDegPerSec = 0.0;
    AttributeId attribute = attr::Dimmer;
    bool colorize = false;              // RGB from palette by distance
    Palette13 palette;                  // empty + colorize -> fx13 "Neon"
    bool operator==(const SdfConfig14&) const = default;
};
[[nodiscard]] std::vector<Issue> validateSdfConfig(const SdfConfig14& cfg);
// Combined signed distance of the config at a point/time (drift+orbit).
[[nodiscard]] double sdfConfigDistance(const SdfConfig14& cfg, Vec3 p,
                                       double timeSec) noexcept;
// Look value in [0,1]: Solid = inside, Shell = band on surface,
// Glow = exp falloff outside (and full inside).
[[nodiscard]] double sdfSample(const SdfConfig14& cfg, Vec3 p,
                               double timeSec) noexcept;
struct BakeResult14 {
    bool ok = false;
    std::vector<Issue> issues;
    fx9::BakedShow9 baked;
};
[[nodiscard]] BakeResult14 renderSdfBake(const Layout13& layout, int frames,
                                         double fps, const SdfConfig14& cfg);
[[nodiscard]] std::vector<std::pair<std::string, SdfConfig14>>
factorySdfPresets();
[[nodiscard]] bool sdfPresetByName(std::string_view name, SdfConfig14& out);

// ----------------------------------------------------------------- voronoi
struct VoronoiConfig14 {
    int sites = 12;
    std::uint64_t seed = 1;
    Vec3 boundsMin{-6, 0, -3};
    Vec3 boundsMax{6, 8, 3};
    double driftM = 0.8;        // sinusoidal site wander amplitude (m)
    double driftHz = 0.05;
    double edgeWidthM = 0.35;   // F2-F1 below this = bright edge
    bool edgesOnly = false;     // false: cells filled, edges brighter
    bool colorize = true;       // per-cell palette colour
    Palette13 palette;          // empty + colorize -> fx13 "Ultraviolet"
    AttributeId attribute = attr::Dimmer;
    bool operator==(const VoronoiConfig14&) const = default;
};
[[nodiscard]] std::vector<Issue> validateVoronoiConfig(const VoronoiConfig14& cfg);
// Site positions at a time (deterministic by seed; drift is sinusoidal
// per site/axis with seeded phases, so motion is smooth and looping-ish).
[[nodiscard]] std::vector<Vec3> voronoiSites(const VoronoiConfig14& cfg,
                                             double timeSec);
struct VoronoiSample14 {
    int cell = -1;      // nearest site index
    double f1 = 0;      // distance to nearest
    double f2 = 0;      // distance to second nearest
    double edge = 0;    // 1 on a cell border, 0 deep inside a cell
    double value = 0;   // look value in [0,1]
};
[[nodiscard]] VoronoiSample14 voronoiSample(const VoronoiConfig14& cfg,
                                            std::span<const Vec3> sites,
                                            Vec3 p) noexcept;
[[nodiscard]] BakeResult14 renderVoronoiBake(const Layout13& layout, int frames,
                                             double fps,
                                             const VoronoiConfig14& cfg);
[[nodiscard]] std::vector<std::pair<std::string, VoronoiConfig14>>
factoryVoronoiPresets();
[[nodiscard]] bool voronoiPresetByName(std::string_view name,
                                       VoronoiConfig14& out);

// --------------------------------------------------------------- rig graph
struct Graph14 {
    int nodes = 0;
    // adjacency[i] = (neighbour, weight=distance m), sorted by neighbour.
    std::vector<std::vector<std::pair<int, double>>> adjacency;
    [[nodiscard]] int edgeCount() const noexcept;  // undirected edges
    [[nodiscard]] bool connected() const;          // all nodes reachable
};
// k nearest neighbours per node (undirected union), k clamped to nodes-1.
[[nodiscard]] Graph14 knnGraph(const Layout13& layout, int k);
// All pairs within radiusM (inclusive). radius<=0 -> no edges.
[[nodiscard]] Graph14 radiusGraph(const Layout13& layout, double radiusM);
struct Path14 {
    bool reachable = false;
    double distance = 0;          // metres along the graph
    std::vector<int> nodes;       // source..target inclusive
};
[[nodiscard]] Path14 shortestPath(const Graph14& g, int source, int target);
// Distances from source to all nodes (inf = unreachable), Dijkstra.
[[nodiscard]] std::vector<double> graphDistances(const Graph14& g, int source);
struct Mst14 {
    std::vector<std::pair<int, int>> edges;  // (parent, child), Prim order
    double totalWeight = 0;
    int components = 0;  // >1 when the graph is disconnected (forest)
};
[[nodiscard]] Mst14 minimumSpanningTree(const Graph14& g, int root = 0);
// DFS preorder over the MST (chase order visiting every fixture once).
[[nodiscard]] std::vector<int> mstChaseOrder(const Graph14& g, int root = 0);
// Heat diffusion on the graph: symmetric edge flux down the gradient,
// `rate` in (0,1] per step (internally scaled by 1/max-degree for
// stability); total heat is conserved exactly and the field converges
// to the uniform mean.
[[nodiscard]] std::vector<double> diffuseGraph(const Graph14& g,
                                               std::span<const double> initial,
                                               double rate, int steps);
// Render diffusion as a bake: seeds are fixtures starting at 1, the look
// blooms across the rig topology. One diffusion step per frame.
[[nodiscard]] BakeResult14 renderDiffusionBake(const Layout13& layout,
                                               int frames, double fps,
                                               const Graph14& g,
                                               std::span<const int> seeds,
                                               double rate,
                                               AttributeId attribute = attr::Dimmer);
// Wavefront: brightness pulse travelling at speedMps along graph distance
// from `source` (not straight-line: it follows the rig's topology).
[[nodiscard]] BakeResult14 renderGraphWaveBake(const Layout13& layout,
                                               int frames, double fps,
                                               const Graph14& g, int source,
                                               double speedMps,
                                               double widthM,
                                               AttributeId attribute = attr::Dimmer);
// Chase: a bright head runs the MST DFS order, `tail` fixtures of decay.
[[nodiscard]] BakeResult14 renderMstChaseBake(int fixtureCount, int frames,
                                              double fps, const Graph14& g,
                                              double stepsPerSec, int tail,
                                              AttributeId attribute = attr::Dimmer);

// -------------------------------------------------------------- assignment
struct Assignment14 {
    bool ok = false;
    std::vector<Issue> issues;
    std::vector<int> targetOf;   // per fixture: target index or -1
    double totalCost = 0;        // sum over assigned pairs only
    int assigned = 0;
};
// Optimal (Hungarian / Kuhn-Munkres, O(n^3) on the padded square).
// cost is row-major fixtures x targets, finite and >= 0. When fixtures
// outnumber targets the unassigned fixtures get -1 (cheapest subset wins);
// extra targets are simply unused. Capped at kMaxAssign per side.
[[nodiscard]] Assignment14 hungarianAssign(std::span<const double> cost,
                                           int fixtures, int targets);
// Greedy cheapest-pair-first baseline (never better than Hungarian).
[[nodiscard]] Assignment14 greedyAssign(std::span<const double> cost,
                                        int fixtures, int targets);
// Cost = pan/tilt travel (normalised units) from current aim to target.
[[nodiscard]] std::vector<double> aimCostMatrix(
    const OrientedLayout14& fixtures,
    std::span<const std::pair<double, double>> currentPanTilt,
    std::span<const Vec3> targets);
struct AssignedAimConfig14 {
    double reassignSec = 1.0;    // re-run assignment at most this often
    double hysteresis = 0.05;    // keep old pairing unless this much better
    bool dimmerByDistance = true;
    double referenceDistance = 8.0;
    bool operator==(const AssignedAimConfig14&) const = default;
};
// Fixtures track moving targets (targetsAt(frame) supplied by caller via
// per-frame target lists flattened frame-major). Assignment is optimal at
// each reassign tick, kept between ticks; hysteresis compares total cost.
[[nodiscard]] BakeResult14 renderAssignedAimBake(
    const OrientedLayout14& fixtures, int frames, double fps,
    std::span<const Vec3> targetsPerFrame, int targetCount,
    const AssignedAimConfig14& cfg);

// ------------------------------------------------------------------- paths
struct PathConfig14 {
    std::vector<Vec3> points;   // control points (>= 2, >= 3 when closed)
    bool closed = false;
    bool operator==(const PathConfig14&) const = default;
};
[[nodiscard]] std::vector<Issue> validatePathConfig(const PathConfig14& cfg);
[[nodiscard]] double pathLength(const PathConfig14& cfg);
// Point at arc-length fraction u (wraps when closed, clamps when open).
// Constant speed in u: equal du = equal metres (arc-length table).
[[nodiscard]] Vec3 pathPointAt(const PathConfig14& cfg, double u);
// Unit tangent at u (zero vector for a degenerate path).
[[nodiscard]] Vec3 pathTangentAt(const PathConfig14& cfg, double u);
// Aim every fixture at a target travelling the path at speedMps
// (looping when closed; ping-pong when open). Dimmer/Pan/Tilt.
[[nodiscard]] BakeResult14 renderPathAimBake(const OrientedLayout14& fixtures,
                                             int frames, double fps,
                                             const PathConfig14& cfg,
                                             double speedMps,
                                             double referenceDistance = 8.0);

// -------------------------------------------------------------- constraints
struct KeepOut14 {
    bool isBox = false;         // false = sphere
    Vec3 centre{};
    double radius = 1.0;        // sphere
    Vec3 halfExtents{1, 1, 1};  // box
    double marginM = 0.0;       // extra clearance
    bool operator==(const KeepOut14&) const = default;
};
[[nodiscard]] bool insideKeepOut(const KeepOut14& zone, Vec3 p) noexcept;
// Push p out of every zone along the shortest exit (iterated, zones in
// order); a point already clear is returned unchanged.
[[nodiscard]] Vec3 projectOutOfKeepOut(std::span<const KeepOut14> zones,
                                       Vec3 p) noexcept;
// Relax pan/tilt pairs (in place) until every beam pair is at least
// minDeg apart or iterations run out. Returns the worst remaining
// separation in degrees. Pairs are pushed apart symmetrically in
// pan/tilt space (an approximation of true beam angle, verified by
// beamSeparationDeg in the return value).
double enforceBeamSeparation(const OrientedLayout14& fixtures,
                             std::span<std::pair<double, double>> panTilt,
                             double minDeg, int iterations = 24);

struct LimiterConfig14 {
    double maxVelocity = 1.0;      // normalised units/sec (>0)
    double maxAcceleration = 4.0;  // units/sec^2 (>0)
    bool operator==(const LimiterConfig14&) const = default;
};
[[nodiscard]] std::vector<Issue> validateLimiterConfig(const LimiterConfig14& cfg);
// Allocation-free bank of trapezoidal-ish trackers: each channel chases
// its target with capped velocity AND acceleration, braking early enough
// to stop on the target (no overshoot for a static target). NaN target
// holds position and bleeds velocity (fx13 spring semantics).
struct LimiterResult14;
class LimiterBank14 {
public:
    LimiterBank14() = default;
    [[nodiscard]] bool valid() const noexcept { return !pos_.empty(); }
    [[nodiscard]] int size() const noexcept { return int(pos_.size()); }
    [[nodiscard]] const LimiterConfig14& config() const noexcept { return cfg_; }
    [[nodiscard]] std::span<const double> positions() const noexcept { return pos_; }
    [[nodiscard]] std::span<const double> velocities() const noexcept { return vel_; }
    void reset(double value = 0.0) noexcept;
    void setState(int i, double pos, double vel) noexcept;
    void step(std::span<const double> targets, double dtSec,
              std::span<double> out) noexcept;
private:
    friend struct LimiterResult14;
    friend LimiterResult14 cookLimiter(int count, const LimiterConfig14& cfg,
                                       double initial);
    LimiterConfig14 cfg_;
    std::vector<double> pos_, vel_;
};
struct LimiterResult14 {
    bool ok = false;
    std::vector<Issue> issues;
    LimiterBank14 bank;
};
[[nodiscard]] LimiterResult14 cookLimiter(int count, const LimiterConfig14& cfg,
                                          double initial = 0.0);
// Run one bake attribute through the limiter (primed at first driven
// value, NaN preserved) — motor-feasible pan/tilt from any generator.
[[nodiscard]] fx9::BakedShow9 limitBake(const fx9::BakedShow9& baked,
                                        AttributeId attribute,
                                        const LimiterConfig14& cfg);
// Peak |velocity| / |acceleration| of one attribute column set, units/s
// and units/s^2 (finite differences; NaN cells skipped pairwise).
[[nodiscard]] std::pair<double, double> bakeMotionPeaks(
    const fx9::BakedShow9& baked, AttributeId attribute) noexcept;

// -------------------------------------------------------------------- cloth
enum class ClothPin14 { TopEdge, Corners, LeftEdge, None };
[[nodiscard]] std::string_view clothPinName(ClothPin14 p) noexcept;
[[nodiscard]] bool clothPinFromName(std::string_view name, ClothPin14& out) noexcept;
struct ClothConfig14 {
    int cols = 17, rows = 13;        // grid points, 2..kMaxClothSide
    double widthM = 8.0, heightM = 4.0;
    Vec3 origin{0, 6, 0};            // centre of the top edge
    Vec3 gravity{0, -9.80665, 0};
    Vec3 wind{0, 0, 1.5};            // m/s^2 pseudo-force, +z gusts added
    double gustHz = 0.25;            // wind gust frequency (0 = steady)
    double damping = 0.02;           // verlet velocity damping 0..1
    int iterations = 3;              // constraint relaxation passes
    ClothPin14 pin = ClothPin14::TopEdge;
    std::uint64_t seed = 1;          // initial ripple phase
    bool operator==(const ClothConfig14&) const = default;
};
[[nodiscard]] std::vector<Issue> validateClothConfig(const ClothConfig14& cfg);
// Verlet membrane in the x-y plane (normal +z). step() allocates nothing.
struct ClothResult14;
class Cloth14 {
public:
    Cloth14() = default;
    [[nodiscard]] bool valid() const noexcept { return !pos_.empty(); }
    [[nodiscard]] const ClothConfig14& config() const noexcept { return cfg_; }
    [[nodiscard]] int cols() const noexcept { return cfg_.cols; }
    [[nodiscard]] int rows() const noexcept { return cfg_.rows; }
    [[nodiscard]] std::span<const Vec3> positions() const noexcept { return pos_; }
    [[nodiscard]] Vec3 at(int col, int row) const noexcept;
    [[nodiscard]] double maxStretch() const noexcept;  // worst |len/rest-1|
    void step(double dtSec) noexcept;
    // Bilinear sample: u,v in [0,1] across the cloth (v=0 top edge).
    [[nodiscard]] Vec3 sample(double u, double v) const noexcept;
    void reset() noexcept;
private:
    friend struct ClothResult14;
    friend ClothResult14 cookCloth(const ClothConfig14& cfg);
    ClothConfig14 cfg_;
    std::vector<Vec3> pos_, prev_;
    std::vector<char> pinned_;
    double restX_ = 0, restY_ = 0, time_ = 0;
};
struct ClothResult14 {
    bool ok = false;
    std::vector<Issue> issues;
    Cloth14 cloth;
};
[[nodiscard]] ClothResult14 cookCloth(const ClothConfig14& cfg);
// Dimmer bake: fixture brightness from cloth displacement toward +z at
// the fixture's x/y mapped onto the cloth (fixtures outside the cloth
// footprint stay dark). Colourise by displacement when palette given.
[[nodiscard]] BakeResult14 renderClothBake(const Layout13& layout, int frames,
                                           double fps, const ClothConfig14& cfg,
                                           double gain = 1.0,
                                           const Palette13* palette = nullptr);

// --------------------------------------------------------------- text / AI
// Stable line-based interchange; parsers are atomic (output untouched on
// error) and report the first problem in `error` when given.
[[nodiscard]] std::string sdfConfigToText(const SdfConfig14& cfg);
[[nodiscard]] bool sdfConfigFromText(std::string_view text, SdfConfig14& out,
                                     std::string* error = nullptr);
[[nodiscard]] std::string clothConfigToText(const ClothConfig14& cfg);
[[nodiscard]] bool clothConfigFromText(std::string_view text, ClothConfig14& out,
                                       std::string* error = nullptr);

// Deterministic, offline AI hooks. Suggestions are candidates; applying
// one is the caller's validated, undoable edit.
struct SdfSuggestion14 {
    SdfConfig14 config;
    std::string presetName;
    double confidence = 0.0;
    std::string rationale;
};
[[nodiscard]] SdfSuggestion14 suggestSdf(std::string_view intent, double energy,
                                         const fx2::TeachLog* teach = nullptr);
struct VoronoiSuggestion14 {
    VoronoiConfig14 config;
    std::string presetName;
    double confidence = 0.0;
    std::string rationale;
};
[[nodiscard]] VoronoiSuggestion14 suggestVoronoi(
    std::string_view intent, double energy,
    const fx2::TeachLog* teach = nullptr);
[[nodiscard]] std::string explainSdf(const SdfConfig14& cfg);
[[nodiscard]] std::string explainVoronoi(const VoronoiConfig14& cfg);
[[nodiscard]] std::string explainGraph(const Graph14& g);
[[nodiscard]] std::string explainCloth(const ClothConfig14& cfg);
[[nodiscard]] std::string explainAssignment(const Assignment14& a, int fixtures,
                                            int targets);

} // namespace lumen::fx14

// LUMEN lightpool — S18.05 floor/wall light-pool rendering & occlusion.
//
// CPU raster model a GPU pass would mirror: fixtures (position, aim point,
// full beam angle, RGB colour, relative intensity) project elliptical
// pools onto floor + back/left/right walls. Pool shape is the analytic
// cone/plane intersection (ellipse centre/radii/rotation reported per
// fixture+surface); per-cell value uses the true angle to the cone axis
// with a soft-edge profile, incidence cosine and a clamped inverse-square
// term, so a single fixture's peak never exceeds its intensity.
// Occluders are axis-aligned boxes (deck / truss / backline blocks):
// shadows by ray sampling — 2x2 deterministic sub-samples per in-cone
// cell, segment-vs-AABB slab test, per-box opacity. Additive blending
// with per-channel saturation clamp at 1. Grand-master / blackout scale
// every contribution. Deterministic (fixed grids, no RNG, FNV checksum).
//
// Declared grids (default): floor 96x64, back wall 96x32, side walls
// 48x32 each. Relative intensity only — NO photometric claim (not lux,
// not candela), no GPU shader, demo/virtual only, no DMX/network output.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::lightpool {

struct Vec3 { double x = 0, y = 0, z = 0; };

enum class Surface { Floor = 0, BackWall, LeftWall, RightWall };
inline constexpr int kSurfaceCount = 4;

enum class Error {
    Ok = 0, InvalidVenue, InvalidGrid, InvalidFixture, InvalidOccluder,
    InvalidMaster, TooManyFixtures, TooManyOccluders, NotFound,
    InvalidJson, InvalidParameter
};
const char* errorName(Error e);

struct Fixture {
    Vec3 pos;                 // metres, venue coords (x right, y up,
                              // z toward audience; back wall at z=-D/2)
    Vec3 aim;                 // aim point (metres), must differ from pos
    double beamAngleDeg = 25; // full cone angle, (0, 120]
    double intensity = 1;     // relative, [0, 4]
    std::array<double, 3> color{1, 1, 1};  // linear RGB, each [0,1]
};

struct Occluder {
    Vec3 mn, mx;              // axis-aligned box, mn < mx per axis
    double opacity = 1;       // [0,1]; 1 = fully opaque
    std::string kind = "box"; // deck | truss | backline | box (label only)
};

// Analytic cone/plane pool for one fixture on one surface.
struct Pool {
    int fixture = -1;
    Surface surface = Surface::Floor;
    double centerU = 0, centerV = 0;  // metres in surface coords
    double radiusMinor = 0, radiusMajor = 0;  // metres
    double rotationDeg = 0;   // major-axis angle in surface uv plane
    double throwM = 0;        // fixture -> pool centre distance
    double peak = 0;          // relative peak (<= intensity*master)
};

struct SurfaceRaster {
    Surface surface = Surface::Floor;
    int cols = 0, rows = 0;
    std::vector<std::array<float, 3>> rgb;  // row-major, clamped [0,1]
    float at(int col, int row, int ch) const {
        return rgb[(size_t)row * cols + col][ch];
    }
    double luminance(int col, int row) const {
        auto& p = rgb[(size_t)row * cols + col];
        return 0.2126 * p[0] + 0.7152 * p[1] + 0.0722 * p[2];
    }
};

struct Frame {
    std::array<SurfaceRaster, kSurfaceCount> surfaces;
    std::vector<Pool> pools;
    double peak = 0;          // max channel over all surfaces
    double meanLuminance = 0;
    double totalEnergy = 0;   // sum of luminance / total cells
    int litCells = 0;         // luminance > 0.02
    int shadowedCells = 0;    // in-cone cells dimmed by an occluder
    int totalCells = 0;
    double renderMs = 0;
    std::string checksum;     // FNV-1a hex over quantized RGB
};

class Engine {
public:
    Engine();

    // Venue: width (x), depth (z), height (y) in metres, each (0, 200].
    Error setVenue(double widthM, double depthM, double heightM);
    // Grid resolution per surface class; each dimension [4, 256].
    Error setGrid(int floorCols, int floorRows, int wallCols, int wallRows,
                  int sideCols, int sideRows);

    Error addFixture(const Fixture& f);
    Error removeFixture(size_t index);
    Error clearFixtures();
    Error addOccluder(const Occluder& o);
    Error removeOccluder(size_t index);
    Error clearOccluders();

    Error setMaster(double master01);      // grand master [0,1]
    void setBlackout(bool on);
    void setOccludersEnabled(bool on);

    // Demo rig controls (rebuild the demo fixture/occluder set, keeping
    // master/blackout): n fixtures on a front truss aiming at floor and
    // back wall, deck + backline occluders between truss and pools.
    Error setDemoFixtureCount(int n);      // [1, 24]
    Error setDemoBeamAngle(double deg);    // (0, 120]
    Error setDemoIntensity(double v);      // [0, 4]
    Error setDemoAimShift(double dxM);     // [-6, 6] lateral aim shift
    void buildDemo();

    const Frame& render();                 // cached until state changes
    std::string stateJson();               // rasters as hex pixels + stats
    std::string saveJson() const;
    Error loadJson(const std::string& json);  // atomic

    size_t fixtureCount() const { return fixtures_.size(); }
    size_t occluderCount() const { return occluders_.size(); }
    double master() const { return master_; }
    bool blackout() const { return blackout_; }
    bool occludersEnabled() const { return occludersOn_; }
    int demoFixtureCount() const { return demoCount_; }
    double demoBeamAngle() const { return demoAngle_; }
    double demoIntensity() const { return demoIntensity_; }
    double demoAimShift() const { return demoAimShift_; }
    std::array<double, 3> venue() const { return {venueW_, venueD_, venueH_}; }
    Error lastError() const { return lastError_; }
    std::string lastErrorText() const;

    static constexpr size_t kMaxFixtures = 32;
    static constexpr size_t kMaxOccluders = 24;
    static constexpr const char* kDisclaimer =
        "CPU raster light pools, relative intensity only - no photometric "
        "claim (not lux/candela), no GPU shader, demo/virtual only, "
        "no DMX/network output";

private:
    Error fail(Error e) { lastError_ = e; return e; }
    Error validateFixture(const Fixture& f) const;
    Error validateOccluder(const Occluder& o) const;
    Vec3 surfacePoint(Surface s, double u01, double v01) const;
    Vec3 surfaceNormal(Surface s) const;
    void surfaceDims(Surface s, int& cols, int& rows,
                     double& widthM, double& heightM) const;
    bool poolFor(const Fixture& f, int idx, Surface s, Pool& out) const;
    double transmission(Vec3 from, Vec3 to) const;  // 0..1, AABB shadows

    double venueW_ = 16, venueD_ = 12, venueH_ = 7;
    int floorCols_ = 96, floorRows_ = 64, wallCols_ = 96, wallRows_ = 32,
        sideCols_ = 48, sideRows_ = 32;
    std::vector<Fixture> fixtures_;
    std::vector<Occluder> occluders_;
    double master_ = 1;
    bool blackout_ = false, occludersOn_ = true;
    int demoCount_ = 8;
    double demoAngle_ = 28, demoIntensity_ = 0.9, demoAimShift_ = 0;
    bool dirty_ = true;
    Frame frame_;
    Error lastError_ = Error::Ok;
    mutable std::string stateCache_;
};

}  // namespace lumen::lightpool

// C ABI for the ctypes bridge (src/app/lightpool_bridge.py).
extern "C" {
void* lumen_lightpool_create_demo();
void lumen_lightpool_destroy(void* eng);
const char* lumen_lightpool_state_json(void* eng);
const char* lumen_lightpool_last_error(void* eng);
const char* lumen_lightpool_save(void* eng);
int lumen_lightpool_load(void* eng, const char* json);
int lumen_lightpool_set_fixture_count(void* eng, int n);
int lumen_lightpool_set_beam_angle(void* eng, double deg);
int lumen_lightpool_set_intensity(void* eng, double v);
int lumen_lightpool_set_aim_shift(void* eng, double dxM);
int lumen_lightpool_set_master(void* eng, double master01);
int lumen_lightpool_set_blackout(void* eng, int on);
int lumen_lightpool_set_occluders(void* eng, int on);
}

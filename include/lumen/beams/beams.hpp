// M8.03 beam cones, color & intensity rendering — CPU model + software
// raster (side/front) a GPU volumetric pass would mirror.
// DEMO/VIRTUAL ONLY: screen-space additive approximation, simple alpha
// falloff (no volumetric scattering), no GPU, no photometric claim,
// no DMX/network output.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::beams {

struct Vec3 { double x = 0, y = 0, z = 0; };
struct Rgb { double r = 0, g = 0, b = 0; };

struct BeamFixture {
    int id = 0;
    Vec3 origin{0, 6, -2};     // metres, y up, floor y=0, back wall z=-8
    double panDeg = 0;         // -270..270, 0 = toward audience (+z)
    double tiltDeg = 25;       // -20..135, 0 = straight down
    double innerDeg = 8;       // full inner (hotspot) cone angle
    double outerDeg = 18;      // full outer cone angle, > inner
    double zoom01 = 0.5;       // scales inner/outer 0.6x..1.4x
    double focus01 = 0.5;      // edge softness: 0 hard edge, 1 soft
    double iris01 = 1;         // aperture: narrows cone + dims
    Rgb color{1, 1, 1};
    double intensity01 = 0.9;
    double strobeHz = 0;       // 0 = steady, else 0.1..30
    double strobeDuty01 = 0.5; // on-fraction of each strobe period
    double shutter01 = 1;      // 0 closed .. 1 open
    int goboPatternId = -1;    // -1 none, 0..63 mask hook (pattern id only)
    bool enabled = true;
};

enum class View { Front = 0, Side = 1 };  // front: x/y, side: z/y
enum class Surface { Floor, Wall, None };

struct ConeGeometry {
    Vec3 apex, direction, baseCenter;
    double length = 0;               // apex -> base centre, metres
    double baseRadius = 0;           // circular radius at base
    double ellipseMajor = 0;         // stretched along incidence plane
    double ellipseMinor = 0;
    Surface surface = Surface::None;
    double effInnerDeg = 0, effOuterDeg = 0;
};

struct Quality { const char* name; int width, height, maxBeams; };
inline constexpr Quality kQualities[3] = {
    {"eco", 64, 36, 8}, {"standard", 96, 54, 16}, {"high", 160, 90, 32}};
inline constexpr int kMaxBeams = 32;
inline constexpr double kMaxThrowM = 30;

struct RenderResult {
    int width = 0, height = 0, beamsRendered = 0, beamsTruncated = 0;
    std::vector<std::string> pixels;  // "#rrggbb", row-major
    std::string checksum;             // FNV-1a hex, deterministic
    double meanLuminance = 0, maxLuminance = 0;
};

class BeamScene {
  public:
    BeamScene() { setBeamCount(6); }
    static BeamScene demo() { return BeamScene(); }

    const std::vector<BeamFixture>& beams() const { return beams_; }
    int selected() const { return selected_; }
    View view() const { return view_; }
    int quality() const { return quality_; }
    double timeS() const { return timeS_; }
    const std::string& lastError() const { return error_; }
    const RenderResult& render() const;  // cached, recomputed when dirty

    bool setBeamCount(int n);                    // 1..32, demo truss rig
    bool setBeam(int i, const BeamFixture& b);   // validated, atomic
    bool selectBeam(int i);
    bool setPanTilt(int i, double panDeg, double tiltDeg);
    bool setOptics(int i, double zoom01, double focus01, double iris01);
    bool setColor(int i, double r, double g, double b);
    bool setIntensity(int i, double intensity01);
    bool setStrobe(int i, double hz, double duty01);
    bool setShutter(int i, double shutter01);
    bool setGobo(int i, int patternId);
    bool setView(int v);                         // 0 front, 1 side
    bool setQuality(int q);                      // 0 eco, 1 std, 2 high
    bool setTime(double tSeconds);               // strobe clock, >= 0
    bool tick(double dtSeconds);

    static bool validate(const BeamFixture& b, std::string* why = nullptr);
    static Vec3 directionOf(const BeamFixture& b);
    static double effOuterDeg(const BeamFixture& b);
    static double effInnerDeg(const BeamFixture& b);
    static ConeGeometry geometryOf(const BeamFixture& b);
    // Angular profile 0..1 at off-axis angle; focus softens the edge.
    static double angularProfile(const BeamFixture& b, double offAxisDeg);
    // Distance falloff 0..1, strictly decreasing with distance.
    static double distanceFalloff(double distM);
    // Full relative intensity at a world point (profile*falloff*dimmer
    // chain incl. shutter/strobe at time t). Not photometry.
    double intensityAt(int i, Vec3 p, double tSeconds) const;
    static double strobeFactor(const BeamFixture& b, double tSeconds);
    static double goboMask(int patternId, double u, double v);  // hook
    static Rgb mixAdditive(const std::vector<Rgb>& contributions);

    std::string saveJson() const;
    bool loadJson(const std::string& json);   // atomic, validated
    std::string stateJson() const;

  private:
    bool fail(const char* msg) { error_ = msg; return false; }
    void touch() { dirty_ = true; error_.clear(); }
    bool edit(int i, BeamFixture b);  // validate + commit one beam
    std::vector<BeamFixture> beams_;
    int selected_ = 0, quality_ = 1;
    View view_ = View::Front;
    double timeS_ = 0;
    mutable bool dirty_ = true;
    mutable RenderResult cache_;
    std::string error_;
};

}  // namespace lumen::beams

extern "C" {
void* lumen_beams_create_demo();
void lumen_beams_destroy(void* h);
const char* lumen_beams_state_json(void* h);
const char* lumen_beams_last_error(void* h);
const char* lumen_beams_save(void* h);
int lumen_beams_load(void* h, const char* json);
int lumen_beams_set_beam_count(void* h, int n);
int lumen_beams_select(void* h, int i);
int lumen_beams_set_pan_tilt(void* h, int i, double pan, double tilt);
int lumen_beams_set_optics(void* h, int i, double zoom, double focus,
                           double iris);
int lumen_beams_set_color(void* h, int i, double r, double g, double b);
int lumen_beams_set_intensity(void* h, int i, double v);
int lumen_beams_set_strobe(void* h, int i, double hz, double duty);
int lumen_beams_set_shutter(void* h, int i, double v);
int lumen_beams_set_gobo(void* h, int i, int patternId);
int lumen_beams_set_view(void* h, int v);
int lumen_beams_set_quality(void* h, int q);
int lumen_beams_tick(void* h, double dt);
}

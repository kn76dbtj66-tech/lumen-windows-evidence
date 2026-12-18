// LUMEN gobo projection rendering (S18.02) — original procedural gobo
// masks, gobo wheel model and beam-cone/plane projection math with a
// deterministic CPU raster preview. Demo/virtual only: nothing here
// drives a fixture, transmits DMX/network data or claims photometry
// (intensity is a relative arbitrary-unit estimate). No vendor gobo
// artwork: every pattern is generated from math in gobo.cpp.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::gobo {

inline constexpr const char* kGoboDisclaimer =
    "Procedural demo preview only: relative intensity, no photometric "
    "claim, no GPU shader, nothing is transmitted to a fixture.";

enum class Pattern : int {
  Open = 0, Breakup, Dots, Bars, Radial, Leaf, Geometric
};
inline constexpr int kPatternCount = 7;
const char* patternName(Pattern p);  // "Open","Breakup",... (original names)

// Mask sample in gobo disc coordinates: u,v in [-1,1], r>1 -> 0.
// Deterministic, pure function of (pattern,u,v); result in [0,1].
double sampleMask(Pattern p, double u, double v);
// Mean mask transmission over the disc (deterministic grid estimate).
double meanTransmission(Pattern p, int grid = 96);

// ---- gobo wheel -----------------------------------------------------------
struct WheelSlot {
  Pattern pattern = Pattern::Open;
  std::string name;
  double rotationDeg = 0;      // indexed rotation, normalised [0,360)
  double spinDegPerSec = 0;    // continuous spin, |v| <= 720
  double shakeAmpDeg = 0;      // shake amplitude, [0,45]
  double shakeHz = 2.0;        // shake frequency, (0,20]
};

class GoboWheel {
 public:
  GoboWheel();  // 7 slots: Open + the 6 procedural patterns
  int slotCount() const { return static_cast<int>(slots_.size()); }
  int selected() const { return selected_; }
  const WheelSlot& slot(int i) const;          // throws out_of_range
  const WheelSlot& current() const { return slots_[selected_]; }
  void select(int i);                          // throws out_of_range
  int next();                                  // wrap-around, returns index
  int previous();
  void setRotationDeg(double deg);             // current slot, normalised
  void setSpinDegPerSec(double v);             // throws invalid_argument
  void setShake(double ampDeg, double hz);     // throws invalid_argument
  // Integrate continuous spin of the current slot; dt must be finite >= 0.
  void advance(double dtSec);
  double timeSec() const { return time_; }
  // Indexed rotation + spin phase + shake oscillation at current time.
  double effectiveRotationDeg() const;
  double effectiveRotationDegAt(double tSec) const;

 private:
  std::vector<WheelSlot> slots_;
  int selected_ = 1;  // Breakup by default so the preview shows a pattern
  double time_ = 0;
};

// ---- projection math ------------------------------------------------------
struct Vec3 { double x = 0, y = 0, z = 0; };
struct Plane { Vec3 point; Vec3 normal{0, 1, 0}; };  // normal normalised inside
struct Beam {
  Vec3 origin{0, 6, 0};
  Vec3 direction{0, -1, 0};   // normalised inside
  double halfAngleDeg = 15;    // (0,80)
  double focus = 0.85;         // [0,1], 1 = sharp
  double intensity = 1.0;      // >= 0, relative units
  double tintR = 1, tintG = 1, tintB = 1;  // [0,1] each
};

struct Footprint {
  Vec3 center;                       // axis/plane intersection
  std::vector<Vec3> polygon;         // cone-edge intersections, in order
  double semiMajorM = 0, semiMinorM = 0;
  double keystone = 1;               // semiMajor/semiMinor (>= 1)
  double throwM = 0;                 // origin -> center distance
  double incidenceDeg = 0;           // axis vs plane normal
  double blurRadiusM = 0;            // focus blur at the plane
  double peakIntensity = 0;          // relative: I*cos(incidence)/throw^2
};

// nullopt when the axis misses the plane (parallel / pointing away) or any
// cone edge ray fails to hit it (grazing beam, footprint unbounded), or
// inputs are invalid. Never fabricates a footprint.
std::optional<Footprint> projectFootprint(const Beam& beam, const Plane& plane,
                                          int segments = 64);

struct Raster {
  int width = 0, height = 0;
  std::vector<std::uint8_t> rgba;    // width*height*4, alpha = 255
  double extentM = 0;                // world half-extent covered by the image
};

// Render the projected pattern on the plane around the footprint centre.
// Square world extent = semiMajor*1.3. Per pixel: ray angle vs beam axis
// gives disc radius, azimuth in the beam basis gives disc angle, rotated by
// the wheel's effective rotation; mask sampled (4-tap focus blur), beam
// profile + incidence/distance falloff (normalised at centre), tint
// multiply. Deterministic. nullopt on invalid input / missed plane.
std::optional<Raster> renderPreview(const Beam& beam, const Plane& plane,
                                    const GoboWheel& wheel, int width,
                                    int height);

}  // namespace lumen::gobo

// ---- C ABI for the Python bridge (ctypes) ---------------------------------
// Floor demo geometry: fixture at (0,6,0) m, floor plane y=0, beam tilted
// tiltDeg from nadir toward +z. All functions return 0 on invalid input
// and never throw across the boundary. Demo/virtual only.
extern "C" {
void* lumen_gobo_create();
void lumen_gobo_destroy(void* h);
int lumen_gobo_pattern_count();
const char* lumen_gobo_pattern_name(int pattern);
int lumen_gobo_set_pattern(void* h, int pattern);
int lumen_gobo_set_rotation(void* h, double deg);
int lumen_gobo_set_spin(void* h, double degPerSec);
int lumen_gobo_set_shake(void* h, double ampDeg, double hz);
int lumen_gobo_advance(void* h, double dtSec);
double lumen_gobo_effective_rotation(void* h);
// stats[8] = semiMajorM, semiMinorM, keystone, throwM, blurRadiusM,
//            peakIntensity, incidenceDeg, centerOffsetM (from below fixture)
int lumen_gobo_footprint(void* h, double tiltDeg, double beamAngleDeg,
                         double focus, double intensity, double* stats8);
// Writes width*height*4 RGBA bytes into out (outLen must match exactly).
int lumen_gobo_render(void* h, double tiltDeg, double beamAngleDeg,
                      double focus, double intensity, double tintR,
                      double tintG, double tintB, int width, int height,
                      unsigned char* out, int outLen);
}

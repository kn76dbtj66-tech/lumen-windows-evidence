// S18.04 volumetric haze — CPU ray-march model a GPU shader would mirror.
// DEMO/VIRTUAL ONLY: single-scattering approximation, small raster, no GPU,
// no photometric claim, no DMX/network output (machine channels are virtual).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::haze {

struct Vec3 { double x = 0, y = 0, z = 0; };
struct Beam {
    Vec3 pos;            // metres, y up, floor y=0
    Vec3 dir{0, -1, 0};  // normalized on set
    double coneDeg = 14; // full cone angle
    double r = 1, g = 1, b = 1;
    double intensity = 1;
};
struct Field {
    double baseDensity = 0.045;  // extinction sigma, 1/m at floor
    double noiseAmp = 0.45;      // 0..1 variation depth
    double noiseScale = 0.35;    // 1/m
    double heightFalloff = 0.10; // exp(-k*y)
    std::uint32_t seed = 12345;
};
struct Camera { Vec3 pos{0, 3.0, 11.5}; double yawDeg = 0, pitchDeg = 9, fovDeg = 50; };
struct Machine {  // virtual haze machine, channels labelled virtual
    double output = 0.7, fan = 0.4;      // 0..1
    double warmup01 = 1, warmupSeconds = 90, fluid01 = 0.8;
};
struct Quality { const char* name; int steps, width, height; };
inline constexpr Quality kQualities[3] = {
    {"eco", 12, 64, 36}, {"standard", 24, 96, 54}, {"high", 48, 128, 72}};

struct RenderResult {
    int width = 0, height = 0, steps = 0;
    std::vector<std::string> pixels;  // "#rrggbb", row-major
    std::string checksum;             // FNV-1a hex, deterministic
    double meanLuminance = 0, maxLuminance = 0;
    double meanTransmittance = 1, beamVisibility = 0;  // mean in-scatter
    long samplesUsed = 0;
};

class HazeScene {
  public:
    HazeScene() { setBeamCount(6); }
    static HazeScene demo() { return HazeScene(); }

    const std::vector<Beam>& beams() const { return beams_; }
    const Field& field() const { return field_; }
    const Camera& camera() const { return camera_; }
    const Machine& machine() const { return machine_; }
    int quality() const { return quality_; }
    double beamAngleDeg() const { return beams_.empty() ? 0 : beams_[0].coneDeg; }
    double timeS() const { return timeS_; }
    const std::string& lastError() const { return error_; }
    const RenderResult& render() const;  // cached, recomputed when dirty

    bool setBeamCount(int n);                 // 1..16, demo truss rig
    bool setBeam(int i, const Beam& b);       // validated
    bool setBeamAngle(double coneDeg);        // 2..60, all beams
    bool setDensity(double sigma);            // 0..0.30 1/m
    bool setField(double noiseAmp, double noiseScale, double heightFalloff);
    bool setCameraAngle(double yawDeg, double pitchDeg);
    bool setQuality(int q);                   // 0 eco, 1 standard, 2 high
    bool setMachine(double output, double fan);
    bool tick(double dtSeconds);              // warm-up + noise drift clock

    double densityAt(Vec3 p) const;           // effective sigma (machine-scaled)
    double beamIrradianceAt(int i, Vec3 p) const;  // cone+falloff, pre-phase
    static double phaseHG(double cosTheta, double g = 0.35);
    double machineMultiplier() const;
    int virtualChannel(int ch) const;         // 0 output, 1 fan; 0..255 virtual

    std::string saveJson() const;
    bool loadJson(const std::string& json);   // atomic, validated
    std::string stateJson() const;

  private:
    bool fail(const char* msg) { error_ = msg; return false; }
    void touch() { dirty_ = true; error_.clear(); }
    std::vector<Beam> beams_;
    Field field_; Camera camera_; Machine machine_;
    int quality_ = 1;
    double timeS_ = 0;
    mutable bool dirty_ = true;
    mutable RenderResult cache_;
    std::string error_;
};

}  // namespace lumen::haze

extern "C" {
void* lumen_haze_create_demo();
void lumen_haze_destroy(void* h);
const char* lumen_haze_state_json(void* h);
const char* lumen_haze_last_error(void* h);
const char* lumen_haze_save(void* h);
int lumen_haze_load(void* h, const char* json);
int lumen_haze_set_beam_count(void* h, int n);
int lumen_haze_set_beam_angle(void* h, double deg);
int lumen_haze_set_density(void* h, double sigma);
int lumen_haze_set_camera_angle(void* h, double yaw, double pitch);
int lumen_haze_set_quality(void* h, int q);
int lumen_haze_set_machine(void* h, double output, double fan);
int lumen_haze_tick(void* h, double dt);
}

// S20.05 generative visuals engine, audio-reactive (genvis).
// Deterministic procedural CPU raster scenes driven by a SIMULATED
// spectrum/beat input. Demo/virtual only: NO real audio input, NO
// decoder, NO DMX/network/Spout/NDI output. Foundations before Director.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::genvis {

enum class Scene { Particles, Ribbon, Spectrum, Tunnel, PlasmaFlow };
constexpr int kSceneCount = 5;
constexpr int kPaletteCount = 4;
constexpr int kMaxParticles = 400;   // performance guard (fixed budget)
constexpr int kFrameW = 64, kFrameH = 36;

const char* sceneName(Scene s);
bool sceneFromName(const std::string& n, Scene& out);
const char* paletteName(int id);

struct Params {
    uint32_t seed = 42;
    double speed = 1.0;        // 0..3
    double scale = 1.0;        // 0.2..3
    double hueShift = 0.0;     // 0..1 (turns)
    double reactivity = 1.0;   // 0..2
    double brightness = 1.0;   // 0..1.5
    int palette = 0;           // 0..kPaletteCount-1
    int particles = 220;       // requested; clamped to kMaxParticles
    bool valid(std::string& why) const;
    int effectiveParticles() const;  // min(requested, budget), >=0
};

// SIMULATED audio input only (manual bands or the built-in generator).
struct Bands { double bass = 0, mid = 0, high = 0, level = 0; };  // 0..1
Bands simulatedBands(double t, double bpm);  // deterministic, labelled SIM

// Audio-reactive mapping result (monotone in each driving band).
struct Derived {
    double scale = 1, hue = 0, speed = 1, burst = 0, glow = 0;
};
Derived derive(const Params& p, const Bands& b, double beatPulse);

struct Frame {
    int width = kFrameW, height = kFrameH;
    std::vector<uint8_t> rgb;  // width*height*3
    uint64_t checksum() const;             // FNV-1a64
    std::string checksumHex() const;
    std::string hexAt(int x, int y) const; // "#rrggbb"
};

// Pure deterministic render of one scene at time t.
Frame renderScene(Scene s, const Params& p, const Bands& b,
                  double beatPulse, double t,
                  int w = kFrameW, int h = kFrameH);
Frame blendFrames(const Frame& a, const Frame& b, double alpha);

struct Preset {
    std::string name;
    Scene scene = Scene::Particles;
    Params params;
};

class Engine {
  public:
    Engine();
    static Engine demo() { return Engine(); }
    Scene scene() const { return scene_; }
    Scene fromScene() const { return from_; }
    double fadeProgress() const { return fadeT_; }  // 1 = settled
    double time() const { return time_; }
    double beatPulse() const { return pulse_; }
    const Params& params() const { return params_; }
    const Bands& bands() const { return bands_; }
    bool simAudio() const { return sim_; }
    double bpm() const { return bpm_; }
    const std::vector<Preset>& presets() const { return presets_; }
    const std::string& lastError() const { return error_; }
    Derived derived() const { return derive(params_, bands_, pulse_); }

    bool setScene(Scene s, double fadeSec);       // crossfade if >0
    bool setParams(const Params& p);              // validated, atomic
    bool setBands(const Bands& b);                // manual SIM bands 0..1
    bool setSimAudio(bool on, double bpm);        // bpm 40..240
    void triggerBeat(double strength);            // 0..1 envelope attack
    void tick(double dt);                         // time, pulse decay, fade
    Frame render() const;                         // current (blended) frame

    bool applyPreset(int index, double fadeSec);
    bool savePreset(const std::string& name);     // capture current, unique
    bool deletePreset(int index);
    std::string saveJson() const;                 // preset bank + current
    bool loadJson(const std::string& json);       // atomic, validated
    std::string stateJson() const;                // for QML bridge

  private:
    Scene scene_ = Scene::Particles, from_ = Scene::Particles;
    Params params_, fromParams_;
    Bands bands_{0.55, 0.45, 0.35, 0.5};
    double time_ = 0, pulse_ = 0, fadeT_ = 1, fadeDur_ = 0;
    bool sim_ = true;
    double bpm_ = 124;
    std::vector<Preset> presets_;
    std::string error_;
    mutable std::string stateCache_;
};

}  // namespace lumen::genvis

extern "C" {
void* lumen_genvis_create_demo();
void lumen_genvis_destroy(void* p);
const char* lumen_genvis_state_json(void* p);
const char* lumen_genvis_last_error(void* p);
const char* lumen_genvis_save(void* p);
int lumen_genvis_load(void* p, const char* json);
int lumen_genvis_set_scene(void* p, int scene, double fadeSec);
int lumen_genvis_set_param(void* p, int which, double value);
// which: 0 speed 1 scale 2 hue 3 reactivity 4 brightness
//        5 palette 6 particles 7 seed
int lumen_genvis_set_bands(void* p, double bass, double mid, double high);
int lumen_genvis_set_sim(void* p, int on, double bpm);
void lumen_genvis_beat(void* p, double strength);
void lumen_genvis_tick(void* p, double dt);
int lumen_genvis_apply_preset(void* p, int index, double fadeSec);
int lumen_genvis_save_preset(void* p, const char* name);
int lumen_genvis_delete_preset(void* p, int index);
}

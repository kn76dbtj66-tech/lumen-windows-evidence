// LUMEN perfprofile: quality profiles + scaling ladder.
// A profile is a pure value: presets per (Tier x PowerMode), battery
// derating, monotonic step up/down for the frame governor, cost estimates,
// validation/clamping and key=value serialisation for show/project files.
#pragma once
#include "lumen/perfprofile/hardware.hpp"
#include <optional>
#include <string>

namespace lumen::perfprofile {

enum class PowerMode { BatterySaver, Balanced, Performance, MaxPerformance };

struct QualityProfile {
    std::string name = "balanced-medium";
    Tier tier = Tier::Medium;
    PowerMode power = PowerMode::Balanced;
    double renderScale = 0.85;      // 0.4..1.5 (supersample >1, Ultra only)
    int volumetricSteps = 32;       // raymarch steps per beam pixel
    int shadowResolution = 1024;    // 0 = shadows off
    int maxBeams = 64;              // volumetric beams drawn (LOD culls rest)
    int maxParticles = 4000;        // haze/dust particles
    int antialiasSamples = 2;       // 0/2/4/8
    bool reflections = false;
    bool softShadows = false;
    bool backgroundBlur = true;     // Liquid-Glass UI blur (GPU-expensive)
    int textureMaxSize = 1024;
    int targetFps = 60;
    int visualizerHz = 60;          // 3D viewport refresh cap
    int aiUpdateHz = 10;            // Director inference cadence cap
    double uiAnimationScale = 1.0;  // 0 = reduced motion / cheapest
    int beamLodDistanceM = 40;      // beyond this beams become sprites
};

// Base preset table (Balanced), then PowerMode modifiers applied on top.
QualityProfile presetFor(Tier tier, PowerMode power = PowerMode::Balanced);
QualityProfile profileFor(const HardwareInfo& hw, PowerMode power);

// Battery derating: no-op on mains or unknown charge; mild <50%,
// aggressive <20% (fps cap, scale, steps, blur/reflections off).
QualityProfile applyBattery(QualityProfile p, int batteryPercent, bool onBattery);

// Monotonic ladder used by the governor. stepDown returns false at floor.
bool stepDown(QualityProfile& p);
bool stepUp(QualityProfile& p, const QualityProfile& ceiling);
QualityProfile degraded(QualityProfile p, int steps);

// 0..100 relative visual quality; monotonic in every field above.
double qualityScore(const QualityProfile& p);
// Rough steady-state cost model (ms/frame at 1080p, reference scene) and
// VRAM footprint; used for fits()/diagnostics, not a benchmark promise.
double estimateFrameMs(const QualityProfile& p, const HardwareInfo& hw);
double estimateVramMB(const QualityProfile& p);
bool fits(const QualityProfile& p, const HardwareInfo& hw);

void clampProfile(QualityProfile& p);
bool isValid(const QualityProfile& p);

std::string serialize(const QualityProfile& p);              // key=value lines
std::optional<QualityProfile> parseProfile(const std::string& text);

const char* powerModeName(PowerMode m);
PowerMode powerModeFromName(const std::string& name,
                            PowerMode fallback = PowerMode::Balanced);

} // namespace lumen::perfprofile

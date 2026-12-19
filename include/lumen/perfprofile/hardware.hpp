// LUMEN perfprofile: hardware detection + tier classification model.
// Portable, dependency-free, offline. Detection is best-effort and honest:
// unknown fields stay unknown (0 / -1 / Unknown) and lower `confidence()`
// instead of being guessed. Env overrides (LUMEN_HW_*) exist for demo/QA
// machines and tests; they never enable any output path.
#pragma once
#include <string>

namespace lumen::perfprofile {

enum class GpuClass {
    Unknown, Software,          // llvmpipe / SwiftShader / no GPU
    Integrated,                 // Intel UHD, Mali, VideoCore (Pi), Vega iGPU
    IntegratedHigh,             // Iris Xe, Radeon 780M class
    DiscreteEntry,              // GTX 1650 / RX 6400 class
    DiscreteMid,                // RTX 4060 / RX 7600 class
    DiscreteHigh,               // RTX 4070 Ti+ / RX 7900 class
    AppleSilicon                // unified memory; score scaled by chip gen
};

enum class Tier { Potato, Low, Medium, High, Ultra };

struct HardwareInfo {
    int logicalCores = 0;
    int physicalCores = 0;          // 0 = unknown (assumed logical/2 for SMT)
    double cpuFreqGHz = 0.0;        // boost/base best effort, 0 = unknown
    double singleThreadScore = -1;  // optional 0..100 benchmark, -1 unknown
    double ramGB = 0.0;
    double ramAvailableGB = 0.0;    // 0 = unknown
    GpuClass gpu = GpuClass::Unknown;
    double vramGB = 0.0;            // dedicated VRAM; 0 = shared/unknown
    std::string cpuName;
    std::string gpuName;
    bool isLaptop = false;
    bool onBattery = false;
    int batteryPercent = -1;        // -1 = unknown / no battery
    bool hasSsd = false;
    bool isArm = false;
    bool isRaspberryPi = false;
};

struct TierReport {
    Tier tier = Tier::Low;
    double cpuScore = 0;      // 0..100
    double ramScore = 0;
    double gpuScore = 0;
    double overallScore = 0;  // weighted, renormalised over known parts
    double confidence = 0;    // 0..1, fraction of model inputs known
    std::string bottleneck;   // "cpu" | "ram" | "gpu" | "none"
    std::string rationale;    // human-readable, for diagnostics UI / explain
};

// Best-effort portable detection (Linux /proc, Windows/macOS guarded,
// std::thread fallback). Applies LUMEN_HW_* env overrides last.
HardwareInfo detectHardware();

// Classify a GPU marketing/renderer string. Case-insensitive substring
// rules; unrecognised strings stay Unknown (never guessed upward).
GpuClass classifyGpuName(const std::string& name);

double cpuScore(const HardwareInfo& hw);   // 0..100, 0 if cores unknown
double ramScore(double ramGB);             // piecewise-linear anchor curve
double gpuScore(const HardwareInfo& hw);   // 0..100, 0 if Unknown
double confidence(const HardwareInfo& hw); // 0..1

Tier tierFromScore(double overallScore);
TierReport classify(const HardwareInfo& hw);

const char* tierName(Tier t);
const char* gpuClassName(GpuClass g);
Tier tierFromName(const std::string& name, Tier fallback = Tier::Low);

} // namespace lumen::perfprofile

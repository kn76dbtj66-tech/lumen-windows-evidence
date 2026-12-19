#include "lumen/perfprofile/ai_tier.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::perfprofile {
namespace {
// Indicative local model classes (sizes/latencies are planning budgets,
// not claims about a specific shipped checkpoint).
const AiModelSpec kSpecs[] = {
    // tier, name, paramsB, ramMB, vramMB, latencyMs, tok/s, ctx,
    // director, copilot, vision, voice, quantBits
    {AiTier::Off,       "off",        0.0,    0,    0,   0,   0,     0,
     false, false, false, false, 0},
    {AiTier::RulesOnly, "rules",      0.0,   16,    0,   1,   0,     0,
     true,  false, false, false, 0},
    {AiTier::Tiny,      "tiny-0.5b",  0.5,  450,    0,  35,  28,  4096,
     true,  true,  false, false, 4},
    {AiTier::Small,     "small-1.5b", 1.5, 1200,    0,  70,  16,  8192,
     true,  true,  false, true,  4},
    {AiTier::Medium,    "medium-3b",  3.0, 2600, 1800, 120,  11, 16384,
     true,  true,  true,  true,  4},
    {AiTier::Large,     "large-7b",   7.0, 5600, 4200, 220,   7, 32768,
     true,  true,  true,  true,  4},
};
constexpr int kCount = sizeof(kSpecs) / sizeof(kSpecs[0]);
} // namespace

const AiModelSpec& specFor(AiTier t) {
    return kSpecs[std::clamp(static_cast<int>(t), 0, kCount - 1)];
}
std::vector<AiModelSpec> allSpecs() {
    return std::vector<AiModelSpec>(kSpecs, kSpecs + kCount);
}

bool canRun(const AiModelSpec& spec, const HardwareInfo& hw, double reserveRamGB) {
    if (spec.tier == AiTier::Off || spec.tier == AiTier::RulesOnly) return true;
    if (hw.ramGB <= 0) return spec.tier == AiTier::Tiny;  // unknown RAM: tiny only
    const double usableMB = (hw.ramGB - reserveRamGB) * 1024.0;
    if (spec.ramMB > usableMB) return false;
    // CPU inference needs threads; a 2-thread box cannot sustain Medium+.
    if (hw.logicalCores > 0 && hw.logicalCores < 4 &&
        spec.tier >= AiTier::Medium)
        return false;
    if (hw.isRaspberryPi && spec.tier > AiTier::Small) return false;
    return true;
}

AiTier selectAiTier(const HardwareInfo& hw, PowerMode power, double thermal01) {
    AiTier cap = AiTier::Large;
    auto applyCap = [&](AiTier c) {
        if (static_cast<int>(c) < static_cast<int>(cap)) cap = c;
    };
    switch (power) {
        case PowerMode::BatterySaver: applyCap(AiTier::Tiny); break;
        case PowerMode::Balanced: applyCap(AiTier::Medium); break;
        case PowerMode::Performance: break;
        case PowerMode::MaxPerformance: break;
    }
    if (hw.onBattery && hw.batteryPercent >= 0) {
        if (hw.batteryPercent < 20) applyCap(AiTier::RulesOnly);
        else if (hw.batteryPercent < 50) applyCap(AiTier::Tiny);
    }
    if (thermal01 >= 0.95) applyCap(AiTier::RulesOnly);
    else if (thermal01 >= 0.85) applyCap(AiTier::Tiny);
    if (hw.isRaspberryPi) applyCap(AiTier::Small);

    for (int i = static_cast<int>(cap); i >= static_cast<int>(AiTier::RulesOnly); --i) {
        AiTier t = static_cast<AiTier>(i);
        if (canRun(specFor(t), hw)) return t;
    }
    return AiTier::RulesOnly;
}

std::vector<AiTier> fallbackChain(AiTier t) {
    std::vector<AiTier> out;
    if (t == AiTier::Off) return {AiTier::Off};
    for (int i = static_cast<int>(t); i >= static_cast<int>(AiTier::RulesOnly); --i)
        out.push_back(static_cast<AiTier>(i));
    return out;
}

int recommendQuantizationBits(const HardwareInfo& hw) {
    if (hw.ramGB > 0 && hw.ramGB < 8) return 4;
    if (hw.ramGB >= 32 && gpuScore(hw) >= 70) return 8;  // quality headroom
    return 4;  // default: 4-bit keeps Director latency inside budget
}

double estimateLatencyMs(const AiModelSpec& spec, const HardwareInfo& hw) {
    if (spec.latencyMs <= 0) return 0;
    const double cpu = cpuScore(hw);
    // Reference spec measured at cpuScore 55; clamp the extrapolation.
    const double scale = cpu > 0 ? std::clamp(55.0 / cpu, 0.45, 3.5) : 1.8;
    double ms = spec.latencyMs * scale;
    // Discrete GPU offload roughly halves Medium+ latency when VRAM fits.
    if (spec.vramMB > 0 && hw.vramGB * 1024 >= spec.vramMB &&
        gpuScore(hw) >= 55)
        ms *= 0.5;
    return ms;
}

double estimateTokensPerSec(const AiModelSpec& spec, const HardwareInfo& hw) {
    if (spec.tokensPerSec <= 0) return 0;
    const double cpu = cpuScore(hw);
    const double scale = cpu > 0 ? std::clamp(cpu / 55.0, 0.3, 2.2) : 0.55;
    double tps = spec.tokensPerSec * scale;
    if (spec.vramMB > 0 && hw.vramGB * 1024 >= spec.vramMB &&
        gpuScore(hw) >= 55)
        tps *= 2.0;
    return tps;
}

const char* aiTierName(AiTier t) {
    switch (t) {
        case AiTier::Off: return "off";
        case AiTier::RulesOnly: return "rules-only";
        case AiTier::Tiny: return "tiny";
        case AiTier::Small: return "small";
        case AiTier::Medium: return "medium";
        case AiTier::Large: return "large";
    }
    return "rules-only";
}
AiTier aiTierFromName(const std::string& name, AiTier fallback) {
    for (int i = 0; i < kCount; ++i) {
        AiTier t = static_cast<AiTier>(i);
        if (name == aiTierName(t)) return t;
    }
    return fallback;
}

} // namespace lumen::perfprofile

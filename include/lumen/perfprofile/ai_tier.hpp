// LUMEN perfprofile: local AI model tier selection.
// Offline/zero-cost: every tier is a local model (or rules-only). Selection
// is conservative: RAM headroom for the show itself is reserved first, and
// battery/thermal pressure caps the tier before capability is considered.
#pragma once
#include "lumen/perfprofile/hardware.hpp"
#include "lumen/perfprofile/profile.hpp"
#include <string>
#include <vector>

namespace lumen::perfprofile {

enum class AiTier { Off, RulesOnly, Tiny, Small, Medium, Large };

struct AiModelSpec {
    AiTier tier;
    const char* name;         // indicative local model class, not a download
    double paramsB;           // billions of parameters (0 for rules)
    int ramMB;                // resident RAM incl. KV cache at spec context
    int vramMB;               // 0 = CPU inference
    double latencyMs;         // reference Director decision latency
    double tokensPerSec;      // reference copilot generation rate
    int contextTokens;
    bool director;            // audio-reactive lighting decisions
    bool copilot;             // natural-language show assistant
    bool vision;              // camera/stage analysis
    bool voice;               // local speech in/out
    int quantizationBits;     // recommended weight quantization
};

const AiModelSpec& specFor(AiTier t);
std::vector<AiModelSpec> allSpecs();  // ascending capability

// Can this spec run while reserving `reserveRamGB` for show/render/OS?
bool canRun(const AiModelSpec& spec, const HardwareInfo& hw,
            double reserveRamGB = 3.0);

// Highest tier that fits, capped by power mode + battery. thermal01 in
// [0,1]: >=0.85 caps at Tiny, >=0.95 caps at RulesOnly.
AiTier selectAiTier(const HardwareInfo& hw, PowerMode power,
                    double thermal01 = 0.0);

// Descending fallback chain starting at `t` down to RulesOnly (never Off:
// rules are the always-available safety net for the Director).
std::vector<AiTier> fallbackChain(AiTier t);

int recommendQuantizationBits(const HardwareInfo& hw);
// Latency scaled from the reference spec by this machine's CPU score.
double estimateLatencyMs(const AiModelSpec& spec, const HardwareInfo& hw);
double estimateTokensPerSec(const AiModelSpec& spec, const HardwareInfo& hw);

const char* aiTierName(AiTier t);
AiTier aiTierFromName(const std::string& name, AiTier fallback = AiTier::RulesOnly);

} // namespace lumen::perfprofile

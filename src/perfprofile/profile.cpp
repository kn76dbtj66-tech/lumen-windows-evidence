#include "lumen/perfprofile/profile.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <sstream>

namespace lumen::perfprofile {
namespace {
int scaleInt(int v, double f, int floorV) {
    return std::max(floorV, static_cast<int>(std::lround(v * f)));
}
} // namespace

QualityProfile presetFor(Tier tier, PowerMode power) {
    QualityProfile p;
    p.tier = tier;
    p.power = power;
    switch (tier) {
        case Tier::Potato:
            p.renderScale = 0.50; p.volumetricSteps = 8; p.shadowResolution = 0;
            p.maxBeams = 16; p.maxParticles = 500; p.antialiasSamples = 0;
            p.reflections = false; p.softShadows = false; p.backgroundBlur = false;
            p.textureMaxSize = 512; p.targetFps = 30; p.visualizerHz = 30;
            p.aiUpdateHz = 2; p.uiAnimationScale = 0.0; p.beamLodDistanceM = 15;
            break;
        case Tier::Low:
            p.renderScale = 0.65; p.volumetricSteps = 16; p.shadowResolution = 512;
            p.maxBeams = 32; p.maxParticles = 1500; p.antialiasSamples = 0;
            p.reflections = false; p.softShadows = false; p.backgroundBlur = false;
            p.textureMaxSize = 512; p.targetFps = 30; p.visualizerHz = 30;
            p.aiUpdateHz = 5; p.uiAnimationScale = 0.5; p.beamLodDistanceM = 25;
            break;
        case Tier::Medium:
            p.renderScale = 0.85; p.volumetricSteps = 32; p.shadowResolution = 1024;
            p.maxBeams = 64; p.maxParticles = 4000; p.antialiasSamples = 2;
            p.reflections = false; p.softShadows = false; p.backgroundBlur = true;
            p.textureMaxSize = 1024; p.targetFps = 60; p.visualizerHz = 60;
            p.aiUpdateHz = 10; p.uiAnimationScale = 1.0; p.beamLodDistanceM = 40;
            break;
        case Tier::High:
            p.renderScale = 1.0; p.volumetricSteps = 48; p.shadowResolution = 2048;
            p.maxBeams = 128; p.maxParticles = 10000; p.antialiasSamples = 4;
            p.reflections = true; p.softShadows = true; p.backgroundBlur = true;
            p.textureMaxSize = 2048; p.targetFps = 60; p.visualizerHz = 60;
            p.aiUpdateHz = 15; p.uiAnimationScale = 1.0; p.beamLodDistanceM = 70;
            break;
        case Tier::Ultra:
            p.renderScale = 1.25; p.volumetricSteps = 72; p.shadowResolution = 4096;
            p.maxBeams = 256; p.maxParticles = 25000; p.antialiasSamples = 8;
            p.reflections = true; p.softShadows = true; p.backgroundBlur = true;
            p.textureMaxSize = 4096; p.targetFps = 120; p.visualizerHz = 120;
            p.aiUpdateHz = 20; p.uiAnimationScale = 1.0; p.beamLodDistanceM = 120;
            break;
    }

    switch (power) {
        case PowerMode::BatterySaver:
            p.renderScale *= 0.75;
            p.volumetricSteps = scaleInt(p.volumetricSteps, 0.5, 4);
            p.maxBeams = scaleInt(p.maxBeams, 0.6, 8);
            p.maxParticles = scaleInt(p.maxParticles, 0.4, 0);
            p.antialiasSamples = 0;
            p.reflections = false; p.softShadows = false; p.backgroundBlur = false;
            p.targetFps = std::min(p.targetFps, 30);
            p.visualizerHz = std::min(p.visualizerHz, 30);
            p.aiUpdateHz = std::max(1, p.aiUpdateHz / 2);
            p.uiAnimationScale = 0.0;
            break;
        case PowerMode::Balanced:
            break;
        case PowerMode::Performance:
            p.renderScale = std::min(1.25, p.renderScale * 1.1);
            p.volumetricSteps = scaleInt(p.volumetricSteps, 1.25, 4);
            p.maxParticles = scaleInt(p.maxParticles, 1.5, 0);
            if (tier >= Tier::Medium) p.targetFps = std::max(p.targetFps, 60);
            break;
        case PowerMode::MaxPerformance:
            // Only lifts caps the tier can plausibly sustain; Potato/Low
            // stay fps-capped so a weak machine is not set up to stutter.
            p.renderScale = std::min(1.5, p.renderScale * 1.2);
            p.volumetricSteps = scaleInt(p.volumetricSteps, 1.5, 4);
            p.maxBeams = scaleInt(p.maxBeams, 1.5, 8);
            p.maxParticles = scaleInt(p.maxParticles, 2.0, 0);
            if (tier >= Tier::High) { p.targetFps = 120; p.visualizerHz = 120; }
            else if (tier == Tier::Medium) { p.targetFps = 60; p.visualizerHz = 60; }
            break;
    }
    p.name = std::string(powerModeName(power)) + "-" + tierName(tier);
    clampProfile(p);
    return p;
}

QualityProfile profileFor(const HardwareInfo& hw, PowerMode power) {
    QualityProfile p = presetFor(classify(hw).tier, power);
    return applyBattery(p, hw.batteryPercent, hw.onBattery);
}

QualityProfile applyBattery(QualityProfile p, int batteryPercent, bool onBattery) {
    if (!onBattery || batteryPercent < 0 || batteryPercent >= 50) return p;
    if (batteryPercent >= 20) {           // mild derate
        p.renderScale *= 0.9;
        p.volumetricSteps = scaleInt(p.volumetricSteps, 0.75, 4);
        p.backgroundBlur = false;
        p.aiUpdateHz = std::max(1, p.aiUpdateHz * 3 / 4);
    } else {                              // critical: protect the show
        p.renderScale *= 0.7;
        p.volumetricSteps = scaleInt(p.volumetricSteps, 0.5, 4);
        p.maxParticles = scaleInt(p.maxParticles, 0.4, 0);
        p.reflections = false; p.softShadows = false; p.backgroundBlur = false;
        p.antialiasSamples = 0;
        p.targetFps = std::min(p.targetFps, 30);
        p.visualizerHz = std::min(p.visualizerHz, 30);
        p.aiUpdateHz = std::max(1, p.aiUpdateHz / 2);
        p.uiAnimationScale = 0.0;
    }
    clampProfile(p);
    return p;
}

bool stepDown(QualityProfile& p) {
    // Cheapest-visual-loss first; returns false only at the absolute floor.
    if (p.backgroundBlur) { p.backgroundBlur = false; return true; }
    if (p.reflections) { p.reflections = false; return true; }
    if (p.softShadows) { p.softShadows = false; return true; }
    if (p.maxParticles > 0) { p.maxParticles /= 2; return true; }
    if (p.volumetricSteps > 4) {
        p.volumetricSteps = std::max(4, p.volumetricSteps * 3 / 4); return true;
    }
    if (p.antialiasSamples > 0) { p.antialiasSamples /= 2; return true; }
    if (p.renderScale > 0.4) {
        p.renderScale = std::max(0.4, p.renderScale * 0.85); return true;
    }
    if (p.shadowResolution > 0) { p.shadowResolution /= 2; return true; }
    if (p.maxBeams > 8) { p.maxBeams = std::max(8, p.maxBeams * 3 / 4); return true; }
    if (p.visualizerHz > 15) { p.visualizerHz = std::max(15, p.visualizerHz / 2); return true; }
    if (p.aiUpdateHz > 1) { p.aiUpdateHz = std::max(1, p.aiUpdateHz / 2); return true; }
    if (p.uiAnimationScale > 0) { p.uiAnimationScale = 0; return true; }
    return false;
}

bool stepUp(QualityProfile& p, const QualityProfile& ceiling) {
    // Restore in reverse priority, never beyond the ceiling preset.
    if (p.uiAnimationScale < ceiling.uiAnimationScale) {
        p.uiAnimationScale = ceiling.uiAnimationScale; return true; }
    if (p.aiUpdateHz < ceiling.aiUpdateHz) {
        p.aiUpdateHz = std::min(ceiling.aiUpdateHz, p.aiUpdateHz * 2); return true; }
    if (p.visualizerHz < ceiling.visualizerHz) {
        p.visualizerHz = std::min(ceiling.visualizerHz, p.visualizerHz * 2); return true; }
    if (p.maxBeams < ceiling.maxBeams) {
        p.maxBeams = std::min(ceiling.maxBeams, p.maxBeams * 4 / 3 + 1); return true; }
    if (p.shadowResolution < ceiling.shadowResolution) {
        p.shadowResolution = p.shadowResolution == 0
            ? std::min(512, ceiling.shadowResolution)
            : std::min(ceiling.shadowResolution, p.shadowResolution * 2);
        return true; }
    if (p.renderScale < ceiling.renderScale - 1e-9) {
        p.renderScale = std::min(ceiling.renderScale, p.renderScale / 0.85); return true; }
    if (p.antialiasSamples < ceiling.antialiasSamples) {
        p.antialiasSamples = p.antialiasSamples == 0 ? 2
            : std::min(ceiling.antialiasSamples, p.antialiasSamples * 2);
        return true; }
    if (p.volumetricSteps < ceiling.volumetricSteps) {
        p.volumetricSteps = std::min(ceiling.volumetricSteps,
                                     p.volumetricSteps * 4 / 3 + 1);
        return true; }
    if (p.maxParticles < ceiling.maxParticles) {
        p.maxParticles = std::min(ceiling.maxParticles,
                                  std::max(250, p.maxParticles * 2));
        return true; }
    if (ceiling.softShadows && !p.softShadows) { p.softShadows = true; return true; }
    if (ceiling.reflections && !p.reflections) { p.reflections = true; return true; }
    if (ceiling.backgroundBlur && !p.backgroundBlur) {
        p.backgroundBlur = true; return true; }
    return false;
}

QualityProfile degraded(QualityProfile p, int steps) {
    for (int i = 0; i < steps; ++i) if (!stepDown(p)) break;
    return p;
}

double qualityScore(const QualityProfile& p) {
    double s = 0;
    s += std::clamp(p.renderScale / 1.25, 0.0, 1.0) * 25;
    s += std::clamp(p.volumetricSteps / 72.0, 0.0, 1.0) * 20;
    s += std::clamp(p.maxBeams / 256.0, 0.0, 1.0) * 12;
    s += std::clamp(p.maxParticles / 25000.0, 0.0, 1.0) * 8;
    s += std::clamp(p.shadowResolution / 4096.0, 0.0, 1.0) * 8;
    s += std::clamp(p.antialiasSamples / 8.0, 0.0, 1.0) * 7;
    s += (p.reflections ? 6 : 0) + (p.softShadows ? 4 : 0) +
         (p.backgroundBlur ? 3 : 0);
    s += std::clamp(p.textureMaxSize / 4096.0, 0.0, 1.0) * 7;
    return std::clamp(s, 0.0, 100.0);
}

double estimateFrameMs(const QualityProfile& p, const HardwareInfo& hw) {
    // Reference-scene cost at 1080p on a score-50 GPU, scaled by GPU score.
    const double pixels = p.renderScale * p.renderScale;
    double ms = 1.2;                                            // base/UI
    ms += pixels * (p.volumetricSteps / 32.0) *
          std::min(2.0, p.maxBeams / 64.0) * 3.2;               // volumetrics
    ms += pixels * (1.0 + p.antialiasSamples * 0.35) * 1.1;     // shading/AA
    if (p.shadowResolution > 0)
        ms += std::pow(p.shadowResolution / 1024.0, 2) * 0.45;
    if (p.reflections) ms += pixels * 1.6;
    if (p.softShadows) ms += 0.5;
    if (p.backgroundBlur) ms += 0.7;
    ms += p.maxParticles / 10000.0 * 0.6;
    const double g = gpuScore(hw);
    const double scale = g > 0 ? 50.0 / std::max(8.0, g) : 1.4;  // unknown: pessimistic
    return ms * scale;
}

double estimateVramMB(const QualityProfile& p) {
    const double frame = 1920.0 * 1080 * 4 / 1048576.0;  // ~7.9 MB/buffer
    double mb = frame * p.renderScale * p.renderScale *
                (3 + p.antialiasSamples);                 // colour/depth/MSAA
    if (p.shadowResolution > 0)
        mb += std::pow(p.shadowResolution, 2) * 4 / 1048576.0;
    mb += std::pow(p.textureMaxSize, 2) * 4 / 1048576.0 * 6;  // texture set
    mb += p.maxParticles * 32.0 / 1048576.0;
    mb += 64;                                                  // meshes/UI atlas
    return mb;
}

bool fits(const QualityProfile& p, const HardwareInfo& hw) {
    const double budgetMs = 1000.0 / std::max(1, p.targetFps);
    if (estimateFrameMs(p, hw) > budgetMs) return false;
    if (hw.vramGB > 0 && estimateVramMB(p) > hw.vramGB * 1024 * 0.8)
        return false;
    if (hw.ramGB > 0 && hw.ramGB < 3.5 && p.tier > Tier::Potato) return false;
    return true;
}

void clampProfile(QualityProfile& p) {
    p.renderScale = std::clamp(p.renderScale, 0.4, 1.5);
    p.volumetricSteps = std::clamp(p.volumetricSteps, 4, 128);
    p.shadowResolution = std::clamp(p.shadowResolution, 0, 8192);
    p.maxBeams = std::clamp(p.maxBeams, 1, 512);
    p.maxParticles = std::clamp(p.maxParticles, 0, 100000);
    p.antialiasSamples = std::clamp(p.antialiasSamples, 0, 8);
    p.textureMaxSize = std::clamp(p.textureMaxSize, 128, 8192);
    p.targetFps = std::clamp(p.targetFps, 10, 240);
    p.visualizerHz = std::clamp(p.visualizerHz, 5, 240);
    p.aiUpdateHz = std::clamp(p.aiUpdateHz, 1, 60);
    p.uiAnimationScale = std::clamp(p.uiAnimationScale, 0.0, 1.0);
    p.beamLodDistanceM = std::clamp(p.beamLodDistanceM, 5, 300);
}

bool isValid(const QualityProfile& p) {
    QualityProfile c = p;
    clampProfile(c);
    return c.renderScale == p.renderScale &&
           c.volumetricSteps == p.volumetricSteps &&
           c.shadowResolution == p.shadowResolution &&
           c.maxBeams == p.maxBeams && c.maxParticles == p.maxParticles &&
           c.antialiasSamples == p.antialiasSamples &&
           c.textureMaxSize == p.textureMaxSize &&
           c.targetFps == p.targetFps && c.visualizerHz == p.visualizerHz &&
           c.aiUpdateHz == p.aiUpdateHz &&
           c.uiAnimationScale == p.uiAnimationScale &&
           c.beamLodDistanceM == p.beamLodDistanceM;
}

std::string serialize(const QualityProfile& p) {
    char buf[1024];
    std::snprintf(buf, sizeof(buf),
        "name=%s\ntier=%s\npower=%s\nrenderScale=%.3f\nvolumetricSteps=%d\n"
        "shadowResolution=%d\nmaxBeams=%d\nmaxParticles=%d\nantialiasSamples=%d\n"
        "reflections=%d\nsoftShadows=%d\nbackgroundBlur=%d\ntextureMaxSize=%d\n"
        "targetFps=%d\nvisualizerHz=%d\naiUpdateHz=%d\nuiAnimationScale=%.3f\n"
        "beamLodDistanceM=%d\n",
        p.name.c_str(), tierName(p.tier), powerModeName(p.power),
        p.renderScale, p.volumetricSteps, p.shadowResolution, p.maxBeams,
        p.maxParticles, p.antialiasSamples, p.reflections ? 1 : 0,
        p.softShadows ? 1 : 0, p.backgroundBlur ? 1 : 0, p.textureMaxSize,
        p.targetFps, p.visualizerHz, p.aiUpdateHz, p.uiAnimationScale,
        p.beamLodDistanceM);
    return buf;
}

std::optional<QualityProfile> parseProfile(const std::string& text) {
    std::map<std::string, std::string> kv;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (!v.empty() && v.back() == '\r') v.pop_back();
        kv[k] = v;
    }
    if (kv.empty()) return std::nullopt;
    QualityProfile p;
    auto getD = [&](const char* k, double d) {
        auto it = kv.find(k);
        if (it == kv.end()) return d;
        try { return std::stod(it->second); } catch (...) { return d; }
    };
    auto getI = [&](const char* k, int d) {
        return static_cast<int>(getD(k, d));
    };
    auto getB = [&](const char* k, bool d) {
        auto it = kv.find(k);
        if (it == kv.end()) return d;
        return it->second == "1" || it->second == "true";
    };
    if (auto it = kv.find("name"); it != kv.end()) p.name = it->second;
    if (auto it = kv.find("tier"); it != kv.end()) p.tier = tierFromName(it->second);
    if (auto it = kv.find("power"); it != kv.end())
        p.power = powerModeFromName(it->second);
    p.renderScale = getD("renderScale", p.renderScale);
    p.volumetricSteps = getI("volumetricSteps", p.volumetricSteps);
    p.shadowResolution = getI("shadowResolution", p.shadowResolution);
    p.maxBeams = getI("maxBeams", p.maxBeams);
    p.maxParticles = getI("maxParticles", p.maxParticles);
    p.antialiasSamples = getI("antialiasSamples", p.antialiasSamples);
    p.reflections = getB("reflections", p.reflections);
    p.softShadows = getB("softShadows", p.softShadows);
    p.backgroundBlur = getB("backgroundBlur", p.backgroundBlur);
    p.textureMaxSize = getI("textureMaxSize", p.textureMaxSize);
    p.targetFps = getI("targetFps", p.targetFps);
    p.visualizerHz = getI("visualizerHz", p.visualizerHz);
    p.aiUpdateHz = getI("aiUpdateHz", p.aiUpdateHz);
    p.uiAnimationScale = getD("uiAnimationScale", p.uiAnimationScale);
    p.beamLodDistanceM = getI("beamLodDistanceM", p.beamLodDistanceM);
    clampProfile(p);  // hostile/corrupt files can never exceed safe ranges
    return p;
}

const char* powerModeName(PowerMode m) {
    switch (m) {
        case PowerMode::BatterySaver: return "battery-saver";
        case PowerMode::Balanced: return "balanced";
        case PowerMode::Performance: return "performance";
        case PowerMode::MaxPerformance: return "max-performance";
    }
    return "balanced";
}
PowerMode powerModeFromName(const std::string& name, PowerMode fallback) {
    for (PowerMode m : {PowerMode::BatterySaver, PowerMode::Balanced,
                        PowerMode::Performance, PowerMode::MaxPerformance})
        if (name == powerModeName(m)) return m;
    return fallback;
}

} // namespace lumen::perfprofile

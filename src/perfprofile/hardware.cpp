#include "lumen/perfprofile/hardware.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <thread>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX  // keep windows.h min/max macros out of std::min/std::max
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <sys/sysctl.h>
#include <sys/types.h>
#elif defined(__linux__)
#include <unistd.h>
#endif

namespace lumen::perfprofile {
namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return s;
}
bool has(const std::string& s, const char* needle) {
    return s.find(needle) != std::string::npos;
}
double envDouble(const char* key, double fallback) {
    const char* v = std::getenv(key);
    if (!v || !*v) return fallback;
    char* end = nullptr;
    double d = std::strtod(v, &end);
    return end != v ? d : fallback;
}
int envInt(const char* key, int fallback) {
    return static_cast<int>(envDouble(key, fallback));
}
double interp(double x, const double pts[][2], int n) {
    if (x <= pts[0][0]) return pts[0][1];
    for (int i = 1; i < n; ++i) {
        if (x <= pts[i][0]) {
            double t = (x - pts[i - 1][0]) / (pts[i][0] - pts[i - 1][0]);
            return pts[i - 1][1] + t * (pts[i][1] - pts[i - 1][1]);
        }
    }
    return pts[n - 1][1];
}

} // namespace

GpuClass classifyGpuName(const std::string& rawName) {
    const std::string n = lower(rawName);
    if (n.empty()) return GpuClass::Unknown;
    if (has(n, "llvmpipe") || has(n, "swiftshader") || has(n, "software") ||
        has(n, "microsoft basic"))
        return GpuClass::Software;
    if (has(n, "apple m") || has(n, "apple gpu")) return GpuClass::AppleSilicon;
    // Discrete high first: model numbers overlap across classes.
    static const char* high[] = {"rtx 4090", "rtx 4080", "rtx 4070 ti",
        "rtx 3090", "rtx 3080", "rx 7900", "rx 7800", "rx 6950", "rx 6900"};
    for (auto* s : high) if (has(n, s)) return GpuClass::DiscreteHigh;
    static const char* mid[] = {"rtx 4070", "rtx 4060", "rtx 3070", "rtx 3060",
        "rx 7700", "rx 7600", "rx 6750", "rx 6700", "arc a770", "arc a750"};
    for (auto* s : mid) if (has(n, s)) return GpuClass::DiscreteMid;
    static const char* entry[] = {"rtx 4050", "rtx 3050", "gtx 1660",
        "gtx 1650", "gtx 1050", "rx 6600", "rx 6500", "rx 6400", "arc a380",
        "quadro", "radeon pro"};
    for (auto* s : entry) if (has(n, s)) return GpuClass::DiscreteEntry;
    if (has(n, "iris xe") || has(n, "iris(r) xe") || has(n, "780m") || has(n, "680m") ||
        has(n, "radeon 760m") || has(n, "arc graphics"))
        return GpuClass::IntegratedHigh;
    static const char* igpu[] = {"uhd", "hd graphics", "iris", "vega",
        "radeon graphics", "mali", "videocore", "adreno", "powervr",
        "intel graphics", "amd radeon(tm) graphics"};
    for (auto* s : igpu) if (has(n, s)) return GpuClass::Integrated;
    if (has(n, "nvidia") || has(n, "geforce") || has(n, "radeon rx"))
        return GpuClass::DiscreteEntry;  // known discrete, unknown model
    return GpuClass::Unknown;
}

double ramScore(double ramGB) {
    if (ramGB <= 0) return 0;
    static const double pts[][2] = {{1, 2}, {2, 8}, {4, 22}, {8, 45},
                                    {12, 58}, {16, 70}, {24, 82}, {32, 90},
                                    {64, 100}};
    return interp(ramGB, pts, 9);
}

double cpuScore(const HardwareInfo& hw) {
    if (hw.logicalCores <= 0) return 0;
    const int physical = hw.physicalCores > 0
        ? hw.physicalCores
        : std::max(1, hw.logicalCores / 2);
    static const double corePts[][2] = {{1, 5}, {2, 18}, {4, 38}, {6, 52},
                                        {8, 65}, {12, 78}, {16, 88}, {24, 96},
                                        {32, 100}};
    double score = interp(physical, corePts, 9);
    // SMT threads add throughput but with diminishing value.
    if (hw.logicalCores > physical)
        score += std::min(6.0, (hw.logicalCores - physical) * 0.75);
    if (hw.cpuFreqGHz > 0) {  // 2.0 GHz neutral, +/- up to 12 points
        score += std::clamp((hw.cpuFreqGHz - 2.0) * 6.0, -12.0, 12.0);
    }
    if (hw.singleThreadScore >= 0)  // measured benchmark beats the model
        score = 0.55 * score + 0.45 * std::clamp(hw.singleThreadScore, 0.0, 100.0);
    if (hw.isRaspberryPi) score = std::min(score, 30.0);
    return std::clamp(score, 0.0, 100.0);
}

double gpuScore(const HardwareInfo& hw) {
    double base = 0;
    switch (hw.gpu) {
        case GpuClass::Unknown: return 0;
        case GpuClass::Software: base = 4; break;
        case GpuClass::Integrated: base = 25; break;
        case GpuClass::IntegratedHigh: base = 45; break;
        case GpuClass::DiscreteEntry: base = 58; break;
        case GpuClass::DiscreteMid: base = 78; break;
        case GpuClass::DiscreteHigh: base = 95; break;
        case GpuClass::AppleSilicon: {
            const std::string n = lower(hw.gpuName);
            base = has(n, "m4") || has(n, "max") || has(n, "ultra") ? 88
                 : has(n, "m3") || has(n, "pro") ? 74
                 : has(n, "m2") ? 62 : 52;  // base M1 class
            break;
        }
    }
    if (hw.vramGB > 0 && hw.gpu != GpuClass::AppleSilicon) {
        static const double vpts[][2] = {{2, -8}, {4, -3}, {6, 0},
                                         {8, 3}, {12, 6}, {16, 8}, {24, 10}};
        base += interp(hw.vramGB, vpts, 7);
    }
    return std::clamp(base, 0.0, 100.0);
}

double confidence(const HardwareInfo& hw) {
    double known = 0, total = 0;
    auto add = [&](bool ok, double w) { total += w; if (ok) known += w; };
    add(hw.logicalCores > 0, 3);
    add(hw.physicalCores > 0, 1);
    add(hw.cpuFreqGHz > 0 || hw.singleThreadScore >= 0, 1);
    add(hw.ramGB > 0, 3);
    add(hw.gpu != GpuClass::Unknown, 3);
    add(hw.vramGB > 0 || hw.gpu == GpuClass::Integrated ||
        hw.gpu == GpuClass::AppleSilicon, 1);
    return total > 0 ? known / total : 0;
}

Tier tierFromScore(double s) {
    if (s >= 82) return Tier::Ultra;
    if (s >= 64) return Tier::High;
    if (s >= 44) return Tier::Medium;
    if (s >= 24) return Tier::Low;
    return Tier::Potato;
}

TierReport classify(const HardwareInfo& hw) {
    TierReport r;
    r.cpuScore = cpuScore(hw);
    r.ramScore = ramScore(hw.ramGB);
    r.gpuScore = gpuScore(hw);
    r.confidence = confidence(hw);

    // Weighted mean renormalised over known components only.
    double wsum = 0, acc = 0;
    auto add = [&](double score, double w, bool known) {
        if (known) { acc += score * w; wsum += w; }
    };
    add(r.cpuScore, 0.35, hw.logicalCores > 0);
    add(r.ramScore, 0.20, hw.ramGB > 0);
    add(r.gpuScore, 0.45, hw.gpu != GpuClass::Unknown);
    r.overallScore = wsum > 0 ? acc / wsum : 0;
    r.tier = tierFromScore(r.overallScore);

    // Hard caps: a show machine must not be promised quality it cannot
    // sustain because one strong component averaged out a weak one.
    auto cap = [&](Tier maxTier, const char* why) {
        if (static_cast<int>(r.tier) > static_cast<int>(maxTier)) {
            r.tier = maxTier;
            if (!r.rationale.empty()) r.rationale += "; ";
            r.rationale += why;
        }
    };
    if (hw.ramGB > 0 && hw.ramGB < 3.5) cap(Tier::Potato, "RAM < 3.5 GB");
    else if (hw.ramGB > 0 && hw.ramGB < 6) cap(Tier::Low, "RAM < 6 GB");
    else if (hw.ramGB > 0 && hw.ramGB < 12) cap(Tier::Medium, "RAM < 12 GB");
    if (hw.logicalCores > 0 && hw.logicalCores <= 2) cap(Tier::Low, "<=2 threads");
    if (hw.gpu == GpuClass::Software) cap(Tier::Potato, "software rendering");
    else if (hw.gpu == GpuClass::Integrated) cap(Tier::Medium, "integrated GPU");
    else if (hw.gpu == GpuClass::IntegratedHigh) cap(Tier::High, "high iGPU");
    if (hw.isRaspberryPi) cap(Tier::Low, "Raspberry Pi class");
    if (r.confidence < 0.4) cap(Tier::Medium, "low detection confidence");

    // Bottleneck = weakest known component.
    r.bottleneck = "none";
    double weakest = 101;
    auto consider = [&](double s, bool known, const char* name) {
        if (known && s < weakest) { weakest = s; r.bottleneck = name; }
    };
    consider(r.cpuScore, hw.logicalCores > 0, "cpu");
    consider(r.ramScore, hw.ramGB > 0, "ram");
    consider(r.gpuScore, hw.gpu != GpuClass::Unknown, "gpu");

    char buf[256];
    std::snprintf(buf, sizeof(buf),
                  "tier=%s score=%.0f (cpu %.0f ram %.0f gpu %.0f) "
                  "bottleneck=%s confidence=%.0f%%",
                  tierName(r.tier), r.overallScore, r.cpuScore, r.ramScore,
                  r.gpuScore, r.bottleneck.c_str(), r.confidence * 100);
    r.rationale = std::string(buf) +
                  (r.rationale.empty() ? "" : " caps: " + r.rationale);
    return r;
}

const char* tierName(Tier t) {
    switch (t) {
        case Tier::Potato: return "potato";
        case Tier::Low: return "low";
        case Tier::Medium: return "medium";
        case Tier::High: return "high";
        case Tier::Ultra: return "ultra";
    }
    return "low";
}
const char* gpuClassName(GpuClass g) {
    switch (g) {
        case GpuClass::Unknown: return "unknown";
        case GpuClass::Software: return "software";
        case GpuClass::Integrated: return "integrated";
        case GpuClass::IntegratedHigh: return "integrated-high";
        case GpuClass::DiscreteEntry: return "discrete-entry";
        case GpuClass::DiscreteMid: return "discrete-mid";
        case GpuClass::DiscreteHigh: return "discrete-high";
        case GpuClass::AppleSilicon: return "apple-silicon";
    }
    return "unknown";
}
Tier tierFromName(const std::string& name, Tier fallback) {
    const std::string n = lower(name);
    for (Tier t : {Tier::Potato, Tier::Low, Tier::Medium, Tier::High, Tier::Ultra})
        if (n == tierName(t)) return t;
    return fallback;
}

HardwareInfo detectHardware() {
    HardwareInfo hw;
#if defined(__aarch64__) || defined(__arm__) || defined(_M_ARM64)
    hw.isArm = true;
#endif
    const unsigned hc = std::thread::hardware_concurrency();
    if (hc > 0) hw.logicalCores = static_cast<int>(hc);

#if defined(__linux__)
    {
        std::ifstream f("/proc/cpuinfo");
        std::string line;
        int coresSeen = 0;
        while (std::getline(f, line)) {
            auto colon = line.find(':');
            if (colon == std::string::npos) continue;
            std::string key = lower(line.substr(0, colon));
            std::string val = line.substr(colon + 1);
            while (!val.empty() && val.front() == ' ') val.erase(val.begin());
            if (has(key, "model name") && hw.cpuName.empty()) hw.cpuName = val;
            if (has(key, "cpu cores")) coresSeen = std::atoi(val.c_str());
            if (has(key, "cpu mhz") && hw.cpuFreqGHz == 0)
                hw.cpuFreqGHz = std::atof(val.c_str()) / 1000.0;
            if (has(key, "model") && has(lower(val), "raspberry pi"))
                hw.isRaspberryPi = true;
        }
        if (coresSeen > 0) hw.physicalCores = coresSeen;
        if (has(lower(hw.cpuName), "raspberry") ||
            has(lower(hw.cpuName), "bcm2") || has(lower(hw.cpuName), "cortex-a76"))
            hw.isRaspberryPi = hw.isRaspberryPi || hw.isArm;
    }
    {
        std::ifstream f("/proc/meminfo");
        std::string key; long long kb = 0; std::string unit;
        while (f >> key >> kb >> unit) {
            if (key == "MemTotal:") hw.ramGB = kb / 1048576.0;
            if (key == "MemAvailable:") hw.ramAvailableGB = kb / 1048576.0;
        }
    }
    {
        std::ifstream bat("/sys/class/power_supply/BAT0/capacity");
        if (bat >> hw.batteryPercent) {
            hw.isLaptop = true;
            std::ifstream st("/sys/class/power_supply/BAT0/status");
            std::string s; if (st >> s) hw.onBattery = (s == "Discharging");
        }
        std::ifstream rot("/sys/block/sda/queue/rotational");
        int r = 1; if (rot >> r) hw.hasSsd = (r == 0);
        std::ifstream model("/proc/device-tree/model");
        std::string m; std::getline(model, m);
        if (has(lower(m), "raspberry pi")) hw.isRaspberryPi = true;
    }
#elif defined(_WIN32)
    {
        SYSTEM_INFO si{}; GetSystemInfo(&si);
        if (si.dwNumberOfProcessors > 0)
            hw.logicalCores = static_cast<int>(si.dwNumberOfProcessors);
        MEMORYSTATUSEX ms{}; ms.dwLength = sizeof(ms);
        if (GlobalMemoryStatusEx(&ms)) {
            hw.ramGB = ms.ullTotalPhys / 1073741824.0;
            hw.ramAvailableGB = ms.ullAvailPhys / 1073741824.0;
        }
        SYSTEM_POWER_STATUS ps{};
        if (GetSystemPowerStatus(&ps)) {
            hw.onBattery = ps.ACLineStatus == 0;
            if (ps.BatteryLifePercent != 255) {
                hw.batteryPercent = ps.BatteryLifePercent;
                hw.isLaptop = true;
            }
        }
    }
#elif defined(__APPLE__)
    {
        int n = 0; std::size_t sz = sizeof(n);
        if (sysctlbyname("hw.logicalcpu", &n, &sz, nullptr, 0) == 0 && n > 0)
            hw.logicalCores = n;
        sz = sizeof(n);
        if (sysctlbyname("hw.physicalcpu", &n, &sz, nullptr, 0) == 0 && n > 0)
            hw.physicalCores = n;
        std::uint64_t mem = 0; sz = sizeof(mem);
        if (sysctlbyname("hw.memsize", &mem, &sz, nullptr, 0) == 0)
            hw.ramGB = mem / 1073741824.0;
        char brand[128] = {}; sz = sizeof(brand);
        if (sysctlbyname("machdep.cpu.brand_string", brand, &sz, nullptr, 0) == 0)
            hw.cpuName = brand;
        if (hw.isArm && hw.gpu == GpuClass::Unknown) {
            hw.gpu = GpuClass::AppleSilicon;
            hw.gpuName = hw.cpuName.empty() ? "Apple Silicon" : hw.cpuName;
        }
    }
#endif

    // Explicit overrides (demo/QA/CI + GPU info the OS layer cannot see
    // without a graphics context; the renderer can pass its string here).
    hw.logicalCores = envInt("LUMEN_HW_CORES", hw.logicalCores);
    hw.physicalCores = envInt("LUMEN_HW_PHYSICAL_CORES", hw.physicalCores);
    hw.cpuFreqGHz = envDouble("LUMEN_HW_CPU_GHZ", hw.cpuFreqGHz);
    hw.ramGB = envDouble("LUMEN_HW_RAM_GB", hw.ramGB);
    hw.vramGB = envDouble("LUMEN_HW_VRAM_GB", hw.vramGB);
    hw.batteryPercent = envInt("LUMEN_HW_BATTERY", hw.batteryPercent);
    if (const char* g = std::getenv("LUMEN_HW_GPU_NAME"); g && *g) {
        hw.gpuName = g;
        hw.gpu = classifyGpuName(g);
    }
    if (hw.gpu == GpuClass::Unknown && !hw.gpuName.empty())
        hw.gpu = classifyGpuName(hw.gpuName);
    if (hw.physicalCores > hw.logicalCores && hw.logicalCores > 0)
        hw.physicalCores = hw.logicalCores;
    return hw;
}

} // namespace lumen::perfprofile

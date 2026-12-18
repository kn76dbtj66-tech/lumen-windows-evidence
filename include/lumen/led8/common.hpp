#pragma once
// LUMEN led8 -- LED depth layer 8 (foundation checkpoint, demo only).
//
// Scope: frame synchronisation / latency alignment across processors and
// walls (sync_timing.hpp), accessibility & legibility of what is shown on
// the wall -- contrast, colour-vision-deficiency simulation, text size vs
// viewing distance, caption reading speed (accessibility_legibility.hpp) --
// and install/commissioning schedule planning: CPM critical path, PERT
// deadline probability, crew-demand profile (install_schedule.hpp).
// ledvideo maps a raster, led2 plans patch/power/ports, led3 commissions
// calibration/config/mapping, led4 covers in-show health, show ops and
// rigging/thermal, led5 deployment transport/logistics/media, led6
// optics/camera, electrical depth and acceptance, led7 driver scan/PWM,
// curved/creative geometry and safety/compliance; led8 answers "do all the
// walls show the same frame at the same moment, can everyone in the room
// actually read and distinguish what is on them, and will the install
// finish on time with the crew we have?"
//
// Everything is a pure, deterministic plan/preview computation on plain
// value types: no DMX, Art-Net, sACN, HDMI, SDI, network or any other
// physical output is produced or enabled (SAFETY.md / AGENTS.md demo-mode
// rule). Nothing is measured, polled, genlocked or transmitted; latencies
// are caller-supplied planning figures, the colour-vision simulation is a
// simplified model (not a medical or standards certification), contrast
// thresholds are planning guidance, and schedule probabilities are only as
// good as the estimates fed in.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::led8 {

enum class Severity { Info, Warning, Error };
inline const char* toString(Severity s) {
    switch (s) {
        case Severity::Info: return "info";
        case Severity::Warning: return "warning";
        case Severity::Error: return "error";
    }
    return "warning";
}

// One validation/planning finding. `code` is stable/machine-readable,
// `message` is for humans, `subjectId` names the node / colour / task it
// belongs to (empty = whole plan).
struct Issue {
    Severity severity = Severity::Warning;
    std::string code;
    std::string message;
    std::string subjectId;
    bool operator==(const Issue&) const = default;
};
using IssueList = std::vector<Issue>;

inline bool hasErrors(const IssueList& issues) {
    for (const auto& i : issues)
        if (i.severity == Severity::Error) return true;
    return false;
}
inline std::size_t countSeverity(const IssueList& issues, Severity s) {
    std::size_t n = 0;
    for (const auto& i : issues)
        if (i.severity == s) ++n;
    return n;
}
inline void addIssue(IssueList& issues, Severity sev, std::string code,
                     std::string message, std::string subjectId = {}) {
    issues.push_back(Issue{sev, std::move(code), std::move(message),
                           std::move(subjectId)});
}

inline bool positiveFinite(double v) { return std::isfinite(v) && v > 0.0; }
inline bool nonNegativeFinite(double v) { return std::isfinite(v) && v >= 0.0; }
inline bool finiteIn(double v, double lo, double hi) {
    return std::isfinite(v) && v >= lo && v <= hi;
}
inline double clampd(double v, double lo, double hi) {
    if (!std::isfinite(v)) return lo;
    return v < lo ? lo : (v > hi ? hi : v);
}
inline double clamp01(double v) { return clampd(v, 0.0, 1.0); }
inline double lerp(double a, double b, double t) { return a + (b - a) * t; }
inline double degToRad(double deg) { return deg * 3.14159265358979323846 / 180.0; }
inline double radToDeg(double rad) { return rad * 180.0 / 3.14159265358979323846; }

// Mean / population standard deviation of finite values; 0 for empty input.
// Non-finite entries are skipped -- callers that must report them validate
// first (see analyseJitter).
inline double meanOf(const std::vector<double>& v) {
    double sum = 0.0;
    std::size_t n = 0;
    for (double x : v)
        if (std::isfinite(x)) { sum += x; ++n; }
    return n ? sum / static_cast<double>(n) : 0.0;
}
inline double stdDevOf(const std::vector<double>& v) {
    const double m = meanOf(v);
    double acc = 0.0;
    std::size_t n = 0;
    for (double x : v)
        if (std::isfinite(x)) { acc += (x - m) * (x - m); ++n; }
    return n ? std::sqrt(acc / static_cast<double>(n)) : 0.0;
}

// Percentile with linear interpolation (type-7, the common spreadsheet
// default) over finite values; `p` in [0,100]. 0 for empty input.
inline double percentileOf(std::vector<double> v, double p) {
    std::vector<double> f;
    for (double x : v)
        if (std::isfinite(x)) f.push_back(x);
    if (f.empty()) return 0.0;
    std::sort(f.begin(), f.end());
    const double rank = clampd(p, 0.0, 100.0) / 100.0 *
                        static_cast<double>(f.size() - 1);
    const std::size_t lo = static_cast<std::size_t>(std::floor(rank));
    const std::size_t hi = static_cast<std::size_t>(std::ceil(rank));
    return lerp(f[lo], f[hi], rank - static_cast<double>(lo));
}
inline double medianOf(const std::vector<double>& v) {
    return percentileOf(v, 50.0);
}

// Standard-normal CDF, for PERT deadline probabilities.
inline double normalCdf(double z) {
    if (!std::isfinite(z)) return z > 0 ? 1.0 : 0.0;
    return 0.5 * std::erfc(-z / std::sqrt(2.0));
}

inline std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 2);
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    const char* hex = "0123456789abcdef";
                    out += "\\u00";
                    out += hex[(c >> 4) & 0xF];
                    out += hex[c & 0xF];
                } else {
                    out += c;
                }
        }
    }
    return out;
}
inline std::string csvField(const std::string& s) {
    if (s.find_first_of(",\"\n\r") == std::string::npos) return s;
    std::string out = "\"";
    for (char c : s) out += (c == '"') ? "\"\"" : std::string(1, c);
    out += '"';
    return out;
}
// Stable short number formatting for exports (no locale, no trailing zeros).
inline std::string num(double v) {
    if (!std::isfinite(v)) return "0";
    if (v == std::trunc(v) && std::abs(v) < 1e15)
        return std::to_string(static_cast<std::int64_t>(v));
    std::string s = std::to_string(v);  // 6 decimals
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s.empty() || s == "-0" ? "0" : s;
}

}  // namespace lumen::led8

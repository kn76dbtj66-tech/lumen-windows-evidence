#pragma once
// LUMEN led16 -- LED depth layer 16 (foundation checkpoint, demo only).
//
// Scope: fire & egress planning around the wall -- t-squared design
// fire, smoke-layer filling vs RSET (detection/alarm/pre-movement/
// travel), exit flow capacity and required width, occupant load,
// cable fire load by jacket type, extinguisher coverage, emergency
// lighting, exit-sign legibility and battery duration
// (fire_egress.hpp); glare & contrast washout -- ambient reflected
// luminance, effective contrast ratio and its inverses, Stiles-
// Holladay veiling luminance, specular-reflection geometry, hood /
// louver cutoff, solid angle and a simplified UGR index
// (glare_contrast.hpp); and fasteners, anchors & fatigue -- bolt
// stress area, torque/preload, proof utilisation, friction-grip slip
// capacity, bolt shear, thread engagement, concrete anchor breakout
// (CCD-shaped), Basquin S-N life and Miner cumulative damage
// (fastener_fatigue.hpp).
// Earlier layers: ledvideo raster, led2 patch/power/ports, led3
// calibration/config/mapping, led4 health/show-ops/rigging, led5
// transport/logistics/media, led6 optics/electrical/acceptance, led7
// drive-scan/curved-creative/safety, led8 sync/accessibility/install,
// led9 receiving-topology/XR/service, led10 HDR/aging/solar, led11
// thermal-airflow/signal-integrity/power-quality, led12 seam
// uniformity/redundancy/wind-ballast, led13 acoustic-noise/vibration-
// isolation/deflection-expansion, led14 moisture-ingress/EMC-EMI/
// seismic-anchoring, led15 snow-ice/lightning-surge/corrosion.
// led16 answers "can everyone get out before the smoke layer drops,
// will ambient light and glare wash the picture out, and will the
// bolts/anchors holding the wall survive preload, slip and fatigue?"
//
// Pure deterministic plan/preview arithmetic: no DMX, Art-Net, sACN,
// HDMI, SDI, network or any physical output is produced or enabled
// (SAFETY.md / AGENTS.md demo-mode rule). Nothing is measured, polled
// or transmitted; occupant loads, luminances, torques and spectra are
// caller-supplied planning values and the models are documented
// simplifications -- in particular none of this is a fire-engineering,
// lighting-design or structural certification and never replaces a
// qualified engineer's sign-off / local codes.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::led16 {

enum class Severity { Info, Warning, Error };
inline const char* toString(Severity s) {
    switch (s) {
        case Severity::Info: return "info";
        case Severity::Warning: return "warning";
        case Severity::Error: return "error";
    }
    return "warning";
}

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
inline constexpr double kPi = 3.14159265358979323846;

inline double meanOf(const std::vector<double>& v) {
    double sum = 0.0; std::size_t n = 0;
    for (double x : v) if (std::isfinite(x)) { sum += x; ++n; }
    return n ? sum / static_cast<double>(n) : 0.0;
}
inline double percentileOf(std::vector<double> v, double p) {
    std::vector<double> f;
    for (double x : v) if (std::isfinite(x)) f.push_back(x);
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

inline std::string jsonEscape(const std::string& s) {
    std::string out; out.reserve(s.size() + 2);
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
                    out += "\\u00"; out += hex[(c >> 4) & 0xF];
                    out += hex[c & 0xF];
                } else out += c;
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
inline std::string num(double v) {
    if (!std::isfinite(v)) return "0";
    if (v == std::trunc(v) && std::abs(v) < 1e15)
        return std::to_string(static_cast<std::int64_t>(v));
    std::string s = std::to_string(v);
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s.empty() || s == "-0" ? "0" : s;
}

}  // namespace lumen::led16

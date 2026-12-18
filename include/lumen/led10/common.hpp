#pragma once
// LUMEN led10 -- LED depth layer 10 (foundation checkpoint, demo only).
//
// Scope: HDR electro-optical transfer / tone mapping / APL power limiting
// (hdr_tone.hpp), photometric aging & lifetime -- lumen depreciation,
// Arrhenius acceleration, junction-temperature derating, uneven-aging
// compensation, colour shift, replacement forecast (aging_lifetime.hpp),
// and outdoor solar geometry / daylight brightness demand / light
// trespass (solar_outdoor.hpp).
// Earlier layers: ledvideo raster mapping, led2 patch/power/ports, led3
// calibration/config/mapping, led4 health/show-ops/rigging, led5 transport/
// logistics/media, led6 optics/electrical/acceptance, led7 drive-scan/
// curved-creative/safety, led8 sync/accessibility/install-schedule, led9
// receiving topology/XR-anamorphic/service-ops.
// led10 answers "how does HDR content land on this wall's real peak, how
// fast does the wall fade and drift, and what does the sun demand of an
// outdoor wall hour by hour?"
//
// Everything is a pure, deterministic plan/preview computation on plain
// value types: no DMX, Art-Net, sACN, HDMI, SDI, network or any other
// physical output is produced or enabled (SAFETY.md / AGENTS.md demo-mode
// rule). Nothing is configured, measured, polled or transmitted; peaks,
// lifetimes, activation energies and solar figures are caller-supplied
// planning values, and the HLG/aging/clear-sky models are documented
// simplifications, not vendor or meteorological substitutes.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::led10 {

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

}  // namespace lumen::led10

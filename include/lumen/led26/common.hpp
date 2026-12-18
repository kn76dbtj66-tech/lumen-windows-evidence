#pragma once
// LUMEN led26 -- LED depth layer 26 (foundation checkpoint, demo only).
//
// Scope: excavation / trench planning for cable ducts and footing
// pits around LED installations -- battered cross-section and spoil
// volumes, depth vs a caller unsupported-depth limit, spoil setback
// and dewatering (excavation_trench.hpp); hot-work planning for
// welding, grinding and cutting mounts near LED kit -- clearance,
// radiant heat flux at the nearest combustible, heat input, fire
// -watch and permit completeness (hot_work.hpp); and powered-access
// (MEWP) planning for reaching the wall -- platform load vs caller
// rated capacity, ground bearing pressure, wind sail force and
// overturning screening, slope and overhead clearance
// (mewp_access.hpp).
// Earlier layers: ledvideo raster, led2 patch/power/ports, led3
// calibration/config/mapping, led4 health/show-ops/rigging-loads,
// led5 transport/logistics/media, led6 optics-camera/electrical/
// acceptance, led7 drive-scan/curved/safety, led8 sync/
// accessibility/install, led9 topology/XR/service, led10 HDR/
// aging/solar, led11 thermal/signal/power-quality, led12 seam/
// redundancy/wind-ballast, led13 acoustic/vibration-isolation/
// deflection, led14 moisture/EMC/seismic, led15 snow-ice/
// lightning/corrosion, led16 fire/glare/fastener-fatigue, led17
// soiling/carbon/heat, led18 hail/flood/skyglow, led19
// foundation/freeze-thaw/UV, led20 aeolian-sand/biofouling/
// viscoelastic-creep, led21 aeroelastic/cable-installation/crew-
// heat-stress, led22 ESD handling/indoor-air/lifting-rigging
// hardware, led23 manual-handling/fall-clearance/measurement-
// uncertainty, led24 arc-flash/vibration-exposure/refrigerant-leak,
// led25 confined-space/dust-exposure/laser-alignment.
// led26 is explicitly not led19 foundation geotechnics (this is the
// open cut itself -- support/batter, spoil and setback -- not
// bearing capacity of the finished footing), not led18 flood/
// drainage (dewatering here is pump count vs caller inflow, not
// site hydrology), not led16 fire/egress (this is ignition control
// at the workface and a fire-watch permit, not building escape),
// not led23 fall clearance or led22 lifting-rigging hardware (this
// is the access machine's load, ground pressure and wind envelope,
// not harness arrest distance or sling hardware), and not led12
// wind/ballast (that ballasts the structure; this screens sail
// force on the platform). No soil-class, hot-work, MEWP rating,
// wind-limit or ground-bearing database is bundled; every limit,
// rating and allowance is caller supplied.
//
// Pure deterministic plan/preview arithmetic: no DMX, Art-Net,
// sACN, HDMI, SDI, network or any physical output is produced or
// enabled (SAFETY.md / AGENTS.md demo-mode rule). Nothing is
// measured, dug, welded, lifted, driven or transmitted; depths,
// clearances, loads, wind speeds and all limits are caller-supplied
// planning values. Unknown or missing inputs are errors and are
// never treated as safe, adequate or conforming; no result here is
// an excavation design, a hot-work permit, a MEWP authorisation or
// any other certification, and no verdict substitutes for a
// qualified person's assessment or the machine/soil data on site.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::led26 {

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
inline constexpr double kGravity = 9.80665;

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

}  // namespace lumen::led26

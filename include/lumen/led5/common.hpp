#pragma once
// LUMEN led5 -- LED depth layer 5 (foundation checkpoint, demo only).
//
// Scope: deployment & content operations around an LED wall -- signal
// transport/distribution planning (transport.hpp), fleet inventory,
// packing, transport and firmware-rollout logistics (logistics.hpp), and
// the media content pipeline: ingest validation, transcode/storage sizing,
// playlist timelines, timecode and checksum manifests
// (media_pipeline.hpp). ledvideo maps a raster, led2 plans
// universes/power/ports, led3 commissions calibration/config/mapping and
// led4 covers in-show health, show ops and rigging/thermal environment;
// led5 answers "can the signal physically get there with redundancy, can
// the kit be packed/shipped/booked/maintained, and is the content fit to
// play on this wall?"
//
// Everything is a pure, deterministic plan/preview computation on plain
// value types: no DMX, Art-Net, sACN, HDMI, SDI, network or any other
// physical output is produced or enabled (SAFETY.md / AGENTS.md demo-mode
// rule). Nothing is polled, probed or transmitted; cable/fiber/truck
// figures are advisory planning estimates, never a substitute for the
// equipment manuals or qualified sign-off.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::led5 {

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
// `message` is for humans, `subjectId` names the hop / asset / clip it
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

}  // namespace lumen::led5

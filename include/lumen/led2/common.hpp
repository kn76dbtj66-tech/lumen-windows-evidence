#pragma once
// LUMEN led2 -- LED planning depth layer (foundation checkpoint, demo only).
//
// Scope: pixel patch planning (pixel_patch.hpp), electrical power sizing
// (power.hpp) and video-processor port mapping (processor.hpp). This layer
// complements lumen::ledvideo (wall geometry / raster mapping): led2 answers
// "how many universes, circuits, PSUs and processor ports do I need, and
// exactly where does each pixel / panel land?" before anything is rigged.
//
// Everything here is a pure, deterministic plan/preview computation on plain
// value types: no DMX, Art-Net, sACN or any other physical/network output is
// produced or enabled (SAFETY.md / AGENTS.md demo-mode rule). Universe and
// port numbers are virtual planning numbers. Results are advisory planning
// estimates, not a substitute for a qualified electrician / rigger sign-off.
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::led2 {

enum class Severity { Info, Warning, Error };

inline const char* toString(Severity s) {
    switch (s) {
        case Severity::Info: return "info";
        case Severity::Warning: return "warning";
        case Severity::Error: return "error";
    }
    return "warning";
}

// One validation finding. `code` is stable/machine-readable, `message` is for
// humans, `subjectId` names the run / circuit / processor it belongs to
// (empty = whole plan).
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
    issues.push_back(Issue{sev, std::move(code), std::move(message), std::move(subjectId)});
}

// Finite-and-positive guard used by every calculator: NaN/inf/<=0 inputs are
// reported as issues by callers, never silently propagated into a plan.
inline bool positiveFinite(double v) { return std::isfinite(v) && v > 0.0; }
inline bool finiteIn(double v, double lo, double hi) {
    return std::isfinite(v) && v >= lo && v <= hi;
}
inline double clampd(double v, double lo, double hi) {
    if (!std::isfinite(v)) return lo;
    return v < lo ? lo : (v > hi ? hi : v);
}

// Minimal JSON string escaping for the report exporters (no JSON dependency).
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
                    out += hex[(static_cast<unsigned char>(c) >> 4) & 0xF];
                    out += hex[static_cast<unsigned char>(c) & 0xF];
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
    for (char c : s) {
        if (c == '"') out += "\"\"";
        else out += c;
    }
    out += '"';
    return out;
}

} // namespace lumen::led2

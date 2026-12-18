#pragma once
// LUMEN led3 -- LED depth layer 3 (foundation checkpoint, demo only).
//
// Scope: panel calibration (calibration.hpp), video-processor configuration
// (processor_config.hpp) and content mapping (content_mapping.hpp). led2
// plans universes/power/ports, ledvideo maps a raster onto a wall; led3
// answers the commissioning questions: "will these panels match, how is the
// processor configured end-to-end, and exactly which content pixel lands on
// which panel pixel (rotation, gaps, curve, zones)?"
//
// Everything is a pure, deterministic plan/preview computation on plain value
// types: no DMX, Art-Net, sACN, HDMI or any other physical/network output is
// produced or enabled (SAFETY.md / AGENTS.md demo-mode rule). Processor and
// port numbers are virtual planning numbers; calibration results are
// advisory until verified with a real meter on the real wall.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::led3 {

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
// humans, `subjectId` names the panel / port / layer / zone it belongs to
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

inline bool positiveFinite(double v) { return std::isfinite(v) && v > 0.0; }
inline bool finiteIn(double v, double lo, double hi) {
    return std::isfinite(v) && v >= lo && v <= hi;
}
inline double clampd(double v, double lo, double hi) {
    if (!std::isfinite(v)) return lo;
    return v < lo ? lo : (v > hi ? hi : v);
}
inline double clamp01(double v) { return clampd(v, 0.0, 1.0); }

// Pixel-space rectangles. RectI for canvas/panel geometry, RectD for source
// (content) coordinates, which are fractional after scaling.
struct RectI {
    std::int64_t x = 0, y = 0, w = 0, h = 0;
    [[nodiscard]] std::int64_t area() const { return w > 0 && h > 0 ? w * h : 0; }
    [[nodiscard]] std::int64_t right() const { return x + w; }
    [[nodiscard]] std::int64_t bottom() const { return y + h; }
    [[nodiscard]] bool contains(std::int64_t px, std::int64_t py) const {
        return px >= x && px < right() && py >= y && py < bottom();
    }
    bool operator==(const RectI&) const = default;
};
struct RectD {
    double x = 0, y = 0, w = 0, h = 0;
    [[nodiscard]] double area() const { return w > 0 && h > 0 ? w * h : 0.0; }
    [[nodiscard]] double right() const { return x + w; }
    [[nodiscard]] double bottom() const { return y + h; }
    [[nodiscard]] bool contains(double px, double py) const {
        return px >= x && px < right() && py >= y && py < bottom();
    }
    bool operator==(const RectD&) const = default;
};
inline std::optional<RectI> intersect(const RectI& a, const RectI& b) {
    const std::int64_t x = std::max(a.x, b.x), y = std::max(a.y, b.y);
    const std::int64_t r = std::min(a.right(), b.right()), bo = std::min(a.bottom(), b.bottom());
    if (r <= x || bo <= y) return std::nullopt;
    return RectI{x, y, r - x, bo - y};
}
inline std::int64_t overlapArea(const RectI& a, const RectI& b) {
    const auto i = intersect(a, b);
    return i ? i->area() : 0;
}
inline bool containsRect(const RectI& outer, const RectI& inner) {
    return inner.x >= outer.x && inner.y >= outer.y && inner.right() <= outer.right() &&
           inner.bottom() <= outer.bottom();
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
// Fixed 6-decimal formatting with trailing zeros trimmed (stable exports).
inline std::string num(double v) {
    if (!std::isfinite(v)) return "0";
    std::string s = std::to_string(v); // 6 decimals
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    return s == "-0" ? "0" : s;
}

} // namespace lumen::led3

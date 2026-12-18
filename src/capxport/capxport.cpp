#include "lumen/capxport/capxport.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>

namespace lumen::capxport {
namespace {
bool finite(double v) noexcept { return std::isfinite(v); }
bool finite3(const Vec3& v) noexcept { return finite(v.x) && finite(v.y) && finite(v.z); }
double dist(const Vec3& a, const Vec3& b) noexcept {
    const double dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}
std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '%') o += "%25";
        else if (c == ' ') o += "%20";
        else if (c == '\n') o += "%0A";
        else if (c == '\r') o += "%0D";
        else o += c;
    }
    return o.empty() ? std::string("-") : o;
}
bool unesc(const std::string& s, std::string& out) {
    if (s == "-") { out.clear(); return true; }
    out.clear();
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') { out += s[i]; continue; }
        if (i + 2 >= s.size()) return false;
        const std::string h = s.substr(i + 1, 2);
        if (h == "25") out += '%';
        else if (h == "20") out += ' ';
        else if (h == "0A") out += '\n';
        else if (h == "0D") out += '\r';
        else return false;
        i += 2;
    }
    return true;
}
std::string num(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}
bool parse_num(const std::string& s, double& v) {
    try { std::size_t n = 0; v = std::stod(s, &n); return n == s.size() && finite(v); }
    catch (...) { return false; }
}
double mean_confidence(const GeometrySource& s) noexcept {
    if (s.items.empty()) return 0.0;
    double t = 0.0;
    for (const auto& i : s.items) t += i.confidence;
    return t / static_cast<double>(s.items.size());
}
}  // namespace

double unit_to_meters(Units u) noexcept {
    switch (u) {
        case Units::meters: return 1.0;
        case Units::centimeters: return 0.01;
        case Units::feet: return 0.3048;
        case Units::inches: return 0.0254;
    }
    return 1.0;
}
const char* to_string(SourceKind k) noexcept {
    switch (k) {
        case SourceKind::designer_manual: return "designer_manual";
        case SourceKind::camera_capture: return "camera_capture";
        case SourceKind::imported: return "imported";
    }
    return "designer_manual";
}
const char* to_string(Units u) noexcept {
    switch (u) {
        case Units::meters: return "meters";
        case Units::centimeters: return "centimeters";
        case Units::feet: return "feet";
        case Units::inches: return "inches";
    }
    return "meters";
}
const char* to_string(ItemKind k) noexcept {
    return k == ItemKind::truss ? "truss" : "fixture";
}
bool source_kind_from_string(const std::string& s, SourceKind& out) noexcept {
    if (s == "designer_manual") { out = SourceKind::designer_manual; return true; }
    if (s == "camera_capture") { out = SourceKind::camera_capture; return true; }
    if (s == "imported") { out = SourceKind::imported; return true; }
    return false;
}
bool units_from_string(const std::string& s, Units& out) noexcept {
    if (s == "meters") { out = Units::meters; return true; }
    if (s == "centimeters") { out = Units::centimeters; return true; }
    if (s == "feet") { out = Units::feet; return true; }
    if (s == "inches") { out = Units::inches; return true; }
    return false;
}
bool item_kind_from_string(const std::string& s, ItemKind& out) noexcept {
    if (s == "truss") { out = ItemKind::truss; return true; }
    if (s == "fixture") { out = ItemKind::fixture; return true; }
    return false;
}

Vec3 normalized_position_m(const GeometrySource& src, const GeometryItem& item) noexcept {
    const double f = unit_to_meters(src.units) * src.scale;
    return {item.position.x * f + src.origin_offset.x,
            item.position.y * f + src.origin_offset.y,
            item.position.z * f + src.origin_offset.z};
}
double normalized_length_m(const GeometrySource& src, const GeometryItem& item) noexcept {
    return item.length * unit_to_meters(src.units) * src.scale;
}

Bounds compute_bounds_m(const GeometrySource& src) noexcept {
    Bounds b;
    for (const auto& item : src.items) {
        const Vec3 p = normalized_position_m(src, item);
        if (!finite3(p)) continue;
        if (b.empty) { b.min = b.max = p; b.empty = false; continue; }
        b.min.x = std::min(b.min.x, p.x); b.max.x = std::max(b.max.x, p.x);
        b.min.y = std::min(b.min.y, p.y); b.max.y = std::max(b.max.y, p.y);
        b.min.z = std::min(b.min.z, p.z); b.max.z = std::max(b.max.z, p.z);
    }
    return b;
}

Validation validate(const GeometrySource& src, const ValidationLimits& limits) {
    Validation v;
    auto err = [&](const char* code, const std::string& id, const std::string& msg) {
        v.errors.push_back({code, id, msg});
    };
    if (!finite(src.scale) || src.scale <= 0.0)
        err("bad_scale", "", "scale must be finite and > 0");
    if (!finite3(src.origin_offset))
        err("bad_origin", "", "origin_offset must be finite");
    if (src.items.empty())
        err("empty", "", "source has no items");
    std::set<std::string> seen;
    for (const auto& item : src.items) {
        if (item.id.empty()) { err("empty_id", "", "item id is empty"); continue; }
        if (!seen.insert(item.id).second)
            err("duplicate_id", item.id, "duplicate item id '" + item.id + "'");
        if (!finite3(item.position) || !finite(item.yaw_deg) || !finite(item.pitch_deg) ||
            !finite(item.roll_deg) || !finite(item.length))
            err("non_finite", item.id, "item '" + item.id + "' has non-finite geometry");
        if (!finite(item.confidence) || item.confidence < 0.0 || item.confidence > 1.0)
            err("bad_confidence", item.id, "confidence must be in [0,1]");
        else if (item.confidence < limits.low_confidence_warn)
            v.warnings.push_back({"low_confidence", item.id,
                                  "confidence below warning threshold"});
        if (item.kind == ItemKind::truss && item.length <= 0.0)
            err("bad_truss_length", item.id, "truss length must be > 0");
        if (item.kind == ItemKind::fixture && item.length != 0.0)
            v.warnings.push_back({"fixture_length", item.id,
                                  "fixture length ignored on export"});
        const Vec3 p = normalized_position_m(src, item);
        if (finite3(p)) {
            if (std::abs(p.x) > limits.max_extent_m || std::abs(p.z) > limits.max_extent_m)
                err("out_of_bounds", item.id, "position beyond max extent (metres)");
            if (p.y < limits.min_height_m || p.y > limits.max_height_m)
                err("out_of_bounds", item.id, "height outside allowed range (metres)");
        }
    }
    v.bounds = compute_bounds_m(src);
    v.ok = v.errors.empty();
    return v;
}

Selection select_source(const std::vector<GeometrySource>& sources,
                        const SelectionPolicy& policy) {
    Selection sel;
    struct Cand { int index; bool valid; bool eligible; };
    std::vector<Cand> cands;
    for (int i = 0; i < static_cast<int>(sources.size()); ++i) {
        const auto& s = sources[static_cast<std::size_t>(i)];
        const bool valid = validate(s).ok;
        bool eligible = valid && mean_confidence(s) >= policy.min_mean_confidence;
        if (s.kind == SourceKind::camera_capture && valid && !policy.capture_enabled_by_user) {
            sel.capture_blocked = true;
            eligible = false;
        }
        cands.push_back({i, valid, eligible});
    }
    auto first_eligible = [&](SourceKind k) -> int {
        for (const auto& c : cands)
            if (c.eligible && sources[static_cast<std::size_t>(c.index)].kind == k)
                return c.index;
        return -1;
    };
    int chosen = first_eligible(policy.preferred);
    std::string why = "user-preferred source";
    if (chosen < 0) {
        const SourceKind order[] = {SourceKind::designer_manual, SourceKind::imported,
                                    SourceKind::camera_capture};
        for (SourceKind k : order) {
            chosen = first_eligible(k);
            if (chosen >= 0) {
                why = (k == SourceKind::designer_manual)
                          ? "designer-manual default"
                          : (k == SourceKind::imported ? "manual absent, imported fallback"
                                                       : "only capture available (user-enabled)");
                break;
            }
        }
    }
    if (chosen < 0) {
        sel.reason = sel.capture_blocked
            ? "no eligible source; camera capture present but not enabled by user"
            : "no eligible source";
        sel.suggested_kind = SourceKind::designer_manual;
        sel.suggestion_reason = "add designer-manual geometry or enable capture";
        sel.suggestion_requires_user_enable = sel.capture_blocked;
        return sel;
    }
    sel.ok = true;
    sel.chosen_index = chosen;
    const auto& chosen_src = sources[static_cast<std::size_t>(chosen)];
    sel.chosen_kind = chosen_src.kind;
    sel.reason = why;
    if (sel.capture_blocked && chosen_src.kind != SourceKind::camera_capture)
        sel.reason += "; capture ignored (not user-enabled)";

    // Conflict report vs every other valid source (blocked capture included,
    // so the user sees how far capture diverges before enabling it).
    std::map<std::string, const GeometryItem*> chosen_by_id;
    for (const auto& it : chosen_src.items) chosen_by_id[it.id] = &it;
    for (const auto& c : cands) {
        if (c.index == chosen || !c.valid) continue;
        const auto& other = sources[static_cast<std::size_t>(c.index)];
        std::set<std::string> other_ids;
        for (const auto& it : other.items) {
            other_ids.insert(it.id);
            const auto f = chosen_by_id.find(it.id);
            if (f == chosen_by_id.end()) {
                sel.conflicts.push_back({ConflictKind::only_in_other, it.id, other.kind, 0.0});
                continue;
            }
            if (f->second->kind != it.kind)
                sel.conflicts.push_back({ConflictKind::kind_mismatch, it.id, other.kind, 0.0});
            const double d = dist(normalized_position_m(chosen_src, *f->second),
                                  normalized_position_m(other, it));
            if (d > policy.conflict_distance_m)
                sel.conflicts.push_back({ConflictKind::position_mismatch, it.id, other.kind, d});
        }
        for (const auto& it : chosen_src.items)
            if (!other_ids.count(it.id))
                sel.conflicts.push_back({ConflictKind::only_in_chosen, it.id, other.kind, 0.0});
    }

    // Advisory AI suggestion: capture with clearly better coverage and solid
    // confidence is suggested, but enabling it stays a user decision.
    sel.suggested_kind = sel.chosen_kind;
    sel.suggestion_reason = "chosen source already best available";
    if (chosen_src.kind == SourceKind::designer_manual) {
        for (const auto& c : cands) {
            if (!c.valid) continue;
            const auto& s = sources[static_cast<std::size_t>(c.index)];
            if (s.kind != SourceKind::camera_capture) continue;
            if (s.items.size() > chosen_src.items.size() && mean_confidence(s) >= 0.7) {
                sel.suggested_kind = SourceKind::camera_capture;
                sel.suggestion_requires_user_enable = !policy.capture_enabled_by_user;
                sel.suggestion_reason =
                    "capture covers more items at good confidence; enable it to use it";
            }
        }
    }
    return sel;
}

ExportResult build_export(const std::vector<GeometrySource>& sources,
                          const SelectionPolicy& policy,
                          const ValidationLimits& limits) {
    ExportResult r;
    r.selection = select_source(sources, policy);
    if (!r.selection.ok) {
        r.errors.push_back({"no_source", "", r.selection.reason});
        return r;
    }
    const auto& src = sources[static_cast<std::size_t>(r.selection.chosen_index)];
    const Validation v = validate(src, limits);
    if (!v.ok) { r.errors = v.errors; return r; }
    ExportPackage& p = r.package;
    p.source_kind = src.kind;
    p.source_name = src.name;
    p.source_units = src.units;
    p.applied_scale = unit_to_meters(src.units) * src.scale;
    for (const auto& item : src.items) {
        ExportItem e;
        e.id = item.id; e.kind = item.kind;
        e.position_m = normalized_position_m(src, item);
        e.yaw_deg = item.yaw_deg; e.pitch_deg = item.pitch_deg; e.roll_deg = item.roll_deg;
        e.length_m = item.kind == ItemKind::truss ? normalized_length_m(src, item) : 0.0;
        e.confidence = item.confidence; e.label = item.label;
        p.items.push_back(e);
    }
    p.bounds = v.bounds;
    p.checksum = checksum_of(encode(p).substr(0, encode(p).rfind("checksum ")));
    r.ok = true;
    return r;
}

std::uint64_t checksum_of(const std::string& payload) noexcept {
    std::uint64_t h = 14695981039346656037ull;
    for (unsigned char c : payload) { h ^= c; h *= 1099511628211ull; }
    return h;
}

std::string encode(const ExportPackage& pkg) {
    std::string payload = "LUMEN-CAPXPORT " + std::to_string(pkg.version) + "\n";
    payload += "source " + std::string(to_string(pkg.source_kind)) + " " +
               to_string(pkg.source_units) + " " + num(pkg.applied_scale) + " " +
               esc(pkg.source_name) + "\n";
    payload += "units meters\n";
    for (const auto& e : pkg.items) {
        payload += "item " + esc(e.id) + " " + to_string(e.kind) + " " +
                   num(e.position_m.x) + " " + num(e.position_m.y) + " " +
                   num(e.position_m.z) + " " + num(e.yaw_deg) + " " + num(e.pitch_deg) +
                   " " + num(e.roll_deg) + " " + num(e.length_m) + " " +
                   num(e.confidence) + " " + esc(e.label) + "\n";
    }
    char hex[24];
    std::snprintf(hex, sizeof hex, "%016llx",
                  static_cast<unsigned long long>(checksum_of(payload)));
    return payload + "checksum " + hex + "\n";
}

bool decode(const std::string& text, ExportPackage& out, std::string& error) {
    const std::size_t pos = text.rfind("checksum ");
    if (pos == std::string::npos) { error = "missing checksum line"; return false; }
    const std::string payload = text.substr(0, pos);
    std::string hex = text.substr(pos + 9);
    while (!hex.empty() && (hex.back() == '\n' || hex.back() == '\r' || hex.back() == ' '))
        hex.pop_back();
    std::uint64_t given = 0;
    try { std::size_t n = 0; given = std::stoull(hex, &n, 16); if (n != hex.size()) throw 0; }
    catch (...) { error = "malformed checksum"; return false; }
    if (given != checksum_of(payload)) { error = "checksum mismatch"; return false; }

    ExportPackage pkg;
    std::istringstream in(payload);
    std::string line;
    bool header = false, source = false;
    std::set<std::string> seen;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        std::istringstream ls(line);
        std::vector<std::string> t;
        for (std::string w; ls >> w;) t.push_back(w);
        if (t.empty()) continue;
        if (t[0] == "LUMEN-CAPXPORT") {
            if (t.size() != 2 || t[1] != "1") { error = "unsupported version"; return false; }
            header = true;
        } else if (t[0] == "source") {
            if (t.size() != 5 || !source_kind_from_string(t[1], pkg.source_kind) ||
                !units_from_string(t[2], pkg.source_units) ||
                !parse_num(t[3], pkg.applied_scale) || pkg.applied_scale <= 0.0 ||
                !unesc(t[4], pkg.source_name)) { error = "bad source line"; return false; }
            source = true;
        } else if (t[0] == "units") {
            if (t.size() != 2 || t[1] != "meters") { error = "export units must be meters"; return false; }
        } else if (t[0] == "item") {
            if (t.size() != 12) { error = "bad item line"; return false; }
            ExportItem e;
            if (!unesc(t[1], e.id) || e.id.empty() || !item_kind_from_string(t[2], e.kind) ||
                !parse_num(t[3], e.position_m.x) || !parse_num(t[4], e.position_m.y) ||
                !parse_num(t[5], e.position_m.z) || !parse_num(t[6], e.yaw_deg) ||
                !parse_num(t[7], e.pitch_deg) || !parse_num(t[8], e.roll_deg) ||
                !parse_num(t[9], e.length_m) || !parse_num(t[10], e.confidence) ||
                !unesc(t[11], e.label)) { error = "bad item fields"; return false; }
            if (!seen.insert(e.id).second) { error = "duplicate item id"; return false; }
            if (e.confidence < 0.0 || e.confidence > 1.0 || e.length_m < 0.0) {
                error = "item field out of range"; return false;
            }
            pkg.items.push_back(e);
        } else { error = "unknown line: " + t[0]; return false; }
    }
    if (!header || !source) { error = "missing header/source"; return false; }
    if (pkg.items.empty()) { error = "no items"; return false; }
    Bounds b;
    for (const auto& e : pkg.items) {
        if (b.empty) { b.min = b.max = e.position_m; b.empty = false; continue; }
        b.min.x = std::min(b.min.x, e.position_m.x); b.max.x = std::max(b.max.x, e.position_m.x);
        b.min.y = std::min(b.min.y, e.position_m.y); b.max.y = std::max(b.max.y, e.position_m.y);
        b.min.z = std::min(b.min.z, e.position_m.z); b.max.z = std::max(b.max.z, e.position_m.z);
    }
    pkg.bounds = b;
    pkg.checksum = given;
    out = pkg;
    error.clear();
    return true;
}

}  // namespace lumen::capxport

#include "lumen/ledvideo/wall.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>

namespace lumen::ledvideo {
namespace {
constexpr double kPi = 3.14159265358979323846;
double deg2rad(double d) { return d * kPi / 180.0; }
int normRot(int r) { r %= 360; if (r < 0) r += 360; return (r / 90) * 90 % 360; }
std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        switch (c) {
            case '"': o += "\\\""; break; case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break; case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default: if (static_cast<unsigned char>(c) < 0x20) { char b[8]; std::snprintf(b, 8, "\\u%04x", c); o += b; }
                     else o += c;
        }
    }
    return o;
}
std::string num(double v) { char b[64]; std::snprintf(b, 64, "%.10g", v); return b; }

// Minimal JSON value + parser (objects/arrays/strings/numbers/bool/null),
// sufficient for our own schema and tolerant of foreign extra fields.
struct Json {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    bool boolean = false; double number = 0; std::string str;
    std::vector<Json> arr; std::map<std::string, Json> obj;
    const Json* get(const std::string& k) const {
        if (type != Obj) return nullptr;
        auto it = obj.find(k); return it == obj.end() ? nullptr : &it->second;
    }
    double numOr(double d) const { return type == Num ? number : d; }
    int intOr(int d) const { return type == Num ? int(number) : d; }
    bool boolOr(bool d) const { return type == Bool ? boolean : d; }
    std::string strOr(std::string d) const { return type == Str ? str : d; }
};
struct JsonParser {
    const char* p; const char* end; std::string error;
    void ws() { while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) ++p; }
    bool parse(Json& out) { ws(); if (!value(out)) return false; ws();
        if (p != end) { error = "trailing characters"; return false; } return true; }
    bool value(Json& out) {
        ws(); if (p >= end) { error = "unexpected end"; return false; }
        char c = *p;
        if (c == '{') { ++p; out.type = Json::Obj; ws();
            if (p < end && *p == '}') { ++p; return true; }
            while (true) { Json k; if (!value(k) || k.type != Json::Str) { error = "object key"; return false; }
                ws(); if (p >= end || *p != ':') { error = "expected :"; return false; } ++p;
                Json v; if (!value(v)) return false; out.obj[k.str] = std::move(v); ws();
                if (p < end && *p == ',') { ++p; continue; }
                if (p < end && *p == '}') { ++p; return true; }
                error = "expected , or }"; return false; } }
        if (c == '[') { ++p; out.type = Json::Arr; ws();
            if (p < end && *p == ']') { ++p; return true; }
            while (true) { Json v; if (!value(v)) return false; out.arr.push_back(std::move(v)); ws();
                if (p < end && *p == ',') { ++p; continue; }
                if (p < end && *p == ']') { ++p; return true; }
                error = "expected , or ]"; return false; } }
        if (c == '"') { ++p; out.type = Json::Str;
            while (p < end && *p != '"') {
                if (*p == '\\' && p + 1 < end) { ++p;
                    switch (*p) { case 'n': out.str += '\n'; break; case 't': out.str += '\t'; break;
                        case 'r': out.str += '\r'; break; case 'u': {
                            if (p + 4 < end) { unsigned code = 0;
                                for (int i = 1; i <= 4; ++i) { char h = p[i]; code <<= 4;
                                    code += (h >= '0' && h <= '9') ? h - '0'
                                          : (h >= 'a' && h <= 'f') ? h - 'a' + 10
                                          : (h >= 'A' && h <= 'F') ? h - 'A' + 10 : 0; }
                                p += 4;
                                if (code < 0x80) out.str += char(code);
                                else if (code < 0x800) { out.str += char(0xC0 | (code >> 6));
                                                         out.str += char(0x80 | (code & 0x3F)); }
                                else { out.str += char(0xE0 | (code >> 12));
                                       out.str += char(0x80 | ((code >> 6) & 0x3F));
                                       out.str += char(0x80 | (code & 0x3F)); } }
                            break; }
                        default: out.str += *p; }
                    ++p;
                } else out.str += *p++;
            }
            if (p >= end) { error = "unterminated string"; return false; }
            ++p; return true; }
        if (std::string(p, std::min<std::size_t>(4, end - p)) == "true") {
            p += 4; out.type = Json::Bool; out.boolean = true; return true; }
        if (std::string(p, std::min<std::size_t>(5, end - p)) == "false") {
            p += 5; out.type = Json::Bool; out.boolean = false; return true; }
        if (std::string(p, std::min<std::size_t>(4, end - p)) == "null") {
            p += 4; out.type = Json::Null; return true; }
        char* e = nullptr; out.number = std::strtod(p, &e);
        if (e == p) { error = "bad value"; return false; }
        p = e; out.type = Json::Num; return true;
    }
};
} // namespace

// ---------------- PanelSpec ----------------
std::vector<std::string> PanelSpec::problems() const {
    std::vector<std::string> out;
    if (widthM <= 0 || heightM <= 0) out.push_back("physical size must be > 0");
    if (pixelsX <= 0 || pixelsY <= 0) out.push_back("pixel size must be > 0");
    if (pixelsX > 4096 || pixelsY > 4096) out.push_back("pixel size implausibly large");
    if (pitchMm <= 0) out.push_back("pitch must be > 0");
    if (widthM > 0 && pixelsX > 0 && pitchMm > 0 &&
        std::abs(impliedPitchMmX() - pitchMm) / pitchMm > 0.05)
        out.push_back("pitch inconsistent with size/resolution (>5%)");
    if (maxPowerW < 0 || avgPowerW < 0 || weightKg < 0) out.push_back("power/weight negative");
    if (avgPowerW > maxPowerW && maxPowerW > 0) out.push_back("avg power exceeds max power");
    return out;
}
PanelSpec PanelSpec::p500x500(int px) {
    PanelSpec s; s.name = "500x500"; s.widthM = s.heightM = 0.5;
    s.pixelsX = s.pixelsY = px; s.pitchMm = 500.0 / px; return s;
}
PanelSpec PanelSpec::p500x1000(int px) {
    PanelSpec s; s.name = "500x1000"; s.widthM = 0.5; s.heightM = 1.0;
    s.pixelsX = px; s.pixelsY = px * 2; s.pitchMm = 500.0 / px;
    s.maxPowerW = 360; s.avgPowerW = 180; s.weightKg = 14; return s;
}
PanelSpec PanelSpec::p600x337_16x9(int px) {
    PanelSpec s; s.name = "600x337.5 16:9"; s.widthM = 0.6; s.heightM = 0.3375;
    s.pixelsX = px; s.pixelsY = px * 9 / 16; s.pitchMm = 600.0 / px; return s;
}
PanelSpec PanelSpec::custom(std::string name, double wM, double hM, int px, int py) {
    PanelSpec s; s.name = std::move(name); s.widthM = wM; s.heightM = hM;
    s.pixelsX = px; s.pixelsY = py; s.pitchMm = px > 0 ? wM * 1000.0 / px : 0; return s;
}

// ---------------- WallDesigner authoring ----------------
const PanelInstance* WallDesigner::find(const std::string& id) const {
    for (auto& p : panels_) if (p.id == id) return &p;
    return nullptr;
}
PanelInstance* WallDesigner::findMut(const std::string& id) {
    for (auto& p : panels_) if (p.id == id) return &p;
    return nullptr;
}
const PanelInstance* WallDesigner::panelAt(int col, int row) const {
    for (auto& p : panels_) if (p.col == col && p.row == row) return &p;
    return nullptr;
}
void WallDesigner::pushUndo() {
    undo_.push_back({config_, panels_});
    if (undo_.size() > undoLimit_) undo_.erase(undo_.begin());
    redo_.clear();
}
bool WallDesigner::undo() {
    if (undo_.empty()) return false;
    redo_.push_back({config_, panels_});
    config_ = undo_.back().config; panels_ = undo_.back().panels; undo_.pop_back();
    selection_.clear(); return true;
}
bool WallDesigner::redo() {
    if (redo_.empty()) return false;
    undo_.push_back({config_, panels_});
    config_ = redo_.back().config; panels_ = redo_.back().panels; redo_.pop_back();
    selection_.clear(); return true;
}
std::string WallDesigner::uniqueId(const std::string& prefix) const {
    for (int i = 1;; ++i) {
        std::string id = prefix + std::to_string(i);
        if (!find(id)) return id;
    }
}
bool WallDesigner::createGrid(const PanelSpec& spec, int cols, int rows,
                              const std::string& idPrefix) {
    if (!spec.valid() || cols <= 0 || rows <= 0 || cols > 256 || rows > 256) return false;
    pushUndo();
    config_.cols = cols; config_.rows = rows; panels_.clear(); selection_.clear();
    int order = 0;
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c) {
            PanelInstance p; p.spec = spec; p.col = c; p.row = r;
            p.id = idPrefix + std::to_string(r * cols + c + 1);
            p.chainOrder = order++;
            // Sensible default cabling: snake rows on port 1.
            panels_.push_back(p);
        }
    return true;
}
bool WallDesigner::addPanel(PanelInstance panel, std::string* error) {
    auto fail = [&](const char* m) { if (error) *error = m; return false; };
    if (panel.id.empty()) panel.id = uniqueId("P");
    if (find(panel.id)) return fail("duplicate panel id");
    if (panel.col < 0 || panel.row < 0 || panel.col >= config_.cols || panel.row >= config_.rows)
        return fail("panel outside grid");
    if (panelAt(panel.col, panel.row)) return fail("cell occupied");
    if (!panel.spec.valid()) return fail("invalid panel spec");
    panel.rotationDeg = normRot(panel.rotationDeg);
    pushUndo(); panels_.push_back(std::move(panel)); return true;
}
bool WallDesigner::removePanel(const std::string& id) {
    auto* p = findMut(id);
    if (!p || p->locked) return false;
    pushUndo();
    panels_.erase(std::remove_if(panels_.begin(), panels_.end(),
                  [&](const PanelInstance& q) { return q.id == id; }), panels_.end());
    selection_.erase(id); return true;
}
bool WallDesigner::movePanel(const std::string& id, int col, int row, bool swapIfOccupied) {
    auto* p = findMut(id);
    if (!p || p->locked) return false;
    if (col < 0 || row < 0 || col >= config_.cols || row >= config_.rows) return false;
    if (p->col == col && p->row == row) return true;
    const PanelInstance* occ = panelAt(col, row);
    if (occ && !swapIfOccupied) return false;
    if (occ && occ->locked) return false;
    pushUndo();
    p = findMut(id);
    if (occ) { auto* o = findMut(occ->id); o->col = p->col; o->row = p->row; }
    p->col = col; p->row = row; return true;
}
bool WallDesigner::swapPanels(const std::string& a, const std::string& b) {
    auto* pa = findMut(a); auto* pb = findMut(b);
    if (!pa || !pb || pa->locked || pb->locked) return false;
    pushUndo(); pa = findMut(a); pb = findMut(b);
    std::swap(pa->col, pb->col); std::swap(pa->row, pb->row); return true;
}
std::optional<std::string> WallDesigner::duplicatePanel(const std::string& id, int col, int row) {
    const PanelInstance* src = find(id);
    if (!src || panelAt(col, row)) return std::nullopt;
    if (col < 0 || row < 0 || col >= config_.cols || row >= config_.rows) return std::nullopt;
    PanelInstance copy = *src; copy.id = uniqueId(id + "-copy-");
    copy.col = col; copy.row = row; copy.locked = false;
    copy.chainOrder = int(panels_.size());
    if (!addPanel(copy)) return std::nullopt;
    return copy.id;
}
bool WallDesigner::resizeGrid(int cols, int rows, const PanelSpec* fillSpec) {
    if (cols <= 0 || rows <= 0 || cols > 256 || rows > 256) return false;
    pushUndo();
    config_.cols = cols; config_.rows = rows;
    panels_.erase(std::remove_if(panels_.begin(), panels_.end(),
        [&](const PanelInstance& p) { return p.col >= cols || p.row >= rows; }), panels_.end());
    if (fillSpec) { // fill without extra undo entries
        for (int r = 0; r < rows; ++r) for (int c = 0; c < cols; ++c)
            if (!panelAt(c, r)) {
                PanelInstance p; p.spec = *fillSpec; p.col = c; p.row = r;
                p.id = uniqueId("P"); p.chainOrder = int(panels_.size());
                panels_.push_back(p);
            }
    }
    return true;
}
int WallDesigner::fillMissing(const PanelSpec& spec, const std::string& idPrefix) {
    if (!spec.valid()) return 0;
    pushUndo(); int added = 0;
    for (int r = 0; r < config_.rows; ++r) for (int c = 0; c < config_.cols; ++c)
        if (!panelAt(c, r)) {
            PanelInstance p; p.spec = spec; p.col = c; p.row = r;
            p.id = uniqueId(idPrefix); p.chainOrder = int(panels_.size());
            panels_.push_back(p); ++added;
        }
    if (!added) { undo_.pop_back(); }
    return added;
}
void WallDesigner::clearPanels() { pushUndo(); panels_.clear(); selection_.clear(); }
bool WallDesigner::setCurve(CurveKind curve, double radiusM) {
    if (curve != CurveKind::Flat && radiusM <= 0.1) return false;
    pushUndo(); config_.curve = curve; config_.curveRadiusM = radiusM; return true;
}
bool WallDesigner::setBrightness(double b) {
    if (b < 0 || b > 1) return false;
    pushUndo(); config_.brightness = b; return true;
}
bool WallDesigner::rename(std::string name) {
    if (name.empty()) return false;
    pushUndo(); config_.name = std::move(name); return true;
}

// ---------------- selection / batch ----------------
void WallDesigner::select(const std::string& id, bool additive) {
    if (!additive) selection_.clear();
    if (find(id)) selection_.insert(id);
}
void WallDesigner::selectRect(int c0, int r0, int c1, int r1, bool additive) {
    if (!additive) selection_.clear();
    if (c0 > c1) std::swap(c0, c1);
    if (r0 > r1) std::swap(r0, r1);
    for (auto& p : panels_)
        if (p.col >= c0 && p.col <= c1 && p.row >= r0 && p.row <= r1) selection_.insert(p.id);
}
void WallDesigner::selectAll() { for (auto& p : panels_) selection_.insert(p.id); }
void WallDesigner::clearSelection() { selection_.clear(); }
void WallDesigner::invertSelection() {
    std::set<std::string> next;
    for (auto& p : panels_) if (!selection_.count(p.id)) next.insert(p.id);
    selection_ = std::move(next);
}
int WallDesigner::batchSetEnabled(bool enabled) {
    if (selection_.empty()) return 0;
    pushUndo(); int n = 0;
    for (auto& p : panels_) if (selection_.count(p.id) && !p.locked) { p.enabled = enabled; ++n; }
    return n;
}
int WallDesigner::batchRotate(int deltaDeg) {
    if (selection_.empty() || deltaDeg % 90 != 0) return 0;
    pushUndo(); int n = 0;
    for (auto& p : panels_) if (selection_.count(p.id) && !p.locked) {
        p.rotationDeg = normRot(p.rotationDeg + deltaDeg); ++n; }
    return n;
}
int WallDesigner::batchSetProcessor(const std::string& processorId, int port) {
    if (selection_.empty() || processorId.empty() || port < 1) return 0;
    pushUndo(); int n = 0;
    for (auto& p : panels_) if (selection_.count(p.id) && !p.locked) {
        p.processorId = processorId; p.port = port; ++n; }
    return n;
}
int WallDesigner::batchSetGains(double r, double g, double b) {
    if (selection_.empty()) return 0;
    pushUndo(); int n = 0;
    for (auto& p : panels_) if (selection_.count(p.id) && !p.locked) {
        p.gainR = std::clamp(r, 0.0, 2.0); p.gainG = std::clamp(g, 0.0, 2.0);
        p.gainB = std::clamp(b, 0.0, 2.0); ++n; }
    return n;
}
int WallDesigner::batchRemove() {
    if (selection_.empty()) return 0;
    pushUndo(); int before = int(panels_.size());
    panels_.erase(std::remove_if(panels_.begin(), panels_.end(),
        [&](const PanelInstance& p) { return selection_.count(p.id) && !p.locked; }),
        panels_.end());
    int removed = before - int(panels_.size());
    selection_.clear(); return removed;
}

// ---------------- geometry ----------------
double WallDesigner::columnWidthM(int col) const {
    double w = 0;
    for (auto& p : panels_) if (p.col == col) w = std::max(w, p.footprintM_X());
    return w;
}
double WallDesigner::rowHeightM(int row) const {
    double h = 0;
    for (auto& p : panels_) if (p.row == row) h = std::max(h, p.footprintM_Y());
    return h;
}
int WallDesigner::columnWidthPx(int col) const {
    int w = 0;
    for (auto& p : panels_) if (p.col == col) w = std::max(w, p.footprintPxX());
    return w;
}
int WallDesigner::rowHeightPx(int row) const {
    int h = 0;
    for (auto& p : panels_) if (p.row == row) h = std::max(h, p.footprintPxY());
    return h;
}
int WallDesigner::panelOriginPxX(int col) const {
    int x = 0; for (int c = 0; c < col; ++c) x += columnWidthPx(c); return x;
}
int WallDesigner::panelOriginPxY(int row) const {
    int y = 0; for (int r = 0; r < row; ++r) y += rowHeightPx(r); return y;
}

namespace {
// Flat wall-local centre: x right, y up, origin at wall centre, row 0 top.
std::pair<double, double> flatCenter(const WallDesigner& w, const PanelInstance& p) {
    double totalW = 0, totalH = 0;
    for (int c = 0; c < w.config().cols; ++c) totalW += w.columnWidthM(c);
    for (int r = 0; r < w.config().rows; ++r) totalH += w.rowHeightM(r);
    double x = -totalW / 2, y = totalH / 2;
    for (int c = 0; c < p.col; ++c) x += w.columnWidthM(c);
    x += w.columnWidthM(p.col) / 2 + p.offsetXM;
    for (int r = 0; r < p.row; ++r) y -= w.rowHeightM(r);
    y -= w.rowHeightM(p.row) / 2;
    y += p.offsetYM;
    return {x, y};
}
Vec3 applyWallYaw(Vec3 v, const WallConfig& cfg) {
    double a = deg2rad(cfg.yawDeg), c = std::cos(a), s = std::sin(a);
    return {cfg.origin.x + v.x * c + v.z * s, cfg.origin.y + v.y,
            cfg.origin.z - v.x * s + v.z * c};
}
// Point at flat arc-length x on the curved wall (before wall yaw/origin).
Vec3 curvedPoint(const WallConfig& cfg, double arcX, double y) {
    if (cfg.curve == CurveKind::Flat || cfg.curveRadiusM <= 0) return {arcX, y, 0};
    double R = cfg.curveRadiusM, theta = arcX / R;
    double sign = cfg.curve == CurveKind::Concave ? 1.0 : -1.0;
    // Concave: edges come toward audience (+z); centre at z=0.
    return {R * std::sin(theta), y, sign * R * (1.0 - std::cos(theta))};
}
} // namespace

Vec3 WallDesigner::panelCenter3D(const PanelInstance& p) const {
    auto [x, y] = flatCenter(*this, p);
    return applyWallYaw(curvedPoint(config_, x, y), config_);
}
double WallDesigner::panelYawDeg(const PanelInstance& p) const {
    if (config_.curve == CurveKind::Flat || config_.curveRadiusM <= 0)
        return config_.yawDeg;
    auto [x, y] = flatCenter(*this, p); (void)y;
    double theta = x / config_.curveRadiusM;
    double sign = config_.curve == CurveKind::Concave ? 1.0 : -1.0;
    return config_.yawDeg - sign * theta * 180.0 / kPi;
}
std::vector<Vec3> WallDesigner::panelCorners3D(const PanelInstance& p) const {
    auto [cx, cy] = flatCenter(*this, p);
    double hw = p.footprintM_X() / 2, hh = p.footprintM_Y() / 2;
    std::vector<Vec3> out;
    for (auto [dx, dy] : {std::pair{-hw, hh}, {hw, hh}, {hw, -hh}, {-hw, -hh}})
        out.push_back(applyWallYaw(curvedPoint(config_, cx + dx, cy + dy), config_));
    return out;
}

WallStats WallDesigner::stats() const {
    WallStats s;
    s.panelCount = int(panels_.size());
    s.missingCells = config_.cols * config_.rows - s.panelCount;
    for (int c = 0; c < config_.cols; ++c) { s.widthPx += columnWidthPx(c); s.widthM += columnWidthM(c); }
    for (int r = 0; r < config_.rows; ++r) { s.heightPx += rowHeightPx(r); s.heightM += rowHeightM(r); }
    s.totalPixels = std::int64_t(s.widthPx) * s.heightPx;
    s.arcWidthM = s.widthM;
    if (config_.curve != CurveKind::Flat && config_.curveRadiusM > 0 && s.widthM > 0) {
        double half = s.widthM / 2 / config_.curveRadiusM;
        s.chordWidthM = 2 * config_.curveRadiusM * std::sin(half);
        s.sagittaM = config_.curveRadiusM * (1 - std::cos(half));
    } else s.chordWidthM = s.widthM;
    s.aspect = s.heightM > 0 ? s.widthM / s.heightM : 0;
    s.pixelAspect = s.heightPx > 0 ? double(s.widthPx) / s.heightPx : 0;
    std::map<std::pair<std::string, int>, int> ports;
    std::optional<PanelSpec> first;
    for (auto& p : panels_) {
        if (p.enabled) ++s.enabledPanels;
        s.maxPowerW += p.spec.maxPowerW; s.avgPowerW += p.spec.avgPowerW;
        s.weightKg += p.spec.weightKg;
        ports[{p.processorId, p.port}]++;
        if (!first) first = p.spec;
        else if (!(*first == p.spec)) s.uniformPanels = false;
    }
    s.processorPortsUsed = int(ports.size());
    for (auto& [k, v] : ports) s.maxPanelsPerPort = std::max(s.maxPanelsPerPort, v);
    return s;
}

std::vector<ValidationIssue> WallDesigner::validate() const {
    std::vector<ValidationIssue> out;
    auto add = [&](Severity sev, std::string code, std::string msg, std::string id = "") {
        out.push_back({sev, std::move(code), std::move(msg), std::move(id)});
    };
    if (config_.cols <= 0 || config_.rows <= 0)
        add(Severity::Error, "grid", "grid dimensions must be positive");
    if (panels_.empty()) add(Severity::Warning, "empty", "wall has no panels");
    std::set<std::pair<int, int>> cells;
    std::set<std::string> ids;
    std::map<std::tuple<std::string, int, int>, std::string> chain;
    for (auto& p : panels_) {
        if (!ids.insert(p.id).second) add(Severity::Error, "dup-id", "duplicate panel id", p.id);
        if (!cells.insert({p.col, p.row}).second)
            add(Severity::Error, "overlap", "two panels share a cell", p.id);
        if (p.col < 0 || p.row < 0 || p.col >= config_.cols || p.row >= config_.rows)
            add(Severity::Error, "out-of-grid", "panel outside grid", p.id);
        for (auto& prob : p.spec.problems())
            add(Severity::Error, "spec", prob, p.id);
        if (p.rotationDeg % 90 != 0)
            add(Severity::Error, "rotation", "rotation must be a 90-degree step", p.id);
        if (p.port < 1) add(Severity::Error, "port", "processor port must be >= 1", p.id);
        auto key = std::make_tuple(p.processorId, p.port, p.chainOrder);
        if (auto it = chain.find(key); it != chain.end())
            add(Severity::Warning, "chain-dup",
                "chain order duplicated on same port (also " + it->second + ")", p.id);
        else chain[key] = p.id;
        if (p.gainR < 0 || p.gainG < 0 || p.gainB < 0 || p.gainR > 2 || p.gainG > 2 || p.gainB > 2)
            add(Severity::Warning, "gain", "calibration gain outside 0..2", p.id);
    }
    int missing = config_.cols * config_.rows - int(cells.size());
    if (missing > 0 && !panels_.empty())
        add(Severity::Warning, "gaps", std::to_string(missing) + " empty cell(s) in grid");
    WallStats s = stats();
    if (!s.uniformPanels)
        add(Severity::Info, "mixed-panels", "mixed panel specs: check pitch/brightness match");
    if (config_.curve != CurveKind::Flat) {
        if (config_.curveRadiusM <= s.widthM / 2)
            add(Severity::Error, "curve-radius", "curve radius too small for wall width");
        else if (config_.curveRadiusM < s.widthM)
            add(Severity::Warning, "curve-tight", "tight curve: check panel joint angle limits");
    }
    if (s.maxPanelsPerPort > 32)
        add(Severity::Warning, "port-load", "more than 32 panels on one processor port");
    if (config_.brightness <= 0)
        add(Severity::Info, "blackout", "master brightness is 0 (wall black)");
    return out;
}
bool WallDesigner::hasErrors() const {
    for (auto& i : validate()) if (i.severity == Severity::Error) return true;
    return false;
}

// ---------------- JSON ----------------
std::string WallDesigner::toJson() const {
    std::ostringstream o;
    o << "{\n  \"schema\": \"lumen.ledwall/1\",\n  \"id\": \"" << esc(config_.id)
      << "\", \"name\": \"" << esc(config_.name) << "\",\n  \"cols\": " << config_.cols
      << ", \"rows\": " << config_.rows << ", \"curve\": \"" << toString(config_.curve)
      << "\", \"curveRadiusM\": " << num(config_.curveRadiusM)
      << ", \"yawDeg\": " << num(config_.yawDeg)
      << ", \"brightness\": " << num(config_.brightness)
      << ",\n  \"origin\": [" << num(config_.origin.x) << ", " << num(config_.origin.y)
      << ", " << num(config_.origin.z) << "],\n  \"panels\": [";
    bool first = true;
    for (auto& p : panels_) {
        o << (first ? "\n" : ",\n"); first = false;
        o << "    {\"id\": \"" << esc(p.id) << "\", \"col\": " << p.col << ", \"row\": " << p.row
          << ", \"rotationDeg\": " << p.rotationDeg
          << ", \"flipH\": " << (p.flipH ? "true" : "false")
          << ", \"flipV\": " << (p.flipV ? "true" : "false")
          << ", \"enabled\": " << (p.enabled ? "true" : "false")
          << ", \"locked\": " << (p.locked ? "true" : "false")
          << ", \"processorId\": \"" << esc(p.processorId) << "\", \"port\": " << p.port
          << ", \"chainOrder\": " << p.chainOrder
          << ", \"gains\": [" << num(p.gainR) << ", " << num(p.gainG) << ", " << num(p.gainB) << "]"
          << ", \"offsetM\": [" << num(p.offsetXM) << ", " << num(p.offsetYM) << "]"
          << ", \"spec\": {\"name\": \"" << esc(p.spec.name) << "\", \"widthM\": " << num(p.spec.widthM)
          << ", \"heightM\": " << num(p.spec.heightM) << ", \"pixelsX\": " << p.spec.pixelsX
          << ", \"pixelsY\": " << p.spec.pixelsY << ", \"pitchMm\": " << num(p.spec.pitchMm)
          << ", \"maxPowerW\": " << num(p.spec.maxPowerW)
          << ", \"avgPowerW\": " << num(p.spec.avgPowerW)
          << ", \"weightKg\": " << num(p.spec.weightKg)
          << ", \"maxNits\": " << num(p.spec.maxNits)
          << ", \"outdoor\": " << (p.spec.outdoor ? "true" : "false") << "}}";
    }
    o << "\n  ]\n}\n";
    return o.str();
}
std::optional<WallDesigner> WallDesigner::fromJson(const std::string& text, std::string* error) {
    Json root; JsonParser parser{text.data(), text.data() + text.size(), ""};
    if (!parser.parse(root)) { if (error) *error = parser.error; return std::nullopt; }
    if (auto* sch = root.get("schema"); sch && sch->strOr("") != "lumen.ledwall/1") {
        if (error) *error = "unsupported schema: " + sch->strOr("");
        return std::nullopt;
    }
    WallConfig cfg;
    if (auto* v = root.get("id")) cfg.id = v->strOr(cfg.id);
    if (auto* v = root.get("name")) cfg.name = v->strOr(cfg.name);
    if (auto* v = root.get("cols")) cfg.cols = v->intOr(cfg.cols);
    if (auto* v = root.get("rows")) cfg.rows = v->intOr(cfg.rows);
    if (auto* v = root.get("curveRadiusM")) cfg.curveRadiusM = v->numOr(cfg.curveRadiusM);
    if (auto* v = root.get("yawDeg")) cfg.yawDeg = v->numOr(0);
    if (auto* v = root.get("brightness")) cfg.brightness = std::clamp(v->numOr(1), 0.0, 1.0);
    if (auto* v = root.get("curve")) {
        std::string c = v->strOr("flat");
        cfg.curve = c == "concave" ? CurveKind::Concave
                  : c == "convex" ? CurveKind::Convex : CurveKind::Flat;
    }
    if (auto* v = root.get("origin"); v && v->type == Json::Arr && v->arr.size() == 3)
        cfg.origin = {v->arr[0].numOr(0), v->arr[1].numOr(0), v->arr[2].numOr(0)};
    if (cfg.cols <= 0 || cfg.rows <= 0) { if (error) *error = "bad grid size"; return std::nullopt; }
    WallDesigner wall(cfg);
    if (auto* arr = root.get("panels"); arr && arr->type == Json::Arr) {
        for (auto& jp : arr->arr) {
            PanelInstance p;
            if (auto* v = jp.get("id")) p.id = v->strOr("");
            if (auto* v = jp.get("col")) p.col = v->intOr(0);
            if (auto* v = jp.get("row")) p.row = v->intOr(0);
            if (auto* v = jp.get("rotationDeg")) p.rotationDeg = v->intOr(0);
            if (auto* v = jp.get("flipH")) p.flipH = v->boolOr(false);
            if (auto* v = jp.get("flipV")) p.flipV = v->boolOr(false);
            if (auto* v = jp.get("enabled")) p.enabled = v->boolOr(true);
            if (auto* v = jp.get("locked")) p.locked = v->boolOr(false);
            if (auto* v = jp.get("processorId")) p.processorId = v->strOr("proc-1");
            if (auto* v = jp.get("port")) p.port = v->intOr(1);
            if (auto* v = jp.get("chainOrder")) p.chainOrder = v->intOr(0);
            if (auto* v = jp.get("gains"); v && v->type == Json::Arr && v->arr.size() == 3) {
                p.gainR = v->arr[0].numOr(1); p.gainG = v->arr[1].numOr(1); p.gainB = v->arr[2].numOr(1);
            }
            if (auto* v = jp.get("offsetM"); v && v->type == Json::Arr && v->arr.size() == 2) {
                p.offsetXM = v->arr[0].numOr(0); p.offsetYM = v->arr[1].numOr(0);
            }
            if (auto* sp = jp.get("spec")) {
                if (auto* v = sp->get("name")) p.spec.name = v->strOr(p.spec.name);
                if (auto* v = sp->get("widthM")) p.spec.widthM = v->numOr(p.spec.widthM);
                if (auto* v = sp->get("heightM")) p.spec.heightM = v->numOr(p.spec.heightM);
                if (auto* v = sp->get("pixelsX")) p.spec.pixelsX = v->intOr(p.spec.pixelsX);
                if (auto* v = sp->get("pixelsY")) p.spec.pixelsY = v->intOr(p.spec.pixelsY);
                if (auto* v = sp->get("pitchMm")) p.spec.pitchMm = v->numOr(p.spec.pitchMm);
                if (auto* v = sp->get("maxPowerW")) p.spec.maxPowerW = v->numOr(p.spec.maxPowerW);
                if (auto* v = sp->get("avgPowerW")) p.spec.avgPowerW = v->numOr(p.spec.avgPowerW);
                if (auto* v = sp->get("weightKg")) p.spec.weightKg = v->numOr(p.spec.weightKg);
                if (auto* v = sp->get("maxNits")) p.spec.maxNits = v->numOr(p.spec.maxNits);
                if (auto* v = sp->get("outdoor")) p.spec.outdoor = v->boolOr(false);
            }
            std::string err;
            // Bypass undo history during load by adding then clearing stacks.
            if (!wall.addPanel(p, &err)) {
                if (error) *error = "panel " + p.id + ": " + err;
                return std::nullopt;
            }
        }
    }
    wall.undo_.clear(); wall.redo_.clear();
    return wall;
}
std::string WallDesigner::wiringReport() const {
    std::map<std::pair<std::string, int>, std::vector<const PanelInstance*>> ports;
    for (auto& p : panels_) ports[{p.processorId, p.port}].push_back(&p);
    std::ostringstream o;
    WallStats s = stats();
    o << "Wall " << config_.name << " (" << config_.id << ") " << config_.cols << "x"
      << config_.rows << " panels, " << s.widthPx << "x" << s.heightPx << " px, "
      << num(s.widthM) << "x" << num(s.heightM) << " m, curve " << toString(config_.curve)
      << "\nEstimated power avg " << num(s.avgPowerW) << " W / max " << num(s.maxPowerW)
      << " W, weight " << num(s.weightKg) << " kg\n";
    for (auto& [key, list] : ports) {
        std::sort(list.begin(), list.end(),
                  [](const PanelInstance* a, const PanelInstance* b) {
                      return a->chainOrder < b->chainOrder; });
        o << key.first << " port " << key.second << ":";
        for (auto* p : list)
            o << " " << p->id << "@(" << p->col << "," << p->row << ")"
              << (p->enabled ? "" : "[off]");
        o << "\n";
    }
    return o.str();
}

// ---------------- PixelMapper ----------------
std::pair<int, int> PixelMapper::localToGlobal(const WallDesigner& wall,
                                               const PanelInstance& panel, int lx, int ly) {
    // lx,ly are in the panel's *native* pixel space (spec.pixelsX/Y) before
    // rotation; footprint coordinates are what lands on the canvas.
    int fx = lx, fy = ly;
    switch (normRot(panel.rotationDeg)) {
        case 90:  fx = panel.spec.pixelsY - 1 - ly; fy = lx; break;
        case 180: fx = panel.spec.pixelsX - 1 - lx; fy = panel.spec.pixelsY - 1 - ly; break;
        case 270: fx = ly; fy = panel.spec.pixelsX - 1 - lx; break;
        default: break;
    }
    if (panel.flipH) fx = panel.footprintPxX() - 1 - fx;
    if (panel.flipV) fy = panel.footprintPxY() - 1 - fy;
    return {wall.panelOriginPxX(panel.col) + fx, wall.panelOriginPxY(panel.row) + fy};
}

MappingDiagnostics PixelMapper::build(const WallDesigner& wall, MappingMode mode,
                                      MappingScope scope) {
    mode_ = mode; scope_ = scope; built_ = true;
    WallStats s = wall.stats();
    widthPx_ = s.widthPx; heightPx_ = s.heightPx;
    entries_.clear();
    byGlobal_.assign(std::size_t(std::max(0, widthPx_)) * std::max(0, heightPx_), -1);
    MappingDiagnostics diag;
    diag.totalPixels = s.totalPixels;

    std::map<std::string, int> panelIndexById;
    for (int i = 0; i < int(wall.panels().size()); ++i)
        panelIndexById[wall.panels()[i].id] = i;
    auto emit = [&](const PanelInstance& p, int lx, int ly) {
        auto [gx, gy] = localToGlobal(wall, p, lx, ly);
        if (gx < 0 || gy < 0 || gx >= widthPx_ || gy >= heightPx_) return;
        MappedPixel m;
        m.chainIndex = std::int64_t(entries_.size());
        m.panelId = p.id; m.panelCol = p.col; m.panelRow = p.row;
        auto pit = panelIndexById.find(p.id);
        m.panelIndex = pit == panelIndexById.end() ? -1 : pit->second;
        m.localX = lx; m.localY = ly; m.globalX = gx; m.globalY = gy;
        m.u = widthPx_ ? (gx + 0.5) / widthPx_ : 0;
        m.v = heightPx_ ? (gy + 0.5) / heightPx_ : 0;
        std::size_t gi = std::size_t(gy) * widthPx_ + gx;
        if (byGlobal_[gi] >= 0) ++diag.duplicateGlobals;
        else byGlobal_[gi] = m.chainIndex;
        entries_.push_back(std::move(m));
    };
    auto emitPanel = [&](const PanelInstance& p, bool reverseX, bool reverseY) {
        for (int yi = 0; yi < p.spec.pixelsY; ++yi) {
            int ly = reverseY ? p.spec.pixelsY - 1 - yi : yi;
            bool rowReverse = reverseX;
            if (scope == MappingScope::PanelChain && mode == MappingMode::SerpentineRows)
                rowReverse = reverseX != (yi % 2 == 1);
            for (int xi = 0; xi < p.spec.pixelsX; ++xi) {
                int lx = rowReverse ? p.spec.pixelsX - 1 - xi : xi;
                emit(p, lx, ly);
            }
        }
    };

    if (scope == MappingScope::GlobalRaster) {
        // Walk canvas; find owning panel per pixel via column/row bands.
        std::vector<int> colOfX(widthPx_, -1), rowOfY(heightPx_, -1);
        for (int c = 0, x = 0; c < wall.config().cols; ++c)
            for (int i = 0; i < wall.columnWidthPx(c) && x < widthPx_; ++i) colOfX[x++] = c;
        for (int r = 0, y = 0; r < wall.config().rows; ++r)
            for (int i = 0; i < wall.rowHeightPx(r) && y < heightPx_; ++i) rowOfY[y++] = r;
        auto emitGlobal = [&](int gx, int gy) {
            int c = colOfX[gx], r = rowOfY[gy];
            const PanelInstance* p = (c >= 0 && r >= 0) ? wall.panelAt(c, r) : nullptr;
            if (!p || !p->enabled) return;
            // Invert footprint transform to recover native local coords by
            // brute force over the panel (panels are small vs canvas walks
            // only in tests; production path is PanelChain).
            for (int ly = 0; ly < p->spec.pixelsY; ++ly)
                for (int lx = 0; lx < p->spec.pixelsX; ++lx)
                    if (localToGlobal(wall, *p, lx, ly) == std::pair{gx, gy}) {
                        emit(*p, lx, ly); return;
                    }
        };
        bool byRows = mode == MappingMode::LinearRows || mode == MappingMode::SerpentineRows;
        if (byRows) {
            for (int y = 0; y < heightPx_; ++y) {
                bool rev = mode == MappingMode::SerpentineRows && (y % 2 == 1);
                for (int xi = 0; xi < widthPx_; ++xi) emitGlobal(rev ? widthPx_ - 1 - xi : xi, y);
            }
        } else {
            for (int x = 0; x < widthPx_; ++x) {
                bool rev = mode == MappingMode::SerpentineColumns && (x % 2 == 1);
                for (int yi = 0; yi < heightPx_; ++yi) emitGlobal(x, rev ? heightPx_ - 1 - yi : yi);
            }
        }
        for (auto& p : wall.panels())
            (p.enabled ? diag.panelsMapped : diag.panelsSkippedDisabled)++;
    } else {
        // Panel order by mapping mode over the grid.
        std::vector<const PanelInstance*> order;
        bool byRows = mode == MappingMode::LinearRows || mode == MappingMode::SerpentineRows;
        if (byRows) {
            for (int r = 0; r < wall.config().rows; ++r) {
                bool rev = mode == MappingMode::SerpentineRows && (r % 2 == 1);
                for (int ci = 0; ci < wall.config().cols; ++ci) {
                    int c = rev ? wall.config().cols - 1 - ci : ci;
                    if (auto* p = wall.panelAt(c, r)) order.push_back(p);
                }
            }
        } else {
            for (int c = 0; c < wall.config().cols; ++c) {
                bool rev = mode == MappingMode::SerpentineColumns && (c % 2 == 1);
                for (int ri = 0; ri < wall.config().rows; ++ri) {
                    int r = rev ? wall.config().rows - 1 - ri : ri;
                    if (auto* p = wall.panelAt(c, r)) order.push_back(p);
                }
            }
        }
        for (auto* p : order) {
            if (!p->enabled) { ++diag.panelsSkippedDisabled; continue; }
            ++diag.panelsMapped;
            bool revX = mode == MappingMode::SerpentineRows && (p->row % 2 == 1);
            bool revY = mode == MappingMode::SerpentineColumns && (p->col % 2 == 1);
            // Column modes walk pixels column-first inside the panel.
            if (mode == MappingMode::LinearColumns || mode == MappingMode::SerpentineColumns) {
                for (int xi = 0; xi < p->spec.pixelsX; ++xi) {
                    int lx = revX ? p->spec.pixelsX - 1 - xi : xi;
                    bool colRev = revY != (mode == MappingMode::SerpentineColumns && xi % 2 == 1);
                    for (int yi = 0; yi < p->spec.pixelsY; ++yi) {
                        int ly = colRev ? p->spec.pixelsY - 1 - yi : yi;
                        emit(*p, lx, ly);
                    }
                }
            } else emitPanel(*p, revX, false);
        }
    }
    diag.mappedPixels = std::int64_t(entries_.size());
    if (diag.duplicateGlobals > 0)
        diag.warnings.push_back("duplicate global pixels (overlapping footprints)");
    if (diag.mappedPixels < diag.totalPixels)
        diag.warnings.push_back("some canvas pixels unmapped (gaps/disabled panels)");
    return diag;
}

std::optional<MappedPixel> PixelMapper::atChainIndex(std::int64_t index) const {
    if (index < 0 || index >= std::int64_t(entries_.size())) return std::nullopt;
    return entries_[std::size_t(index)];
}
std::int64_t PixelMapper::chainIndexOfGlobal(int gx, int gy) const {
    if (gx < 0 || gy < 0 || gx >= widthPx_ || gy >= heightPx_) return -1;
    return byGlobal_[std::size_t(gy) * widthPx_ + gx];
}
std::pair<double, double> PixelMapper::uvOfGlobal(int gx, int gy) const {
    return {widthPx_ ? (gx + 0.5) / widthPx_ : 0, heightPx_ ? (gy + 0.5) / heightPx_ : 0};
}
std::optional<std::pair<int, int>> PixelMapper::globalAtUv(double u, double v) const {
    if (u < 0 || u > 1 || v < 0 || v > 1 || widthPx_ <= 0 || heightPx_ <= 0)
        return std::nullopt;
    return std::pair{std::min(widthPx_ - 1, int(u * widthPx_)),
                     std::min(heightPx_ - 1, int(v * heightPx_))};
}

RenderedWall PixelMapper::render(const WallDesigner& wall, const Frame& source,
                                 RectF srcRect, FitMode fit, SampleMode sample,
                                 const ColorAdjust& adjust) const {
    RenderedWall out;
    out.canvas = Frame(widthPx_, heightPx_, {0, 0, 0, 255});
    if (source.valid() && out.canvas.valid()) {
        out.canvas.blit(source, {0, 0, widthPx_, heightPx_}, srcRect, fit, 1.0,
                        BlendMode::Normal, sample);
        if (!adjust.isIdentity()) out.canvas.applyColor(adjust);
    }
    // Disabled panels render black on canvas too (honest preview).
    for (auto& p : wall.panels()) if (!p.enabled) {
        out.canvas.fillRect({wall.panelOriginPxX(p.col), wall.panelOriginPxY(p.row),
                             p.footprintPxX(), p.footprintPxY()}, {0, 0, 0, 255});
    }
    double master = wall.config().brightness;
    out.chainOrder.reserve(entries_.size());
    const auto& canvasPx = out.canvas.pixels();
    const auto& panels = wall.panels();
    int cachedIndex = -2;
    double gr = 1, gg = 1, gb = 1;
    bool identityGain = true;
    for (auto& e : entries_) {
        Pixel px = canvasPx[std::size_t(e.globalY) * widthPx_ + e.globalX];
        if (e.panelIndex != cachedIndex) {
            cachedIndex = e.panelIndex;
            const PanelInstance* p =
                (cachedIndex >= 0 && cachedIndex < int(panels.size()))
                    ? &panels[cachedIndex] : nullptr;
            gr = p ? p->gainR : 1; gg = p ? p->gainG : 1; gb = p ? p->gainB : 1;
            identityGain = master == 1.0 && gr == 1 && gg == 1 && gb == 1;
        }
        if (identityGain) { out.chainOrder.push_back({px.r, px.g, px.b, 255}); continue; }
        auto ch = [&](std::uint8_t v, double g) {
            return std::uint8_t(std::lround(std::clamp(v * g * master, 0.0, 255.0)));
        };
        out.chainOrder.push_back({ch(px.r, gr), ch(px.g, gg), ch(px.b, gb), 255});
    }
    out.diagnostics.totalPixels = std::int64_t(widthPx_) * heightPx_;
    out.diagnostics.mappedPixels = std::int64_t(entries_.size());
    return out;
}

std::string toString(CurveKind c) {
    switch (c) { case CurveKind::Flat: return "flat"; case CurveKind::Concave: return "concave";
                 case CurveKind::Convex: return "convex"; }
    return "?";
}
std::string toString(MappingMode m) {
    switch (m) { case MappingMode::LinearRows: return "linear-rows";
                 case MappingMode::SerpentineRows: return "serpentine-rows";
                 case MappingMode::LinearColumns: return "linear-columns";
                 case MappingMode::SerpentineColumns: return "serpentine-columns"; }
    return "?";
}
std::string toString(Severity s) {
    switch (s) { case Severity::Info: return "info"; case Severity::Warning: return "warning";
                 case Severity::Error: return "error"; }
    return "?";
}

} // namespace lumen::ledvideo

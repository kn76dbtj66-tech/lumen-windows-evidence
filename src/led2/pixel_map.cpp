// Pixel-mapping editor model (S19.02) — see pixel_map.hpp. Demo only:
// sampled colours land in in-memory virtual DMX buffers, never transmitted.
#include "lumen/led2/pixel_map.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <utility>

namespace lumen::led2 {
namespace {

constexpr double kPi = 3.14159265358979323846;
double clamp01(double v) { return std::isfinite(v) ? std::clamp(v, 0.0, 1.0) : 0.0; }
Rgb clampRgb(Rgb c) { return {clamp01(c.r), clamp01(c.g), clamp01(c.b)}; }
Rgb mixRgb(Rgb a, Rgb b, double f) {
    f = clamp01(f);
    return {a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f};
}
Rgb hsv(double h, double s, double v) {
    h = std::fmod(std::fmod(h, 1.0) + 1.0, 1.0) * 6.0;
    const int i = static_cast<int>(h);
    const double f = h - i, p = v * (1 - s), q = v * (1 - s * f),
                 t = v * (1 - s * (1 - f));
    switch (i % 6) {
        case 0: return {v, t, p};
        case 1: return {q, v, p};
        case 2: return {p, v, t};
        case 3: return {p, q, v};
        case 4: return {t, p, v};
        default: return {v, p, q};
    }
}
std::uint8_t toByte(double v) {
    return static_cast<std::uint8_t>(std::lround(clamp01(v) * 255.0));
}
std::string num(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.6g", v);
    return buf;
}
bool validDims(int w, int h) { return w >= 1 && h >= 1 && w <= 256 && h <= 256 && w * h <= 16384; }

} // namespace

const char* toString(Generator g) {
    switch (g) {
        case Generator::Solid: return "solid";
        case Generator::Gradient: return "gradient";
        case Generator::Rainbow: return "rainbow";
        case Generator::Checker: return "checker";
        case Generator::Plasma: return "plasma";
        case Generator::Chase: return "chase";
        case Generator::Bars: return "bars";
    }
    return "plasma";
}
bool generatorFromString(const std::string& s, Generator& out) {
    for (auto g : {Generator::Solid, Generator::Gradient, Generator::Rainbow,
                   Generator::Checker, Generator::Plasma, Generator::Chase,
                   Generator::Bars})
        if (s == toString(g)) { out = g; return true; }
    return false;
}

std::vector<Rgb> generateContent(int width, int height,
                                 const ContentParams& p, double t) {
    if (!validDims(width, height) || !std::isfinite(t)) return {};
    const double scale = positiveFinite(p.scale) ? p.scale : 1.0;
    const double speed = std::isfinite(p.speed) ? p.speed : 0.0;
    std::vector<Rgb> out(static_cast<std::size_t>(width * height));
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const double u = width > 1 ? double(x) / (width - 1) : 0.0;
            const double v = height > 1 ? double(y) / (height - 1) : 0.0;
            Rgb c;
            switch (p.generator) {
                case Generator::Solid: c = p.colorA; break;
                case Generator::Gradient: {
                    const double f = std::fmod(u * scale + t * speed * 0.1, 1.0);
                    c = mixRgb(p.colorA, p.colorB, f < 0 ? f + 1 : f);
                    break;
                }
                case Generator::Rainbow:
                    c = hsv(u * scale + v * 0.25 + t * speed * 0.1, 1.0, 1.0);
                    break;
                case Generator::Checker: {
                    const int s = std::max(1, static_cast<int>(std::lround(scale)));
                    c = ((x / s + y / s) % 2 == 0) ? p.colorA : p.colorB;
                    break;
                }
                case Generator::Plasma: {
                    const double a = std::sin((u * 3.1 + t * speed * 0.7) * kPi * scale) +
                                     std::sin((v * 2.3 - t * speed * 0.5) * kPi * scale) +
                                     std::sin(((u + v) * 1.7 + t * speed * 0.3) * kPi * scale);
                    c = hsv(0.5 + a / 6.0, 0.9, 1.0);
                    break;
                }
                case Generator::Chase: {
                    const double head = std::fmod(t * speed * 0.25, 1.0);
                    double d = std::abs(u - (head < 0 ? head + 1 : head));
                    d = std::min(d, 1.0 - d);
                    c = mixRgb(p.colorB, p.colorA, std::exp(-d * d * 40.0 / scale));
                    break;
                }
                case Generator::Bars: {
                    static const Rgb kBars[7] = {{1,1,1},{1,1,0},{0,1,1},{0,1,0},
                                                 {1,0,1},{1,0,0},{0,0,1}};
                    c = kBars[std::min(6, x * 7 / width)];
                    break;
                }
            }
            out[static_cast<std::size_t>(y * width + x)] = clampRgb(c);
        }
    return out;
}

// ---------------------------------------------------------------- editor
PixelMapEditor::PixelMapEditor() { state_.cells.assign(72, ""); }
PixelMapEditor::PixelMapEditor(PixelMapState state) : state_(std::move(state)) {
    if (!validDims(state_.width, state_.height)) { state_.width = 12; state_.height = 6; }
    state_.cells.resize(static_cast<std::size_t>(state_.width * state_.height));
}

const MapFixture* PixelMapEditor::fixture(const std::string& id) const {
    for (const auto& f : state_.fixtures)
        if (f.id == id) return &f;
    return nullptr;
}
int PixelMapEditor::cellOf(const std::string& id) const {
    for (std::size_t i = 0; i < state_.cells.size(); ++i)
        if (state_.cells[i] == id) return static_cast<int>(i);
    return -1;
}
bool PixelMapEditor::fail(std::string why) { lastError_ = std::move(why); return false; }
bool PixelMapEditor::commit(PixelMapState next, const char*) {
    if (next == state_) return true; // no-op: no undo step
    undo_.push_back(state_);
    if (undo_.size() > 200) undo_.erase(undo_.begin());
    redo_.clear();
    state_ = std::move(next);
    lastError_.clear();
    return true;
}

bool PixelMapEditor::addFixture(MapFixture f) {
    if (f.id.empty()) return fail("fixture id is empty");
    if (fixture(f.id)) return fail("duplicate fixture id: " + f.id);
    if (f.universe < 1 || f.address < 1 ||
        f.address + f.channels() - 1 > kDmxUniverseCapacity)
        return fail("fixture patch out of range: " + f.id);
    auto next = state_;
    if (f.name.empty()) f.name = f.id;
    next.fixtures.push_back(std::move(f));
    return commit(std::move(next), "add");
}
bool PixelMapEditor::removeFixture(const std::string& id) {
    if (!fixture(id)) return fail("unknown fixture: " + id);
    auto next = state_;
    std::erase_if(next.fixtures, [&](const MapFixture& f) { return f.id == id; });
    for (auto& c : next.cells) if (c == id) c.clear();
    return commit(std::move(next), "remove");
}
bool PixelMapEditor::assign(int x, int y, const std::string& id) {
    if (x < 0 || y < 0 || x >= state_.width || y >= state_.height)
        return fail("cell out of grid");
    if (!fixture(id)) return fail("unknown fixture: " + id);
    auto next = state_;
    for (auto& c : next.cells) if (c == id) c.clear(); // move semantics
    next.cells[static_cast<std::size_t>(y * state_.width + x)] = id;
    return commit(std::move(next), "assign");
}
bool PixelMapEditor::unassign(int x, int y) {
    if (x < 0 || y < 0 || x >= state_.width || y >= state_.height)
        return fail("cell out of grid");
    auto next = state_;
    next.cells[static_cast<std::size_t>(y * state_.width + x)].clear();
    return commit(std::move(next), "unassign");
}
bool PixelMapEditor::swapCells(int x1, int y1, int x2, int y2) {
    auto in = [&](int x, int y) {
        return x >= 0 && y >= 0 && x < state_.width && y < state_.height;
    };
    if (!in(x1, y1) || !in(x2, y2)) return fail("cell out of grid");
    auto next = state_;
    std::swap(next.cells[static_cast<std::size_t>(y1 * state_.width + x1)],
              next.cells[static_cast<std::size_t>(y2 * state_.width + x2)]);
    return commit(std::move(next), "swap");
}
bool PixelMapEditor::resize(int width, int height) {
    if (!validDims(width, height)) return fail("invalid grid size");
    auto next = state_;
    std::vector<std::string> cells(static_cast<std::size_t>(width * height));
    for (int y = 0; y < std::min(height, state_.height); ++y)
        for (int x = 0; x < std::min(width, state_.width); ++x)
            cells[static_cast<std::size_t>(y * width + x)] =
                state_.cells[static_cast<std::size_t>(y * state_.width + x)];
    next.width = width; next.height = height; next.cells = std::move(cells);
    return commit(std::move(next), "resize");
}
bool PixelMapEditor::autoAssign(bool serpentine) {
    auto next = state_;
    next.serpentine = serpentine;
    std::fill(next.cells.begin(), next.cells.end(), "");
    GridOrderOptions opt; opt.serpentine = serpentine;
    const auto order = gridChainOrder(state_.width, state_.height, opt);
    const std::size_t n = std::min(order.size(), next.fixtures.size());
    for (std::size_t i = 0; i < n; ++i)
        next.cells[static_cast<std::size_t>(order[i])] = next.fixtures[i].id;
    return commit(std::move(next), "autoAssign");
}
bool PixelMapEditor::clearAssignments() {
    auto next = state_;
    std::fill(next.cells.begin(), next.cells.end(), "");
    return commit(std::move(next), "clear");
}
bool PixelMapEditor::setParams(ContentParams p) {
    if (!positiveFinite(p.scale) || !positiveFinite(p.gamma) ||
        !finiteIn(p.brightness, 0.0, 1.0) || !std::isfinite(p.speed))
        return fail("invalid content params");
    p.colorA = clampRgb(p.colorA); p.colorB = clampRgb(p.colorB);
    auto next = state_; next.params = p;
    return commit(std::move(next), "params");
}
bool PixelMapEditor::undo() {
    if (undo_.empty()) return fail("nothing to undo");
    redo_.push_back(state_);
    state_ = undo_.back(); undo_.pop_back();
    lastError_.clear();
    return true;
}
bool PixelMapEditor::redo() {
    if (redo_.empty()) return fail("nothing to redo");
    undo_.push_back(state_);
    state_ = redo_.back(); redo_.pop_back();
    lastError_.clear();
    return true;
}

IssueList PixelMapEditor::validate() const {
    IssueList issues;
    std::set<std::string> ids, placed;
    std::map<std::pair<int,int>, std::string> slots; // (universe,address)->id
    for (const auto& f : state_.fixtures) {
        if (!ids.insert(f.id).second)
            addIssue(issues, Severity::Error, "duplicate-fixture",
                     "duplicate fixture id " + f.id, f.id);
        if (f.universe < 1 || f.address < 1 ||
            f.address + f.channels() - 1 > kDmxUniverseCapacity) {
            addIssue(issues, Severity::Error, "patch-out-of-range",
                     f.id + " does not fit its universe", f.id);
            continue;
        }
        for (int ch = 0; ch < f.channels(); ++ch) {
            auto key = std::pair{f.universe, f.address + ch};
            auto [it, inserted] = slots.emplace(key, f.id);
            if (!inserted && it->second != f.id)
                addIssue(issues, Severity::Error, "dmx-overlap",
                         f.id + " overlaps " + it->second + " at U" +
                             std::to_string(f.universe) + "." +
                             std::to_string(f.address + ch), f.id);
        }
        if (cellOf(f.id) < 0)
            addIssue(issues, Severity::Warning, "unassigned-fixture",
                     f.id + " is not assigned to a pixel", f.id);
    }
    int empty = 0;
    for (const auto& c : state_.cells) {
        if (c.empty()) { ++empty; continue; }
        if (!fixture(c))
            addIssue(issues, Severity::Error, "unknown-cell-fixture",
                     "cell references unknown fixture " + c, c);
        else if (!placed.insert(c).second)
            addIssue(issues, Severity::Error, "duplicate-assignment",
                     c + " assigned to more than one pixel", c);
    }
    if (empty > 0)
        addIssue(issues, Severity::Info, "empty-cells",
                 std::to_string(empty) + " empty pixel(s)");
    return issues;
}

// --------------------------------------------------------------- sampling
SampleResult PixelMapEditor::render(const std::vector<Rgb>& colors) const {
    SampleResult res;
    res.cellColors = colors;
    res.issues = validate();
    const double bright = clamp01(state_.params.brightness);
    const double gamma = positiveFinite(state_.params.gamma) ? state_.params.gamma : 1.0;
    auto shape = [&](double v) { return std::pow(clamp01(v), gamma) * bright; };
    for (const auto& f : state_.fixtures) {
        FixtureSample s;
        s.fixtureId = f.id;
        s.cell = cellOf(f.id);
        if (s.cell >= 0 && static_cast<std::size_t>(s.cell) < colors.size()) {
            const Rgb c = colors[static_cast<std::size_t>(s.cell)];
            s.color = {shape(c.r), shape(c.g), shape(c.b)};
        }
        if (!f.enabled) s.color = {};
        const double w = std::min({s.color.r, s.color.g, s.color.b});
        const double lum = 0.2126 * s.color.r + 0.7152 * s.color.g + 0.0722 * s.color.b;
        for (int ch = 0; ch < f.channels(); ++ch) {
            double v = 0;
            switch (componentAt(f.format, ch)) {
                case 'R': v = s.color.r; break;
                case 'G': v = s.color.g; break;
                case 'B': v = s.color.b; break;
                case 'W': v = f.format == ColorFormat::Mono ? lum : w; break;
                case 'A': v = (s.color.r + s.color.g) / 2; break; // amber approx
                default: v = 0; break;                             // UV etc.
            }
            s.bytes.push_back(toByte(v));
        }
        // Write into the virtual universe; overlap/out-of-range fixtures
        // are reported by validate() and skipped, never half-written.
        const bool fits = f.universe >= 1 && f.address >= 1 &&
                          f.address + f.channels() - 1 <= kDmxUniverseCapacity;
        bool overlap = false;
        if (fits)
            for (const auto& o : state_.fixtures)
                if (o.id != f.id && o.universe == f.universe &&
                    o.address < f.address + f.channels() &&
                    f.address < o.address + o.channels())
                    overlap = true;
        if (fits && !overlap && s.cell >= 0) {
            auto& uni = res.universes[f.universe];
            for (int ch = 0; ch < f.channels(); ++ch)
                uni[static_cast<std::size_t>(f.address - 1 + ch)] =
                    s.bytes[static_cast<std::size_t>(ch)];
        }
        res.fixtures.push_back(std::move(s));
    }
    std::uint32_t hash = 2166136261u;
    for (const auto& [u, buf] : res.universes) {
        hash = (hash ^ static_cast<std::uint32_t>(u)) * 16777619u;
        for (auto b : buf) {
            if (b) ++res.activeChannels;
            hash = (hash ^ b) * 16777619u;
        }
    }
    res.checksum = hash;
    return res;
}

SampleResult PixelMapEditor::sample(double t) const {
    return render(generateContent(state_.width, state_.height, state_.params, t));
}

SampleResult PixelMapEditor::sampleSource(const std::vector<Rgb>& source,
                                          int srcW, int srcH,
                                          SampleMode mode) const {
    std::vector<Rgb> colors(static_cast<std::size_t>(state_.width * state_.height));
    if (srcW < 1 || srcH < 1 ||
        source.size() < static_cast<std::size_t>(srcW * srcH)) {
        auto res = render(colors);
        addIssue(res.issues, Severity::Error, "bad-source",
                 "source raster smaller than declared size");
        return res;
    }
    auto at = [&](int x, int y) {
        return source[static_cast<std::size_t>(
            std::clamp(y, 0, srcH - 1) * srcW + std::clamp(x, 0, srcW - 1))];
    };
    for (int y = 0; y < state_.height; ++y)
        for (int x = 0; x < state_.width; ++x) {
            const double fx = (x + 0.5) / state_.width * srcW - 0.5;
            const double fy = (y + 0.5) / state_.height * srcH - 0.5;
            Rgb c;
            if (mode == SampleMode::Nearest) {
                c = at(static_cast<int>(std::lround(fx)),
                       static_cast<int>(std::lround(fy)));
            } else {
                const int x0 = static_cast<int>(std::floor(fx));
                const int y0 = static_cast<int>(std::floor(fy));
                const double tx = fx - x0, ty = fy - y0;
                c = mixRgb(mixRgb(at(x0, y0), at(x0 + 1, y0), tx),
                           mixRgb(at(x0, y0 + 1), at(x0 + 1, y0 + 1), tx), ty);
            }
            colors[static_cast<std::size_t>(y * state_.width + x)] = clampRgb(c);
        }
    return render(colors);
}

// ------------------------------------------------------------------- JSON
std::string PixelMapEditor::toJson() const {
    std::string s = "{\"format\":\"lumen-pixelmap\",\"version\":1";
    s += ",\"width\":" + std::to_string(state_.width);
    s += ",\"height\":" + std::to_string(state_.height);
    s += ",\"serpentine\":" + std::string(state_.serpentine ? "true" : "false");
    const auto& p = state_.params;
    s += ",\"params\":{\"generator\":\"" + std::string(toString(p.generator)) + "\"";
    auto rgb = [](Rgb c) {
        return "[" + num(c.r) + "," + num(c.g) + "," + num(c.b) + "]";
    };
    s += ",\"colorA\":" + rgb(p.colorA) + ",\"colorB\":" + rgb(p.colorB);
    s += ",\"speed\":" + num(p.speed) + ",\"scale\":" + num(p.scale);
    s += ",\"brightness\":" + num(p.brightness) + ",\"gamma\":" + num(p.gamma) + "}";
    s += ",\"fixtures\":[";
    bool first = true;
    for (const auto& f : state_.fixtures) {
        if (!first) s += ",";
        first = false;
        s += "{\"id\":\"" + jsonEscape(f.id) + "\",\"name\":\"" +
             jsonEscape(f.name) + "\",\"universe\":" + std::to_string(f.universe) +
             ",\"address\":" + std::to_string(f.address) + ",\"format\":\"" +
             toString(f.format) + "\",\"enabled\":" +
             (f.enabled ? "true" : "false") + "}";
    }
    s += "],\"cells\":[";
    first = true;
    for (const auto& c : state_.cells) {
        if (!first) s += ",";
        first = false;
        s += "\"" + jsonEscape(c) + "\"";
    }
    return s + "]}";
}

namespace {
// Minimal JSON value parser (objects/arrays/strings/numbers/bools/null),
// enough for our own save format; rejects trailing garbage.
struct Json {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    bool boolean = false;
    double number = 0;
    std::string str;
    std::vector<Json> arr;
    std::map<std::string, Json> obj;
    const Json* get(const char* key) const {
        if (type != Obj) return nullptr;
        auto it = obj.find(key);
        return it == obj.end() ? nullptr : &it->second;
    }
};
struct Parser {
    const char* p; const char* end;
    int depth = 0;  // fuzz S38.03: cap nesting (was unbounded recursion)
    void ws() { while (p < end && (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r')) ++p; }
    bool parse(Json& out) { ws(); return value(out) && (ws(), p == end); }
    bool value(Json& out) {
        ws();
        if (p >= end || depth > 200) return false;
        ++depth; struct Guard { int& d; ~Guard() { --d; } } guard{depth};
        if (*p == '{') {
            ++p; out.type = Json::Obj; ws();
            if (p < end && *p == '}') { ++p; return true; }
            while (true) {
                Json key; ws();
                if (!string(key.str)) return false;
                ws(); if (p >= end || *p++ != ':') return false;
                Json v; if (!value(v)) return false;
                out.obj[std::move(key.str)] = std::move(v);
                ws();
                if (p < end && *p == ',') { ++p; continue; }
                if (p < end && *p == '}') { ++p; return true; }
                return false;
            }
        }
        if (*p == '[') {
            ++p; out.type = Json::Arr; ws();
            if (p < end && *p == ']') { ++p; return true; }
            while (true) {
                Json v; if (!value(v)) return false;
                out.arr.push_back(std::move(v));
                ws();
                if (p < end && *p == ',') { ++p; continue; }
                if (p < end && *p == ']') { ++p; return true; }
                return false;
            }
        }
        if (*p == '"') { out.type = Json::Str; return string(out.str); }
        if (end - p >= 4 && std::string(p, p + 4) == "true") {
            p += 4; out.type = Json::Bool; out.boolean = true; return true;
        }
        if (end - p >= 5 && std::string(p, p + 5) == "false") {
            p += 5; out.type = Json::Bool; return true;
        }
        if (end - p >= 4 && std::string(p, p + 4) == "null") {
            p += 4; out.type = Json::Null; return true;
        }
        char* stop = nullptr;
        out.number = std::strtod(p, &stop);
        if (stop == p) return false;
        p = stop; out.type = Json::Num;
        return std::isfinite(out.number);
    }
    bool string(std::string& out) {
        if (p >= end || *p++ != '"') return false;
        out.clear();
        while (p < end && *p != '"') {
            if (*p == '\\') {
                if (++p >= end) return false;
                switch (*p) {
                    case 'n': out += '\n'; break;
                    case 't': out += '\t'; break;
                    case 'r': out += '\r'; break;
                    case 'u': { // BMP only; our writer emits \u00XX controls
                        if (end - p < 5) return false;
                        int code = 0;  // validate hex (stoi threw on bad input)
                        for (int k = 1; k <= 4; ++k) {
                            const char h = p[k];
                            code <<= 4;
                            if (h >= '0' && h <= '9') code += h - '0';
                            else if (h >= 'a' && h <= 'f') code += h - 'a' + 10;
                            else if (h >= 'A' && h <= 'F') code += h - 'A' + 10;
                            else return false;
                        }
                        out += static_cast<char>(code);
                        p += 4; break;
                    }
                    default: out += *p; break;
                }
                ++p;
            } else out += *p++;
        }
        if (p >= end) return false;
        ++p;
        return true;
    }
};
bool formatFromString(const std::string& s, ColorFormat& out) {
    for (auto f : {ColorFormat::Mono, ColorFormat::RGB, ColorFormat::GRB,
                   ColorFormat::BGR, ColorFormat::RGBW, ColorFormat::GRBW,
                   ColorFormat::RGBA, ColorFormat::RGBWA, ColorFormat::RGBWAUV})
        if (s == toString(f)) { out = f; return true; }
    return false;
}
} // namespace

bool PixelMapEditor::fromJson(const std::string& json) {
    Json root;
    Parser parser{json.data(), json.data() + json.size()};
    if (!parser.parse(root) || root.type != Json::Obj)
        return fail("invalid pixel-map JSON");
    if (const Json* fmt = root.get("format");
        !fmt || fmt->str != "lumen-pixelmap")
        return fail("not a lumen-pixelmap file");
    PixelMapState next;
    auto getInt = [&](const char* key, int& out) {
        const Json* v = root.get(key);
        if (!v || v->type != Json::Num || !std::isfinite(v->number) ||
            v->number < -1000000.0 || v->number > 1000000.0)
            return false;  // fuzz S38.03: was float-cast UB on huge values
        out = static_cast<int>(v->number);
        return true;
    };
    if (!getInt("width", next.width) || !getInt("height", next.height) ||
        !validDims(next.width, next.height))
        return fail("invalid grid size in file");
    if (const Json* s = root.get("serpentine"); s && s->type == Json::Bool)
        next.serpentine = s->boolean;
    if (const Json* prm = root.get("params"); prm && prm->type == Json::Obj) {
        if (const Json* g = prm->get("generator");
            g && !generatorFromString(g->str, next.params.generator))
            return fail("unknown generator in file");
        auto getRgb = [&](const char* key, Rgb& c) {
            const Json* v = prm->get(key);
            if (v && v->type == Json::Arr && v->arr.size() == 3)
                c = clampRgb({v->arr[0].number, v->arr[1].number, v->arr[2].number});
        };
        getRgb("colorA", next.params.colorA);
        getRgb("colorB", next.params.colorB);
        auto getNum = [&](const char* key, double& d) {
            const Json* v = prm->get(key);
            if (v && v->type == Json::Num) d = v->number;
        };
        getNum("speed", next.params.speed);
        getNum("scale", next.params.scale);
        getNum("brightness", next.params.brightness);
        getNum("gamma", next.params.gamma);
        if (!positiveFinite(next.params.scale) ||
            !positiveFinite(next.params.gamma) ||
            !finiteIn(next.params.brightness, 0.0, 1.0))
            return fail("invalid content params in file");
    }
    const Json* fixtures = root.get("fixtures");
    const Json* cells = root.get("cells");
    if (!fixtures || fixtures->type != Json::Arr || !cells ||
        cells->type != Json::Arr ||
        cells->arr.size() != static_cast<std::size_t>(next.width * next.height))
        return fail("fixtures/cells missing or wrong size in file");
    std::set<std::string> ids;
    for (const auto& jf : fixtures->arr) {
        MapFixture f;
        const Json* id = jf.get("id");
        if (!id || id->str.empty() || !ids.insert(id->str).second)
            return fail("duplicate/empty fixture id in file");
        f.id = id->str;
        if (const Json* n = jf.get("name")) f.name = n->str;
        if (f.name.empty()) f.name = f.id;
        // Fuzz S38.03: validate before cast (6.5e14 was float-cast UB).
        auto getPatchInt = [&](const char* key, int& out) {
            const Json* v = jf.get(key);
            if (!v) return true;
            if (v->type != Json::Num || !std::isfinite(v->number) ||
                v->number < 1.0 || v->number > 1000000.0)
                return false;
            out = static_cast<int>(v->number);
            return true;
        };
        if (!getPatchInt("universe", f.universe) ||
            !getPatchInt("address", f.address))
            return fail("fixture patch out of range in file: " + f.id);
        if (const Json* fm = jf.get("format");
            fm && !formatFromString(fm->str, f.format))
            return fail("unknown colour format in file");
        if (const Json* e = jf.get("enabled"); e && e->type == Json::Bool)
            f.enabled = e->boolean;
        if (f.universe < 1 || f.address < 1 ||
            f.address + f.channels() - 1 > kDmxUniverseCapacity)
            return fail("fixture patch out of range in file: " + f.id);
        next.fixtures.push_back(std::move(f));
    }
    std::set<std::string> placed;
    for (const auto& jc : cells->arr) {
        if (jc.type != Json::Str) return fail("cell is not a string in file");
        if (!jc.str.empty()) {
            if (!ids.count(jc.str))
                return fail("cell references unknown fixture: " + jc.str);
            if (!placed.insert(jc.str).second)
                return fail("fixture assigned twice in file: " + jc.str);
        }
        next.cells.push_back(jc.str);
    }
    return commit(std::move(next), "load");
}

PixelMapEditor makeDemoPixelMap() {
    PixelMapState st;
    st.width = 12; st.height = 6;
    st.cells.assign(72, "");
    st.params.generator = Generator::Plasma;
    int universe = 1, address = 1;
    for (int i = 0; i < 60; ++i) {
        MapFixture f;
        f.id = "px" + std::to_string(i + 1);
        const bool bar = i >= 48;
        f.format = bar ? ColorFormat::GRB
                       : (i % 3 == 0 ? ColorFormat::RGBW : ColorFormat::RGB);
        f.name = (bar ? "Pixel Bar " : "Wash Pixel ") + std::to_string(i + 1);
        if (address + f.channels() - 1 > kDmxUniverseCapacity) {
            ++universe; address = 1;
        }
        f.universe = universe; f.address = address;
        address += f.channels();
        st.fixtures.push_back(std::move(f));
    }
    PixelMapEditor ed(std::move(st));
    ed.autoAssign(true);
    return ed;
}

} // namespace lumen::led2

// ------------------------------------------------------------------ C ABI
namespace {
using lumen::led2::PixelMapEditor;
PixelMapEditor* asEditor(void* p) { return static_cast<PixelMapEditor*>(p); }
thread_local std::string g_buf;
const char* keep(std::string s) { g_buf = std::move(s); return g_buf.c_str(); }
std::string hexColor(lumen::led2::Rgb c) {
    char buf[8];
    std::snprintf(buf, sizeof buf, "#%02x%02x%02x",
                  static_cast<int>(std::lround(std::clamp(c.r, 0.0, 1.0) * 255)),
                  static_cast<int>(std::lround(std::clamp(c.g, 0.0, 1.0) * 255)),
                  static_cast<int>(std::lround(std::clamp(c.b, 0.0, 1.0) * 255)));
    return buf;
}
} // namespace

extern "C" {
void* lumen_pixelmap_create_demo() {
    return new PixelMapEditor(lumen::led2::makeDemoPixelMap());
}
void lumen_pixelmap_destroy(void* ed) { delete asEditor(ed); }
const char* lumen_pixelmap_last_error(void* ed) {
    return ed ? keep(asEditor(ed)->lastError()) : "";
}
const char* lumen_pixelmap_state_json(void* ed) {
    if (!ed) return "{}";
    auto* e = asEditor(ed);
    const auto& st = e->state();
    std::string s = "{\"width\":" + std::to_string(st.width) +
                    ",\"height\":" + std::to_string(st.height) +
                    ",\"serpentine\":" + (st.serpentine ? "true" : "false") +
                    ",\"generator\":\"" + lumen::led2::toString(st.params.generator) +
                    "\",\"brightness\":" + std::to_string(st.params.brightness) +
                    ",\"speed\":" + std::to_string(st.params.speed) +
                    ",\"scale\":" + std::to_string(st.params.scale) +
                    ",\"canUndo\":" + (e->canUndo() ? "true" : "false") +
                    ",\"canRedo\":" + (e->canRedo() ? "true" : "false") +
                    ",\"cells\":[";
    bool first = true;
    for (const auto& c : st.cells) {
        if (!first) s += ",";
        first = false;
        int idx = -1;
        for (std::size_t i = 0; i < st.fixtures.size(); ++i)
            if (st.fixtures[i].id == c) idx = static_cast<int>(i);
        s += std::to_string(idx);
    }
    s += "],\"fixtures\":[";
    first = true;
    for (const auto& f : st.fixtures) {
        if (!first) s += ",";
        first = false;
        s += "{\"id\":\"" + lumen::led2::jsonEscape(f.id) + "\",\"name\":\"" +
             lumen::led2::jsonEscape(f.name) + "\",\"universe\":" +
             std::to_string(f.universe) + ",\"address\":" +
             std::to_string(f.address) + ",\"format\":\"" +
             lumen::led2::toString(f.format) + "\",\"channels\":" +
             std::to_string(f.channels()) + ",\"cell\":" +
             std::to_string(e->cellOf(f.id)) + "}";
    }
    s += "],\"issues\":[";
    first = true;
    for (const auto& i : e->validate()) {
        if (!first) s += ",";
        first = false;
        s += "{\"severity\":\"" + std::string(lumen::led2::toString(i.severity)) +
             "\",\"code\":\"" + i.code + "\",\"message\":\"" +
             lumen::led2::jsonEscape(i.message) + "\"}";
    }
    return keep(s + "]}");
}
const char* lumen_pixelmap_sample_json(void* ed, double t) {
    if (!ed) return "{}";
    auto* e = asEditor(ed);
    const auto res = e->sample(t);
    std::string s = "{\"colors\":[";
    bool first = true;
    for (std::size_t i = 0; i < res.cellColors.size(); ++i) {
        if (!first) s += ",";
        first = false;
        // Show the shaped output colour (brightness/gamma applied),
        // matching what lands in the virtual DMX buffers.
        const auto& prm = e->state().params;
        auto shape = [&](double v) {
            return std::pow(std::clamp(v, 0.0, 1.0), prm.gamma) *
                   std::clamp(prm.brightness, 0.0, 1.0);
        };
        const auto c = res.cellColors[i];
        s += e->state().cells[i].empty()
                 ? "\"\""
                 : "\"" + hexColor({shape(c.r), shape(c.g), shape(c.b)}) + "\"";
    }
    s += "],\"activeChannels\":" + std::to_string(res.activeChannels) +
         ",\"universes\":" + std::to_string(res.universes.size()) +
         ",\"checksum\":" + std::to_string(res.checksum) + ",\"dmx\":[";
    first = true;
    int shown = 0;
    for (const auto& [u, buf] : res.universes)
        for (int i = 0; i < 512 && shown < 24; ++i)
            if (buf[static_cast<std::size_t>(i)]) {
                if (!first) s += ",";
                first = false; ++shown;
                s += "\"U" + std::to_string(u) + "." + std::to_string(i + 1) +
                     "=" + std::to_string(buf[static_cast<std::size_t>(i)]) + "\"";
            }
    return keep(s + "]}");
}
int lumen_pixelmap_assign(void* ed, int cell, int fixtureIndex) {
    if (!ed) return 0;
    auto* e = asEditor(ed);
    const auto& st = e->state();
    if (cell < 0 || cell >= st.width * st.height || fixtureIndex < 0 ||
        fixtureIndex >= static_cast<int>(st.fixtures.size()))
        return 0;
    return e->assign(cell % st.width, cell / st.width,
                     st.fixtures[static_cast<std::size_t>(fixtureIndex)].id) ? 1 : 0;
}
int lumen_pixelmap_unassign(void* ed, int cell) {
    if (!ed) return 0;
    auto* e = asEditor(ed);
    const auto& st = e->state();
    if (cell < 0 || cell >= st.width * st.height) return 0;
    return e->unassign(cell % st.width, cell / st.width) ? 1 : 0;
}
int lumen_pixelmap_auto_assign(void* ed, int serpentine) {
    return ed && asEditor(ed)->autoAssign(serpentine != 0) ? 1 : 0;
}
int lumen_pixelmap_clear(void* ed) {
    return ed && asEditor(ed)->clearAssignments() ? 1 : 0;
}
int lumen_pixelmap_resize(void* ed, int w, int h) {
    return ed && asEditor(ed)->resize(w, h) ? 1 : 0;
}
int lumen_pixelmap_set_generator(void* ed, int generator) {
    if (!ed || generator < 0 || generator > 6) return 0;
    auto* e = asEditor(ed);
    auto p = e->state().params;
    p.generator = static_cast<lumen::led2::Generator>(generator);
    return e->setParams(p) ? 1 : 0;
}
int lumen_pixelmap_set_params(void* ed, double brightness, double speed,
                              double scale) {
    if (!ed) return 0;
    auto* e = asEditor(ed);
    auto p = e->state().params;
    p.brightness = brightness; p.speed = speed; p.scale = scale;
    return e->setParams(p) ? 1 : 0;
}
int lumen_pixelmap_undo(void* ed) { return ed && asEditor(ed)->undo() ? 1 : 0; }
int lumen_pixelmap_redo(void* ed) { return ed && asEditor(ed)->redo() ? 1 : 0; }
const char* lumen_pixelmap_save(void* ed) {
    return ed ? keep(asEditor(ed)->toJson()) : "";
}
int lumen_pixelmap_load(void* ed, const char* json) {
    return ed && json && asEditor(ed)->fromJson(json) ? 1 : 0;
}
} // extern "C"

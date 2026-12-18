// LUMEN fx9 — effect proofing layer (depth 9). See fx9.hpp.
// Demo-safe model code: no output paths, deterministic, allocation-free
// Translator9::translate() (row scratch preallocated at cook).
#include "lumen/fx9/fx9.hpp"

#include <algorithm>
#include <iterator>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <limits>
#include <set>
#include <sstream>

namespace lumen::fx9 {
namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
bool driven(double v) noexcept { return !std::isnan(v); }
double clamp01(double v) noexcept {
    if (std::isnan(v)) return 0.0;
    return std::clamp(v, 0.0, 1.0); // also tames +/-inf
}
std::string lower(std::string_view s) {
    std::string r(s);
    for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}
bool containsCi(std::string_view hay, std::string_view needle) {
    return lower(hay).find(lower(needle)) != std::string::npos;
}
std::string fmt(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}
std::string quote(std::string_view s) {
    std::string r = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') r += '\\';
        if (c == '\n') { r += "\\n"; continue; }
        r += c;
    }
    r += '"';
    return r;
}
bool tokenize(std::string_view line, std::vector<std::string>& out) {
    out.clear();
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i]))) ++i;
        if (i >= line.size()) break;
        std::string tok;
        while (i < line.size() && !std::isspace(static_cast<unsigned char>(line[i]))) {
            if (line[i] == '"') {
                ++i;
                bool closed = false;
                while (i < line.size()) {
                    char c = line[i++];
                    if (c == '\\' && i < line.size()) {
                        char e = line[i++];
                        tok += (e == 'n' ? '\n' : e);
                    } else if (c == '"') { closed = true; break; }
                    else tok += c;
                }
                if (!closed) return false;
            } else {
                tok += line[i++];
            }
        }
        out.push_back(std::move(tok));
    }
    return true;
}
struct Kv {
    std::map<std::string, std::string> m;
    bool has(std::string_view k) const { return m.count(std::string(k)) != 0; }
    std::string str(std::string_view k, std::string_view dflt = "") const {
        auto it = m.find(std::string(k));
        return it == m.end() ? std::string(dflt) : it->second;
    }
    double num(std::string_view k, double dflt) const {
        auto it = m.find(std::string(k));
        if (it == m.end()) return dflt;
        try { return std::stod(it->second); } catch (...) { return dflt; }
    }
    long long integer(std::string_view k, long long dflt) const {
        return static_cast<long long>(num(k, static_cast<double>(dflt)));
    }
    bool boolean(std::string_view k, bool dflt) const {
        auto it = m.find(std::string(k));
        if (it == m.end()) return dflt;
        return it->second == "1" || it->second == "true";
    }
};
bool parseKv(std::span<const std::string> toks, Kv& kv) {
    for (const auto& t : toks) {
        auto eq = t.find('=');
        if (eq == std::string::npos) return false;
        kv.m[t.substr(0, eq)] = t.substr(eq + 1);
    }
    return true;
}
std::vector<std::string> splitLines(std::string_view text) {
    std::vector<std::string> lines;
    std::string cur;
    for (char c : text) {
        if (c == '\n') { lines.push_back(cur); cur.clear(); }
        else if (c != '\r') cur += c;
    }
    if (!cur.empty()) lines.push_back(cur);
    return lines;
}
std::string joinAttrs(const std::vector<AttributeId>& attrs) {
    std::string r;
    for (std::size_t i = 0; i < attrs.size(); ++i) {
        if (i) r += ',';
        r += std::to_string(attrs[i]);
    }
    return r;
}
bool parseAttrs(std::string_view s, std::vector<AttributeId>& out) {
    out.clear();
    if (s.empty()) return true;
    std::size_t i = 0;
    while (i <= s.size()) {
        auto comma = s.find(',', i);
        auto part = s.substr(i, comma == std::string_view::npos
                                     ? std::string_view::npos : comma - i);
        if (part.empty()) return false;
        try {
            long v = std::stol(std::string(part));
            if (v < 0 || v > 65535) return false;
            out.push_back(static_cast<AttributeId>(v));
        } catch (...) { return false; }
        if (comma == std::string_view::npos) break;
        i = comma + 1;
    }
    return true;
}
void addIssue(std::vector<Issue>& v, bool error, std::string msg) {
    v.push_back(Issue{error, std::move(msg)});
}

} // namespace

// ------------------------------------------------------------- rig profiles
std::string_view colorMixName(ColorMix9 m) noexcept {
    switch (m) {
        case ColorMix9::None: return "none";
        case ColorMix9::Rgb: return "rgb";
        case ColorMix9::Rgbw: return "rgbw";
        case ColorMix9::Cmy: return "cmy";
        case ColorMix9::Wheel: return "wheel";
        case ColorMix9::FixedWhite: return "fixedwhite";
    }
    return "none";
}
bool colorMixFromName(std::string_view name, ColorMix9& out) noexcept {
    for (auto m : {ColorMix9::None, ColorMix9::Rgb, ColorMix9::Rgbw,
                   ColorMix9::Cmy, ColorMix9::Wheel, ColorMix9::FixedWhite})
        if (colorMixName(m) == name) { out = m; return true; }
    return false;
}
std::string_view severityName(Severity9 s) noexcept {
    switch (s) {
        case Severity9::Info: return "info";
        case Severity9::Warn: return "warn";
        case Severity9::Fail: return "fail";
    }
    return "info";
}
std::string_view cueTriggerName(CueTrigger9 t) noexcept {
    switch (t) {
        case CueTrigger9::Manual: return "manual";
        case CueTrigger9::Follow: return "follow";
        case CueTrigger9::Hang: return "hang";
    }
    return "manual";
}
bool cueTriggerFromName(std::string_view name, CueTrigger9& out) noexcept {
    for (auto t : {CueTrigger9::Manual, CueTrigger9::Follow, CueTrigger9::Hang})
        if (cueTriggerName(t) == name) { out = t; return true; }
    return false;
}

bool FixtureProfile9::supports(AttributeId a) const noexcept {
    if (attributes.empty()) return true;
    return std::find(attributes.begin(), attributes.end(), a) != attributes.end();
}
std::vector<Issue> FixtureProfile9::validate() const {
    std::vector<Issue> v;
    if (name.empty()) addIssue(v, true, "profile name is empty");
    if (colorMix == ColorMix9::Wheel && wheel.empty())
        addIssue(v, true, "wheel profile '" + name + "' has no wheel slots");
    if (panUsable <= 0 || panUsable > 1 || tiltUsable <= 0 || tiltUsable > 1)
        addIssue(v, true, "profile '" + name + "' usable pan/tilt must be in (0,1]");
    if (panRangeDeg <= 0 || tiltRangeDeg <= 0)
        addIssue(v, true, "profile '" + name + "' pan/tilt range must be > 0");
    if (maxStrobeHz < 0) addIssue(v, true, "profile '" + name + "' maxStrobeHz < 0");
    if (dimmerGamma <= 0 || colorGamma <= 0)
        addIssue(v, true, "profile '" + name + "' gamma must be > 0");
    if (powerW < 0 || idlePowerW < 0 || idlePowerW > powerW)
        addIssue(v, true, "profile '" + name + "' power/idle inconsistent");
    if (zoomMinDeg < 0 || zoomMaxDeg <= zoomMinDeg)
        addIssue(v, true, "profile '" + name + "' zoom range inconsistent");
    std::set<AttributeId> seen;
    for (auto a : attributes)
        if (!seen.insert(a).second)
            addIssue(v, false, "profile '" + name + "' lists an attribute twice");
    for (const auto& s : wheel)
        if (s.r < 0 || s.r > 1 || s.g < 0 || s.g > 1 || s.b < 0 || s.b > 1)
            addIssue(v, true, "profile '" + name + "' wheel slot colour outside 0..1");
    if (!hasDimmer && colorMix == ColorMix9::Wheel)
        addIssue(v, false, "profile '" + name +
                           "': virtual dimmer cannot dim a colour wheel");
    if (!hasDimmer && (colorMix == ColorMix9::None ||
                       colorMix == ColorMix9::FixedWhite))
        addIssue(v, false, "profile '" + name +
                           "': no dimmer and no colour mix; intensity is lost");
    return v;
}

std::vector<FixtureProfile9> factoryProfiles() {
    std::vector<FixtureProfile9> out;
    {
        FixtureProfile9 p;
        p.name = "LED Wash RGBW";
        p.attributes = {attr::Dimmer, attr::Pan, attr::Tilt, attr::Red,
                        attr::Green, attr::Blue, attr::White, attr::Zoom,
                        attr::Strobe};
        p.hasDimmer = false; // virtual dimmer over RGBW
        p.colorMix = ColorMix9::Rgbw;
        p.powerW = 180; p.idlePowerW = 8; p.maxStrobeHz = 20;
        out.push_back(p);
    }
    {
        FixtureProfile9 p;
        p.name = "LED Spot CMY";
        p.attributes = {attr::Dimmer, attr::Pan, attr::Tilt, attr::Red,
                        attr::Green, attr::Blue, attr::Zoom, attr::Focus,
                        attr::Iris, attr::Frost, attr::Strobe, attr::Gobo};
        p.hasDimmer = true;
        p.colorMix = ColorMix9::Cmy; // R/G/B columns carry C/M/Y
        p.panUsable = 0.92; p.tiltUsable = 0.9;
        p.powerW = 320; p.idlePowerW = 15; p.maxStrobeHz = 15;
        p.zoomMinDeg = 7; p.zoomMaxDeg = 45;
        out.push_back(p);
    }
    {
        FixtureProfile9 p;
        p.name = "Beam Wheel";
        p.attributes = {attr::Dimmer, attr::Pan, attr::Tilt, attr::ColorWheel,
                        attr::Zoom, attr::Strobe, attr::Gobo, attr::Frost};
        p.hasDimmer = true;
        p.colorMix = ColorMix9::Wheel;
        p.wheel = {{"Open", 1, 1, 1}, {"Red", 1, 0, 0}, {"Orange", 1, 0.45, 0},
                   {"Yellow", 1, 0.9, 0}, {"Green", 0, 0.8, 0.2},
                   {"Cyan", 0, 0.85, 0.9}, {"Blue", 0.1, 0.2, 1},
                   {"Magenta", 0.9, 0.1, 0.8}};
        p.powerW = 400; p.idlePowerW = 20; p.maxStrobeHz = 12;
        p.zoomMinDeg = 3; p.zoomMaxDeg = 25;
        out.push_back(p);
    }
    {
        FixtureProfile9 p;
        p.name = "Strobe Bar";
        p.attributes = {attr::Dimmer, attr::Strobe, attr::White};
        p.hasDimmer = true;
        p.colorMix = ColorMix9::FixedWhite;
        p.powerW = 600; p.idlePowerW = 10; p.maxStrobeHz = 25;
        out.push_back(p);
    }
    {
        FixtureProfile9 p;
        p.name = "Tungsten Dimmer";
        p.attributes = {attr::Dimmer};
        p.hasDimmer = true;
        p.colorMix = ColorMix9::FixedWhite;
        p.dimmerGamma = 1.6; // filament response approximation
        p.powerW = 1000; p.idlePowerW = 0; p.maxStrobeHz = 0;
        out.push_back(p);
    }
    {
        FixtureProfile9 p;
        p.name = "Pixel Bar RGB";
        p.attributes = {attr::Red, attr::Green, attr::Blue};
        p.hasDimmer = false;
        p.colorMix = ColorMix9::Rgb;
        p.powerW = 60; p.idlePowerW = 4; p.maxStrobeHz = 0;
        out.push_back(p);
    }
    return out;
}
const FixtureProfile9* profileByName(const std::vector<FixtureProfile9>& profiles,
                                     std::string_view name) noexcept {
    for (const auto& p : profiles)
        if (p.name == name) return &p;
    return nullptr;
}

int Rig9::addProfile(FixtureProfile9 p) {
    if (profiles.size() >= kMaxProfiles) return -1;
    profiles.push_back(std::move(p));
    return static_cast<int>(profiles.size()) - 1;
}
bool Rig9::assign(std::size_t fixture, int profile) {
    if (profile < 0 || static_cast<std::size_t>(profile) >= profiles.size())
        return false;
    if (assignment.size() <= fixture) assignment.resize(fixture + 1, 0);
    assignment[fixture] = profile;
    return true;
}
std::size_t Rig9::assignRange(std::size_t begin, std::size_t end, int profile) {
    if (end < begin) return 0;
    std::size_t n = 0;
    for (std::size_t i = begin; i <= end; ++i)
        if (assign(i, profile)) ++n;
    return n;
}
int Rig9::profileIndexFor(std::size_t fixture) const noexcept {
    if (fixture < assignment.size()) return assignment[fixture];
    return profiles.empty() ? -1 : 0;
}
const FixtureProfile9* Rig9::profileFor(std::size_t fixture) const noexcept {
    int i = profileIndexFor(fixture);
    if (i < 0 || static_cast<std::size_t>(i) >= profiles.size()) return nullptr;
    return &profiles[static_cast<std::size_t>(i)];
}
std::vector<Issue> Rig9::validate(int fixtureCount) const {
    std::vector<Issue> v;
    if (profiles.empty()) addIssue(v, true, "rig has no fixture profiles");
    if (fixtureCount <= 0) addIssue(v, true, "rig fixture count must be > 0");
    for (const auto& p : profiles)
        for (auto& i : p.validate()) v.push_back(i);
    if (!assignment.empty() &&
        static_cast<int>(assignment.size()) != fixtureCount)
        addIssue(v, true, "rig assignment size != fixture count");
    for (int a : assignment)
        if (a < 0 || static_cast<std::size_t>(a) >= profiles.size())
            addIssue(v, true, "rig assignment references a missing profile");
    return v;
}

// --------------------------------------------------------------- translator
TranslatorResult9 cookTranslator(const Rig9& rig, int fixtureCount,
                                 std::span<const AttributeId> attributes) {
    TranslatorResult9 res;
    res.issues = rig.validate(fixtureCount);
    if (attributes.empty()) addIssue(res.issues, true, "no attribute columns");
    std::set<AttributeId> seen;
    for (auto a : attributes)
        if (!seen.insert(a).second)
            addIssue(res.issues, true, "duplicate attribute column");
    if (fx2::hasErrors(res.issues)) return res;

    Translator9& t = res.translator;
    t.fixtureCount_ = fixtureCount;
    t.attrs_.assign(attributes.begin(), attributes.end());
    t.profiles_ = rig.profiles;
    t.fixtureProfile_.resize(static_cast<std::size_t>(fixtureCount));
    for (int f = 0; f < fixtureCount; ++f)
        t.fixtureProfile_[static_cast<std::size_t>(f)] =
            rig.profileIndexFor(static_cast<std::size_t>(f));
    const std::size_t cols = t.attrs_.size();
    t.support_.assign(static_cast<std::size_t>(fixtureCount) * cols, 0);
    for (int f = 0; f < fixtureCount; ++f) {
        const auto& p = t.profiles_[static_cast<std::size_t>(
            t.fixtureProfile_[static_cast<std::size_t>(f)])];
        for (std::size_t c = 0; c < cols; ++c)
            t.support_[static_cast<std::size_t>(f) * cols + c] =
                p.supports(t.attrs_[c]) ? 1 : 0;
    }
    auto colOf = [&](AttributeId a) {
        for (std::size_t c = 0; c < cols; ++c)
            if (t.attrs_[c] == a) return static_cast<int>(c);
        return -1;
    };
    t.colDimmer_ = colOf(attr::Dimmer); t.colPan_ = colOf(attr::Pan);
    t.colTilt_ = colOf(attr::Tilt);     t.colR_ = colOf(attr::Red);
    t.colG_ = colOf(attr::Green);       t.colB_ = colOf(attr::Blue);
    t.colW_ = colOf(attr::White);       t.colA_ = colOf(attr::Amber);
    t.colUv_ = colOf(attr::Uv);         t.colStrobe_ = colOf(attr::Strobe);
    t.colZoom_ = colOf(attr::Zoom);     t.colWheel_ = colOf(attr::ColorWheel);
    t.rowScratch_.assign(cols, kNaN);
    res.ok = true;
    return res;
}

void Translator9::translate(std::span<const double> in, std::span<double> out,
                            TranslateStats9* stats) noexcept {
    TranslateStats9 local{};
    if (stats) *stats = TranslateStats9{};
    if (!valid()) return;
    const std::size_t cols = attrs_.size();
    const std::size_t cells = static_cast<std::size_t>(fixtureCount_) * cols;
    if (in.size() < cells || out.size() < cells) return;

    for (int f = 0; f < fixtureCount_; ++f) {
        const std::size_t base = static_cast<std::size_t>(f) * cols;
        for (std::size_t c = 0; c < cols; ++c) rowScratch_[c] = in[base + c];
        for (std::size_t c = 0; c < cols; ++c) {
            out[base + c] = kNaN;
            if (driven(rowScratch_[c])) ++local.drivenCells;
        }
        const FixtureProfile9& p = profiles_[static_cast<std::size_t>(
            fixtureProfile_[static_cast<std::size_t>(f)])];
        auto sup = [&](int col) {
            return col >= 0 && support_[base + static_cast<std::size_t>(col)] != 0;
        };
        auto get = [&](int col) {
            return col >= 0 ? rowScratch_[static_cast<std::size_t>(col)] : kNaN;
        };
        auto put = [&](int col, double v) {
            if (col >= 0) out[base + static_cast<std::size_t>(col)] = clamp01(v);
        };
        auto gamma = [](double v, double g) {
            return g == 1.0 ? v : std::pow(clamp01(v), g);
        };

        const double dim = get(colDimmer_);
        const bool dimDriven = driven(dim);
        const double dimV = dimDriven ? clamp01(dim) : 0.0;
        const double r = get(colR_), g = get(colG_), b = get(colB_);
        const double w = get(colW_), a = get(colA_), uv = get(colUv_);
        const bool rgbDriven = driven(r) || driven(g) || driven(b);
        const bool anyColorDriven = rgbDriven || driven(w) || driven(a) || driven(uv);
        auto dropIfDriven = [&](double v) { if (driven(v)) ++local.droppedCells; };

        // ---- colour + dimmer, per mix type
        switch (p.colorMix) {
            case ColorMix9::None:
            case ColorMix9::FixedWhite: {
                dropIfDriven(r); dropIfDriven(g); dropIfDriven(b);
                dropIfDriven(w); dropIfDriven(a); dropIfDriven(uv);
                if (dimDriven) {
                    if (p.hasDimmer && sup(colDimmer_))
                        put(colDimmer_, gamma(dimV, p.dimmerGamma));
                    else ++local.droppedCells;
                }
                break;
            }
            case ColorMix9::Rgb:
            case ColorMix9::Rgbw: {
                double cr = driven(r) ? clamp01(r) : kNaN;
                double cg = driven(g) ? clamp01(g) : kNaN;
                double cb = driven(b) ? clamp01(b) : kNaN;
                double cw = driven(w) ? clamp01(w) : kNaN;
                if (p.colorMix == ColorMix9::Rgb) dropIfDriven(w), cw = kNaN;
                if (driven(a) && clamp01(a) > 0) { // amber folds into red+green
                    const double av = clamp01(a);
                    cr = clamp01((driven(cr) ? cr : 0.0) + av);
                    cg = clamp01((driven(cg) ? cg : 0.0) + 0.5 * av);
                    ++local.convertedCells;
                }
                dropIfDriven(uv);
                if (dimDriven && p.hasDimmer) {
                    if (sup(colDimmer_)) put(colDimmer_, gamma(dimV, p.dimmerGamma));
                    else ++local.droppedCells;
                } else if (dimDriven) { // virtual dimmer
                    if (driven(cr) || driven(cg) || driven(cb) || driven(cw)) {
                        for (double* ch : {&cr, &cg, &cb, &cw})
                            if (driven(*ch)) { *ch *= dimV; ++local.virtualDimmerCells; }
                    } else { // intensity-only effect: synthesise white
                        cr = cg = cb = dimV;
                        if (p.colorMix == ColorMix9::Rgbw) cw = dimV;
                        ++local.convertedCells;
                    }
                }
                auto putColor = [&](int col, double v) {
                    if (!driven(v)) return;
                    if (sup(col)) put(col, gamma(v, p.colorGamma));
                    else ++local.droppedCells;
                };
                putColor(colR_, cr); putColor(colG_, cg);
                putColor(colB_, cb); putColor(colW_, cw);
                break;
            }
            case ColorMix9::Cmy: {
                dropIfDriven(w); dropIfDriven(a); dropIfDriven(uv);
                double cC = kNaN, cM = kNaN, cY = kNaN;
                if (rgbDriven) { // missing channel = 0 of that primary
                    cC = 1.0 - (driven(r) ? clamp01(r) : 0.0);
                    cM = 1.0 - (driven(g) ? clamp01(g) : 0.0);
                    cY = 1.0 - (driven(b) ? clamp01(b) : 0.0);
                    local.convertedCells += 3;
                }
                if (dimDriven && p.hasDimmer) {
                    if (sup(colDimmer_)) put(colDimmer_, gamma(dimV, p.dimmerGamma));
                    else ++local.droppedCells;
                } else if (dimDriven) { // virtual: mix toward white
                    if (!rgbDriven) { cC = cM = cY = 1.0 - dimV; ++local.convertedCells; }
                    else {
                        cC = 1.0 - (1.0 - cC) * dimV;
                        cM = 1.0 - (1.0 - cM) * dimV;
                        cY = 1.0 - (1.0 - cY) * dimV;
                        local.virtualDimmerCells += 3;
                    }
                }
                auto putCmy = [&](int col, double v) {
                    if (!driven(v)) return;
                    if (sup(col)) put(col, v);
                    else ++local.droppedCells;
                };
                putCmy(colR_, cC); putCmy(colG_, cM); putCmy(colB_, cY);
                break;
            }
            case ColorMix9::Wheel: {
                dropIfDriven(w); dropIfDriven(a); dropIfDriven(uv);
                if (rgbDriven && !p.wheel.empty()) {
                    const double tr = driven(r) ? clamp01(r) : 0.0;
                    const double tg = driven(g) ? clamp01(g) : 0.0;
                    const double tb = driven(b) ? clamp01(b) : 0.0;
                    std::size_t best = 0;
                    double bestD = 1e18;
                    for (std::size_t i = 0; i < p.wheel.size(); ++i) {
                        const auto& s = p.wheel[i];
                        const double d = (s.r - tr) * (s.r - tr) +
                                         (s.g - tg) * (s.g - tg) +
                                         (s.b - tb) * (s.b - tb);
                        if (d < bestD) { bestD = d; best = i; }
                    }
                    if (sup(colWheel_)) {
                        put(colWheel_, (static_cast<double>(best) + 0.5) /
                                           static_cast<double>(p.wheel.size()));
                        ++local.wheelSnaps;
                        ++local.convertedCells;
                    } else {
                        ++local.droppedCells;
                    }
                }
                if (dimDriven) {
                    if (p.hasDimmer && sup(colDimmer_))
                        put(colDimmer_, gamma(dimV, p.dimmerGamma));
                    else ++local.droppedCells; // wheel cannot be virtual-dimmed
                }
                break;
            }
        }
        (void)anyColorDriven;

        // ---- remaining columns: copy with physical clamps
        for (std::size_t c = 0; c < cols; ++c) {
            const int col = static_cast<int>(c);
            if (col == colDimmer_ || col == colR_ || col == colG_ ||
                col == colB_ || col == colW_ || col == colA_ || col == colUv_)
                continue;
            if (col == colWheel_ && p.colorMix == ColorMix9::Wheel) continue;
            const double v = rowScratch_[c];
            if (!driven(v)) continue;
            if (!support_[base + c]) { ++local.droppedCells; continue; }
            double outV = clamp01(v);
            if (col == colPan_ || col == colTilt_) {
                const bool isPan = col == colPan_;
                if (isPan ? p.invertPan : p.invertTilt) outV = 1.0 - outV;
                const double usable = isPan ? p.panUsable : p.tiltUsable;
                const double mapped = 0.5 + (outV - 0.5) * usable;
                if (mapped != outV) ++local.clampedCells;
                outV = mapped;
            } else if (col == colStrobe_) {
                const double hz = outV * kCanonicalStrobeHz;
                if (hz > p.maxStrobeHz) {
                    outV = p.maxStrobeHz / kCanonicalStrobeHz;
                    ++local.clampedCells;
                }
            } else if (col == colZoom_) {
                const double deg = kCanonicalZoomMinDeg +
                    outV * (kCanonicalZoomMaxDeg - kCanonicalZoomMinDeg);
                const double clampedDeg = std::clamp(deg, p.zoomMinDeg, p.zoomMaxDeg);
                if (clampedDeg != deg) {
                    outV = (clampedDeg - kCanonicalZoomMinDeg) /
                           (kCanonicalZoomMaxDeg - kCanonicalZoomMinDeg);
                    ++local.clampedCells;
                }
            }
            out[base + c] = clamp01(outV);
        }
    }
    if (stats) *stats = local;
}

double Translator9::powerEstimate(std::span<const double> frame) const noexcept {
    if (!valid()) return 0.0;
    const std::size_t cols = attrs_.size();
    if (frame.size() < static_cast<std::size_t>(fixtureCount_) * cols) return 0.0;
    double total = 0.0;
    for (int f = 0; f < fixtureCount_; ++f) {
        const std::size_t base = static_cast<std::size_t>(f) * cols;
        const FixtureProfile9& p = profiles_[static_cast<std::size_t>(
            fixtureProfile_[static_cast<std::size_t>(f)])];
        double intensity = 0.0;
        auto cell = [&](int col) {
            return col >= 0 ? frame[base + static_cast<std::size_t>(col)] : kNaN;
        };
        if (driven(cell(colDimmer_))) {
            intensity = clamp01(cell(colDimmer_));
            // A physical dimmer gates colour draw too; approximate with the
            // brighter of dimmer and colour only for virtual fixtures.
            if (!p.hasDimmer)
                for (int col : {colR_, colG_, colB_, colW_})
                    if (driven(cell(col)))
                        intensity = std::max(intensity, clamp01(cell(col)));
        } else {
            for (int col : {colR_, colG_, colB_, colW_})
                if (driven(cell(col)))
                    intensity = std::max(intensity, clamp01(cell(col)));
            if (p.colorMix == ColorMix9::Cmy && driven(cell(colR_)))
                intensity = std::max(intensity, 1.0 - clamp01(cell(colR_)));
        }
        total += p.idlePowerW + (p.powerW - p.idlePowerW) * intensity;
    }
    return total;
}

// ------------------------------------------------------------------- bake
std::span<const double> BakedShow9::frame(int i) const noexcept {
    if (i < 0 || i >= frameCount) return {};
    return std::span<const double>(frames).subspan(
        static_cast<std::size_t>(i) * cells(), cells());
}
double BakedShow9::at(int fr, int fixture, int attrCol) const noexcept {
    if (fr < 0 || fr >= frameCount || fixture < 0 || fixture >= fixtureCount ||
        attrCol < 0 || static_cast<std::size_t>(attrCol) >= attributes.size())
        return kNaN;
    return frames[(static_cast<std::size_t>(fr) * cells()) +
                  static_cast<std::size_t>(fixture) * attributes.size() +
                  static_cast<std::size_t>(attrCol)];
}
int BakedShow9::attrColumn(AttributeId a) const noexcept {
    for (std::size_t c = 0; c < attributes.size(); ++c)
        if (attributes[c] == a) return static_cast<int>(c);
    return -1;
}
std::uint64_t hashFrames(std::span<const double> frames) noexcept {
    // FNV-1a over cells quantised to 1e-6; NaN gets a fixed sentinel so
    // "not driven" hashes distinctly from 0.
    std::uint64_t h = 1469598103934665603ull;
    auto mix = [&](std::uint64_t v) {
        for (int i = 0; i < 8; ++i) {
            h ^= (v >> (i * 8)) & 0xffu;
            h *= 1099511628211ull;
        }
    };
    for (double v : frames) {
        if (std::isnan(v)) mix(0x7ff8deadbeef0001ull);
        else mix(static_cast<std::uint64_t>(
            static_cast<std::int64_t>(std::llround(clamp01(v) * 1e6))));
    }
    return h;
}
BakedShow9 makeBake(int fixtureCount, std::vector<AttributeId> attributes,
                    double fps, std::vector<double> frames) {
    BakedShow9 b;
    b.fixtureCount = fixtureCount;
    b.attributes = std::move(attributes);
    b.fps = fps;
    const std::size_t cells = b.cells();
    b.frameCount = cells ? static_cast<int>(frames.size() / cells) : 0;
    frames.resize(static_cast<std::size_t>(b.frameCount) * cells);
    b.frames = std::move(frames);
    b.hash = hashFrames(b.frames);
    return b;
}
BakeResult9 bakeShow(const fx8::Show8& show, const fx8::CookContext8& ctx,
                     const BakeConfig9& cfg, ContributionFn9 provider) {
    BakeResult9 res;
    if (cfg.fps <= 0 || cfg.fps > 240)
        addIssue(res.issues, true, "bake fps must be in (0,240]");
    if (cfg.durationSec <= 0)
        addIssue(res.issues, true, "bake duration must be > 0");
    if (cfg.bpm <= 0) addIssue(res.issues, true, "bake bpm must be > 0");
    const int frameCount = static_cast<int>(std::llround(cfg.durationSec * cfg.fps));
    const std::size_t cells = static_cast<std::size_t>(std::max(0, ctx.fixtureCount)) *
                              ctx.attributes.size();
    if (frameCount > 0 && cells > 0 &&
        static_cast<std::size_t>(frameCount) > kMaxBakeCells / cells)
        addIssue(res.issues, true, "bake exceeds the frame-cell cap");
    if (!cfg.base.empty() && cfg.base.size() != cells)
        addIssue(res.issues, true, "bake base frame size != fixtures x attributes");
    auto cooked = fx8::cook(show, ctx);
    for (auto& i : cooked.issues) res.issues.push_back(i);
    if (!cooked.ok) addIssue(res.issues, true, "fx8 cook failed for bake");
    if (fx2::hasErrors(res.issues)) return res;

    fx8::CookedShow8& c = cooked.cooked;
    if (cfg.goAllAtStart)
        for (std::size_t i = 0; i < c.instanceCount(); ++i) c.go(i);
    std::vector<BakeCommand9> commands = cfg.commands;
    std::stable_sort(commands.begin(), commands.end(),
                     [](const BakeCommand9& x, const BakeCommand9& y) {
                         return x.atSec < y.atSec;
                     });
    std::size_t nextCmd = 0;

    BakedShow9& b = res.baked;
    b.fixtureCount = ctx.fixtureCount;
    b.attributes = ctx.attributes;
    b.fps = cfg.fps;
    b.frameCount = frameCount;
    b.frames.assign(static_cast<std::size_t>(frameCount) * cells, 0.0);
    b.stats.reserve(static_cast<std::size_t>(frameCount));

    std::vector<double> base = cfg.base.empty() ? std::vector<double>(cells, 0.0)
                                                : cfg.base;
    std::vector<double> contrib(c.instanceCount() * cells, kNaN);
    const double dt = 1.0 / cfg.fps;
    for (int fr = 0; fr < frameCount; ++fr) {
        const double t = fr * dt;
        while (nextCmd < commands.size() && commands[nextCmd].atSec <= t) {
            const auto& cmd = commands[nextCmd++];
            if (cmd.kind == fx8::CommandKind::ReleaseAll) c.releaseAll();
            else if (cmd.instance >= 0)
                c.command(cmd.kind, static_cast<std::size_t>(cmd.instance));
        }
        std::fill(contrib.begin(), contrib.end(), kNaN);
        if (provider) provider(fr, t, std::span<double>(contrib));
        fx8::EvalInput8 in;
        in.dtSec = dt;
        in.bpm = cfg.bpm;
        in.beatPosition = t * cfg.bpm / 60.0;
        std::span<double> out(b.frames.data() + static_cast<std::size_t>(fr) * cells,
                              cells);
        c.evaluate(base, contrib, out, in);
        b.stats.push_back(c.stats());
    }
    b.hash = hashFrames(b.frames);
    res.ok = true;
    return res;
}

BakeDiff9 compareBakes(const BakedShow9& a, const BakedShow9& b, double tolerance) {
    BakeDiff9 d;
    d.tolerance = tolerance;
    if (a.fixtureCount != b.fixtureCount || a.attributes != b.attributes ||
        a.frameCount != b.frameCount)
        return d;
    d.comparable = true;
    d.identical = a.hash == b.hash;
    const std::size_t cols = a.attributes.size();
    std::vector<double> perCol(cols, 0.0);
    double sum = 0.0;
    d.totalCells = static_cast<long long>(a.frames.size());
    for (std::size_t i = 0; i < a.frames.size(); ++i) {
        const double va = a.frames[i], vb = b.frames[i];
        double delta;
        if (std::isnan(va) && std::isnan(vb)) delta = 0.0;
        else if (std::isnan(va) || std::isnan(vb)) delta = 1.0;
        else delta = std::abs(va - vb);
        if (delta > tolerance) {
            ++d.diffCells;
            if (d.firstDiffFrame < 0 && a.cells() > 0)
                d.firstDiffFrame = static_cast<int>(i / a.cells());
        }
        d.maxDelta = std::max(d.maxDelta, delta);
        sum += delta;
        if (cols) perCol[i % cols] = std::max(perCol[i % cols], delta);
    }
    d.meanDelta = d.totalCells ? sum / static_cast<double>(d.totalCells) : 0.0;
    for (std::size_t c = 0; c < cols; ++c)
        d.perAttrMax.push_back({a.attributes[c], perCol[c]});
    std::sort(d.perAttrMax.begin(), d.perAttrMax.end(),
              [](const auto& x, const auto& y) { return x.first < y.first; });
    d.passed = d.maxDelta <= tolerance;
    return d;
}

BakeStats9 bakeStats(const BakedShow9& baked) {
    BakeStats9 s;
    const std::size_t cols = baked.attributes.size();
    const int dimCol = baked.attrColumn(attr::Dimmer);
    s.perAttr.assign(cols, {});
    std::vector<double> attrSum(cols, 0.0);
    std::vector<long long> attrDriven(cols, 0);
    for (std::size_t c = 0; c < cols; ++c) {
        s.perAttr[c].attribute = baked.attributes[c];
        s.perAttr[c].min = 1.0;
    }
    s.perFixture.assign(static_cast<std::size_t>(std::max(0, baked.fixtureCount)), {});
    for (int f = 0; f < baked.fixtureCount; ++f)
        s.perFixture[static_cast<std::size_t>(f)].fixture = f;
    std::vector<double> fixDimSum(s.perFixture.size(), 0.0);
    std::vector<double> fixActivity(s.perFixture.size(), 0.0);
    double overallSum = 0.0;
    long long overallDriven = 0;
    double busiestMean = -1, quietestMean = 2;
    for (int fr = 0; fr < baked.frameCount; ++fr) {
        double frameDimSum = 0.0;
        int frameDimCount = 0;
        for (int f = 0; f < baked.fixtureCount; ++f) {
            for (std::size_t c = 0; c < cols; ++c) {
                const double v = baked.at(fr, f, static_cast<int>(c));
                if (!driven(v)) continue;
                auto& as = s.perAttr[c];
                as.min = std::min(as.min, v);
                as.max = std::max(as.max, v);
                attrSum[c] += v;
                ++attrDriven[c];
                overallSum += v;
                ++overallDriven;
                s.peakOverall = std::max(s.peakOverall, v);
                if (fr > 0) {
                    const double prev = baked.at(fr - 1, f, static_cast<int>(c));
                    if (driven(prev))
                        fixActivity[static_cast<std::size_t>(f)] += std::abs(v - prev);
                }
            }
            if (dimCol >= 0) {
                const double dv = baked.at(fr, f, dimCol);
                const double d = driven(dv) ? dv : 0.0;
                auto& fs = s.perFixture[static_cast<std::size_t>(f)];
                fs.peakDimmer = std::max(fs.peakDimmer, d);
                fixDimSum[static_cast<std::size_t>(f)] += d;
                frameDimSum += d;
                ++frameDimCount;
            }
        }
        const double mean = frameDimCount
            ? frameDimSum / frameDimCount : 0.0;
        if (mean > busiestMean) { busiestMean = mean; s.busiestFrame = fr; }
        if (mean < quietestMean) { quietestMean = mean; s.quietestFrame = fr; }
    }
    const double totalPerCol = static_cast<double>(baked.frameCount) *
                               std::max(0, baked.fixtureCount);
    for (std::size_t c = 0; c < cols; ++c) {
        auto& as = s.perAttr[c];
        if (attrDriven[c] == 0) as.min = 0.0;
        as.mean = attrDriven[c] ? attrSum[c] / static_cast<double>(attrDriven[c]) : 0.0;
        as.drivenFraction = totalPerCol > 0
            ? static_cast<double>(attrDriven[c]) / totalPerCol : 0.0;
    }
    for (std::size_t f = 0; f < s.perFixture.size(); ++f) {
        auto& fs = s.perFixture[f];
        fs.meanDimmer = baked.frameCount
            ? fixDimSum[f] / baked.frameCount : 0.0;
        const double denom = static_cast<double>(std::max(1, baked.frameCount - 1)) *
                             static_cast<double>(std::max<std::size_t>(1, cols));
        fs.activity = fixActivity[f] / denom;
    }
    s.meanOverall = overallDriven
        ? overallSum / static_cast<double>(overallDriven) : 0.0;
    return s;
}
std::vector<int> sampleBakeFrames(const BakedShow9& baked, int maxFrames) {
    std::vector<int> out;
    if (baked.frameCount <= 0 || maxFrames <= 0) return out;
    if (maxFrames == 1 || baked.frameCount == 1) return {0};
    const int n = std::min(maxFrames, baked.frameCount);
    for (int i = 0; i < n; ++i) {
        const int fr = static_cast<int>(std::llround(
            static_cast<double>(i) * (baked.frameCount - 1) / (n - 1)));
        if (out.empty() || out.back() != fr) out.push_back(fr);
    }
    return out;
}

// ------------------------------------------------------------------ audit
std::vector<std::pair<std::string, AuditConfig9>> factoryAuditProfiles() {
    std::vector<std::pair<std::string, AuditConfig9>> out;
    {
        AuditConfig9 c;
        c.maxFlashesPerSec = 3; c.maxStrobeFixtures = 4;
        c.maxSlewPerSec = 1.5; c.maxBlackoutSec = 20; c.maxFullOnSec = 120;
        out.push_back({"Theatre Safe", c});
    }
    {
        AuditConfig9 c;
        c.maxFlashesPerSec = 3; c.maxStrobeFixtures = 32;
        c.maxSlewPerSec = 4; c.maxBlackoutSec = 8; c.maxFullOnSec = 60;
        out.push_back({"Club", c});
    }
    {
        AuditConfig9 c; // camera-friendly: gentler slew, no long full-on
        c.maxFlashesPerSec = 3; c.maxStrobeFixtures = 8;
        c.maxSlewPerSec = 1.0; c.maxBlackoutSec = 10; c.maxFullOnSec = 45;
        c.maxMeanDimmer = 0.85;
        out.push_back({"Broadcast", c});
    }
    {
        AuditConfig9 c; // photosensitivity-strict
        c.maxFlashesPerSec = 2; c.maxStrobeFixtures = 2;
        c.flashThreshold = 0.4; c.maxSlewPerSec = 1.0;
        c.maxBlackoutSec = 15; c.maxFullOnSec = 90;
        out.push_back({"Strict", c});
    }
    return out;
}
bool auditProfileByName(std::string_view name, AuditConfig9& out) {
    for (const auto& [n, c] : factoryAuditProfiles())
        if (containsCi(n, name) || containsCi(name, n)) { out = c; return true; }
    return false;
}

AuditReport9 auditBake(const BakedShow9& baked, const AuditConfig9& cfg,
                       const Translator9* translator) {
    AuditReport9 rep;
    auto addFinding = [&](Severity9 sev, std::string code, double atSec,
                          int fixture, AttributeId attribute, double value,
                          double limit, std::string message) {
        if (sev == Severity9::Info) ++rep.infoCount;
        else if (sev == Severity9::Warn) ++rep.warnCount;
        else ++rep.failCount;
        if (static_cast<int>(rep.findings.size()) < std::max(0, cfg.maxFindings))
            rep.findings.push_back(Finding9{sev, std::move(code), atSec, fixture,
                                            attribute, value, limit,
                                            std::move(message)});
        else rep.truncated = true;
    };
    if (baked.frameCount <= 0 || baked.fixtureCount <= 0 || baked.fps <= 0) {
        addFinding(Severity9::Fail, "empty-bake", 0, -1, attr::Dimmer, 0, 0,
                   "bake is empty; nothing to audit");
        return rep;
    }
    const int dimCol = baked.attrColumn(attr::Dimmer);
    const int strobeCol = baked.attrColumn(attr::Strobe);
    const int panCol = baked.attrColumn(attr::Pan);
    const int tiltCol = baked.attrColumn(attr::Tilt);
    const double dt = 1.0 / baked.fps;
    const int fixtures = baked.fixtureCount;

    std::vector<std::vector<double>> flashTimes(static_cast<std::size_t>(fixtures));
    std::vector<char> prevAbove(static_cast<std::size_t>(fixtures), 0);
    std::vector<char> flashReported(static_cast<std::size_t>(fixtures), 0);
    std::vector<char> slewReported(static_cast<std::size_t>(fixtures), 0);
    std::vector<double> peakDim(static_cast<std::size_t>(fixtures), 0.0);
    std::vector<double> minDim(static_cast<std::size_t>(fixtures), 1.0);
    double dimSum = 0.0;
    long long dimCount = 0;
    double blackoutRun = 0, fullOnRun = 0;
    bool strobeReported = false, powerReported = false;
    bool blackoutReported = false, fullOnReported = false;
    double powerSum = 0.0;

    const std::size_t cols = baked.attributes.size();
    const std::size_t cells = baked.cells();
    for (int fr = 0; fr < baked.frameCount; ++fr) {
        const double t = fr * dt;
        const double* framePtr = baked.frames.data() +
                                 static_cast<std::size_t>(fr) * cells;
        const double* prevPtr = fr > 0 ? framePtr - cells : framePtr;
        int strobeOn = 0, dark = 0, full = 0;
        for (int f = 0; f < fixtures; ++f) {
            const double* row = framePtr + static_cast<std::size_t>(f) * cols;
            const double* prevRow = prevPtr + static_cast<std::size_t>(f) * cols;
            const double dv = dimCol >= 0 ? row[dimCol] : kNaN;
            const double d = driven(dv) ? clamp01(dv) : 0.0;
            peakDim[static_cast<std::size_t>(f)] =
                std::max(peakDim[static_cast<std::size_t>(f)], d);
            minDim[static_cast<std::size_t>(f)] =
                std::min(minDim[static_cast<std::size_t>(f)], d);
            dimSum += d; ++dimCount;
            if (d <= cfg.blackoutThreshold) ++dark;
            if (d >= cfg.fullOnThreshold) ++full;

            // flash rate: rising crossings in a rolling 1 s window
            const bool above = d >= cfg.flashThreshold;
            if (above && !prevAbove[static_cast<std::size_t>(f)]) {
                auto& times = flashTimes[static_cast<std::size_t>(f)];
                times.push_back(t);
                int inWindow = 0;
                for (auto it = times.rbegin(); it != times.rend() && *it > t - 1.0;
                     ++it)
                    ++inWindow;
                if (inWindow > rep.maxFlashesObserved) {
                    rep.maxFlashesObserved = inWindow;
                    rep.worstFlashFixture = f;
                }
                if (cfg.maxFlashesPerSec >= 0 &&
                    inWindow > cfg.maxFlashesPerSec) {
                    ++rep.flashViolations;
                    if (!flashReported[static_cast<std::size_t>(f)]) {
                        flashReported[static_cast<std::size_t>(f)] = 1;
                        addFinding(Severity9::Fail, "flash-rate", t, f,
                                   attr::Dimmer, inWindow, cfg.maxFlashesPerSec,
                                   "fixture flashes faster than the limit");
                    }
                }
            }
            prevAbove[static_cast<std::size_t>(f)] = above ? 1 : 0;

            if (strobeCol >= 0) {
                const double sv = row[strobeCol];
                if (driven(sv) && sv > cfg.strobeAttrThreshold) ++strobeOn;
            }
            if (fr > 0 && cfg.maxSlewPerSec >= 0) {
                for (int col : {panCol, tiltCol}) {
                    if (col < 0) continue;
                    const double cur = row[col];
                    const double prev = prevRow[col];
                    if (!driven(cur) || !driven(prev)) continue;
                    const double slew = std::abs(cur - prev) * baked.fps;
                    rep.maxSlewObserved = std::max(rep.maxSlewObserved, slew);
                    if (slew > cfg.maxSlewPerSec &&
                        !slewReported[static_cast<std::size_t>(f)]) {
                        slewReported[static_cast<std::size_t>(f)] = 1;
                        addFinding(Severity9::Warn, "slew", t, f,
                                   baked.attributes[static_cast<std::size_t>(col)],
                                   slew, cfg.maxSlewPerSec,
                                   "pan/tilt slew above the limit");
                    }
                }
            } else if (fr > 0) {
                for (int col : {panCol, tiltCol}) {
                    if (col < 0) continue;
                    const double cur = row[col];
                    const double prev = prevRow[col];
                    if (driven(cur) && driven(prev))
                        rep.maxSlewObserved = std::max(
                            rep.maxSlewObserved, std::abs(cur - prev) * baked.fps);
                }
            }
        }
        rep.maxStrobeFixturesObserved =
            std::max(rep.maxStrobeFixturesObserved, strobeOn);
        if (cfg.maxStrobeFixtures >= 0 && strobeOn > cfg.maxStrobeFixtures &&
            !strobeReported) {
            strobeReported = true;
            addFinding(Severity9::Fail, "strobe-fixtures", t, -1, attr::Strobe,
                       strobeOn, cfg.maxStrobeFixtures,
                       "too many fixtures strobing simultaneously");
        }
        if (translator && translator->valid()) {
            const double watts = translator->powerEstimate(baked.frame(fr));
            rep.peakPowerW = std::max(rep.peakPowerW, watts);
            powerSum += watts;
            if (cfg.maxPowerW >= 0 && watts > cfg.maxPowerW && !powerReported) {
                powerReported = true;
                addFinding(Severity9::Fail, "power", t, -1, attr::Dimmer, watts,
                           cfg.maxPowerW, "estimated power above the limit");
            }
        }
        blackoutRun = (dark == fixtures) ? blackoutRun + dt : 0.0;
        rep.longestBlackoutSec = std::max(rep.longestBlackoutSec, blackoutRun);
        if (cfg.maxBlackoutSec >= 0 && blackoutRun > cfg.maxBlackoutSec &&
            !blackoutReported) {
            blackoutReported = true;
            addFinding(Severity9::Warn, "blackout", t, -1, attr::Dimmer,
                       blackoutRun, cfg.maxBlackoutSec,
                       "sustained blackout longer than the limit");
        }
        fullOnRun = (fixtures > 0 &&
                     static_cast<double>(full) / fixtures >= 0.95)
                        ? fullOnRun + dt : 0.0;
        rep.longestFullOnSec = std::max(rep.longestFullOnSec, fullOnRun);
        if (cfg.maxFullOnSec >= 0 && fullOnRun > cfg.maxFullOnSec &&
            !fullOnReported) {
            fullOnReported = true;
            addFinding(Severity9::Warn, "full-on", t, -1, attr::Dimmer, fullOnRun,
                       cfg.maxFullOnSec, "sustained full-on longer than the limit");
        }
    }
    rep.meanDimmer = dimCount ? dimSum / static_cast<double>(dimCount) : 0.0;
    if (translator && translator->valid() && baked.frameCount > 0)
        rep.meanPowerW = powerSum / baked.frameCount;
    if (cfg.maxPowerW >= 0 && !(translator && translator->valid()))
        addFinding(Severity9::Warn, "power-not-evaluated", 0, -1, attr::Dimmer,
                   0, cfg.maxPowerW,
                   "power limit set but no rig translator supplied");
    if (cfg.maxMeanDimmer >= 0 && rep.meanDimmer > cfg.maxMeanDimmer)
        addFinding(Severity9::Warn, "mean-dimmer", 0, -1, attr::Dimmer,
                   rep.meanDimmer, cfg.maxMeanDimmer,
                   "mean dimmer above the limit");
    if (dimCol >= 0) {
        for (int f = 0; f < fixtures; ++f) {
            if (peakDim[static_cast<std::size_t>(f)] <= cfg.blackoutThreshold) {
                rep.deadFixtures.push_back(f);
                if (cfg.deadFixtureWarn)
                    addFinding(Severity9::Warn, "dead-fixture", 0, f, attr::Dimmer,
                               peakDim[static_cast<std::size_t>(f)],
                               cfg.blackoutThreshold,
                               "fixture never lights in the bake");
            } else if (minDim[static_cast<std::size_t>(f)] >= 0.9) {
                rep.alwaysOnFixtures.push_back(f);
                if (cfg.alwaysOnWarn)
                    addFinding(Severity9::Warn, "always-on", 0, f, attr::Dimmer,
                               minDim[static_cast<std::size_t>(f)], 0.9,
                               "fixture never drops below 90% in the bake");
            }
        }
    }
    std::stable_sort(rep.findings.begin(), rep.findings.end(),
                     [](const Finding9& x, const Finding9& y) {
                         if (x.severity != y.severity)
                             return static_cast<int>(x.severity) >
                                    static_cast<int>(y.severity);
                         return x.atSec < y.atSec;
                     });
    return rep;
}
std::string AuditReport9::summary() const {
    std::ostringstream o;
    o << (passed() ? "PASS" : "FAIL") << ": " << failCount << " fail, "
      << warnCount << " warn, " << infoCount << " info; max flashes "
      << maxFlashesObserved << "/s";
    if (worstFlashFixture >= 0) o << " (fixture " << worstFlashFixture << ")";
    o << ", peak power " << fmt(peakPowerW) << " W, longest blackout "
      << fmt(longestBlackoutSec) << " s, dead fixtures "
      << deadFixtures.size();
    if (truncated) o << " (findings truncated)";
    return o.str();
}

// --------------------------------------------------------------- cue stack
std::vector<Issue> Cue9::validate() const {
    std::vector<Issue> v;
    if (!std::isfinite(number) || number < 0)
        addIssue(v, true, "cue number must be finite and >= 0");
    if (fadeSec < 0 || delaySec < 0 || followSec < 0)
        addIssue(v, true, "cue '" + name + "' has a negative time");
    if (trigger != CueTrigger9::Manual && followSec < 0)
        addIssue(v, true, "cue '" + name + "' follow/hang time is negative");
    for (const auto& a : actions) {
        if (a.instance < 0)
            addIssue(v, true, "cue '" + name + "' action has no instance");
        if (a.delaySec < 0)
            addIssue(v, true, "cue '" + name + "' action delay is negative");
        if (a.level > 1.0)
            addIssue(v, false, "cue '" + name + "' action level above 1 (clamped)");
    }
    if (actions.empty())
        addIssue(v, false, "cue '" + name + "' has no actions");
    return v;
}
int CueList9::insert(Cue9 cue) {
    if (cues.size() >= kMaxCues) return -1;
    if (indexOfNumber(cue.number) >= 0) return -1;
    auto it = std::lower_bound(cues.begin(), cues.end(), cue.number,
                               [](const Cue9& c, double n) { return c.number < n; });
    const int idx = static_cast<int>(it - cues.begin());
    cues.insert(it, std::move(cue));
    return idx;
}
bool CueList9::remove(std::size_t index) {
    if (index >= cues.size()) return false;
    cues.erase(cues.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}
bool CueList9::removeByNumber(double number) {
    const int i = indexOfNumber(number);
    return i >= 0 && remove(static_cast<std::size_t>(i));
}
int CueList9::duplicate(std::size_t index, double newNumber) {
    if (index >= cues.size()) return -1;
    Cue9 copy = cues[index];
    copy.number = newNumber;
    return insert(std::move(copy));
}
std::size_t CueList9::renumber(double start, double step) {
    if (step <= 0) return 0;
    for (std::size_t i = 0; i < cues.size(); ++i)
        cues[i].number = start + step * static_cast<double>(i);
    return cues.size();
}
Cue9* CueList9::at(std::size_t index) noexcept {
    return index < cues.size() ? &cues[index] : nullptr;
}
const Cue9* CueList9::at(std::size_t index) const noexcept {
    return index < cues.size() ? &cues[index] : nullptr;
}
int CueList9::indexOfNumber(double number) const noexcept {
    for (std::size_t i = 0; i < cues.size(); ++i)
        if (std::abs(cues[i].number - number) < 1e-9)
            return static_cast<int>(i);
    return -1;
}
std::vector<std::size_t> CueList9::search(std::string_view query) const {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < cues.size(); ++i)
        if (containsCi(cues[i].name, query) || containsCi(cues[i].notes, query))
            out.push_back(i);
    return out;
}
std::vector<Issue> CueList9::validate() const {
    std::vector<Issue> v;
    std::set<double> numbers;
    for (const auto& c : cues) {
        for (auto& i : c.validate()) v.push_back(i);
        if (!numbers.insert(c.number).second)
            addIssue(v, true, "duplicate cue number " + fmt(c.number));
    }
    for (std::size_t i = 1; i < cues.size(); ++i)
        if (cues[i].number <= cues[i - 1].number)
            addIssue(v, true, "cue list is not sorted by number");
    if (!cues.empty() && cues[0].trigger != CueTrigger9::Manual)
        addIssue(v, false, "first cue has a follow/hang trigger (nothing to follow)");
    return v;
}
CueList9 factoryCueList() {
    CueList9 list;
    list.name = "Opening Night";
    auto action = [](int inst, const char* name, fx8::CommandKind cmd,
                     double level = -1, double delay = 0) {
        CueAction9 a;
        a.instance = inst; a.instanceName = name; a.command = cmd;
        a.level = level; a.delaySec = delay;
        return a;
    };
    Cue9 c1; c1.number = 1; c1.name = "Preset"; c1.fadeSec = 5; c1.block = true;
    c1.actions = {action(0, "Base Wash", fx8::CommandKind::Go, 0.6)};
    Cue9 c2; c2.number = 2; c2.name = "Walk-in"; c2.fadeSec = 8;
    c2.actions = {action(0, "Base Wash", fx8::CommandKind::Go, 1.0),
                  action(1, "Movement", fx8::CommandKind::Go, -1, 2.0)};
    Cue9 c3; c3.number = 2.5; c3.name = "Colour build"; c3.fadeSec = 4;
    c3.trigger = CueTrigger9::Follow; c3.followSec = 1.0; c3.mib = true;
    c3.actions = {action(2, "Colour Chase", fx8::CommandKind::Go)};
    Cue9 c4; c4.number = 3; c4.name = "Blackout"; c4.fadeSec = 0.5; c4.block = true;
    c4.actions = {action(0, "Base Wash", fx8::CommandKind::Release),
                  action(1, "Movement", fx8::CommandKind::Stomp),
                  action(2, "Colour Chase", fx8::CommandKind::Release)};
    list.insert(c1); list.insert(c2); list.insert(c3); list.insert(c4);
    return list;
}
TrackedState9 trackedStateAt(const CueList9& list, std::size_t index) {
    TrackedState9 st;
    if (index >= list.cues.size()) return st;
    for (std::size_t i = 0; i <= index; ++i) {
        const Cue9& cue = list.cues[i];
        if (cue.block) { st.levels.clear(); st.running.clear(); }
        for (const auto& a : cue.actions) {
            switch (a.command) {
                case fx8::CommandKind::Go:
                case fx8::CommandKind::Restart:
                case fx8::CommandKind::Resume:
                    st.running[a.instance] = true;
                    st.levels[a.instance] = a.level >= 0 ? clamp01(a.level) : 1.0;
                    break;
                case fx8::CommandKind::Release:
                case fx8::CommandKind::Stomp:
                    st.running[a.instance] = false;
                    st.levels[a.instance] = 0.0;
                    break;
                case fx8::CommandKind::Toggle: {
                    const bool now = !st.running[a.instance];
                    st.running[a.instance] = now;
                    st.levels[a.instance] = now
                        ? (a.level >= 0 ? clamp01(a.level) : 1.0) : 0.0;
                    break;
                }
                case fx8::CommandKind::FlashOn:
                    st.levels[a.instance] = a.level >= 0 ? clamp01(a.level) : 1.0;
                    break;
                case fx8::CommandKind::FlashOff:
                    if (!st.running[a.instance]) st.levels[a.instance] = 0.0;
                    break;
                case fx8::CommandKind::Pause:
                    break; // level holds
                case fx8::CommandKind::KillOthers:
                case fx8::CommandKind::ReleaseAll:
                    for (auto& [inst, run] : st.running)
                        if (inst != a.instance) { run = false; st.levels[inst] = 0.0; }
                    break;
            }
            if (a.level >= 0 && a.command != fx8::CommandKind::Release &&
                a.command != fx8::CommandKind::Stomp)
                st.levels[a.instance] = clamp01(a.level);
        }
    }
    return st;
}
CueDiff9 diffCueLists(const CueList9& a, const CueList9& b) {
    CueDiff9 d;
    auto actionKey = [](const CueAction9& x) {
        return std::to_string(x.instance) + "|" +
               std::string(fx8::commandName(x.command)) + "|" + fmt(x.level) +
               "|" + fmt(x.delaySec);
    };
    for (const auto& cb : b.cues) {
        const int ia = a.indexOfNumber(cb.number);
        if (ia < 0) { d.added.push_back(cb.number); continue; }
        const Cue9& ca = a.cues[static_cast<std::size_t>(ia)];
        bool changed = ca.name != cb.name || ca.fadeSec != cb.fadeSec ||
                       ca.delaySec != cb.delaySec || ca.trigger != cb.trigger ||
                       ca.followSec != cb.followSec || ca.block != cb.block ||
                       ca.mib != cb.mib || ca.notes != cb.notes;
        std::multiset<std::string> ka, kb;
        for (const auto& x : ca.actions) ka.insert(actionKey(x));
        for (const auto& x : cb.actions) kb.insert(actionKey(x));
        std::multiset<std::string> sym;
        std::set_symmetric_difference(ka.begin(), ka.end(), kb.begin(), kb.end(),
                                      std::inserter(sym, sym.begin()));
        const int actionDelta = static_cast<int>(sym.size());
        d.actionChanges += actionDelta;
        if (changed || actionDelta > 0) d.changed.push_back(cb.number);
    }
    for (const auto& ca : a.cues)
        if (b.indexOfNumber(ca.number) < 0) d.removed.push_back(ca.number);
    std::sort(d.added.begin(), d.added.end());
    std::sort(d.removed.begin(), d.removed.end());
    std::sort(d.changed.begin(), d.changed.end());
    return d;
}
CueListAnalysis9 analyzeCueList(const CueList9& list) {
    CueListAnalysis9 an;
    an.cues = static_cast<int>(list.cues.size());
    std::set<int> used;
    for (std::size_t i = 0; i < list.cues.size(); ++i) {
        const Cue9& c = list.cues[i];
        an.actions += static_cast<int>(c.actions.size());
        if (c.actions.empty()) ++an.emptyCues;
        if (c.trigger == CueTrigger9::Follow) ++an.followCount;
        if (c.trigger == CueTrigger9::Hang) ++an.hangCount;
        if (c.block) ++an.blockCount;
        if (c.mib) ++an.mibCount;
        for (const auto& a : c.actions) used.insert(a.instance);
        // Estimate: each cue contributes its fade; follow/hang add their
        // wait, manual cues are operator-paced so only the fade counts.
        an.estimatedDurationSec += c.delaySec + c.fadeSec;
        if (i > 0 && c.trigger != CueTrigger9::Manual)
            an.estimatedDurationSec += c.followSec;
    }
    an.instancesUsed.assign(used.begin(), used.end());
    for (auto& issue : list.validate())
        if (!issue.error) an.warnings.push_back(issue.message);
    if (an.blockCount == 0 && an.cues > 1)
        an.warnings.push_back("no block cue: tracking runs the whole list");
    return an;
}

// ------------------------------------------------------------- cue player
void CuePlayer9::log(int cueIndex, std::string what) {
    if (events_.size() >= 1024) events_.erase(events_.begin());
    events_.push_back(CueEvent9{clock_, cueIndex, std::move(what)});
}
void CuePlayer9::applyAction(const CueAction9& a, int cueIndex) {
    if (a.instance < 0 ||
        static_cast<std::size_t>(a.instance) >= show_->instanceCount()) {
        log(cueIndex, "action-skipped");
        return;
    }
    const auto inst = static_cast<std::size_t>(a.instance);
    if (a.command == fx8::CommandKind::ReleaseAll) show_->releaseAll();
    else show_->command(a.command, inst);
    if (a.level >= 0) show_->setTemp(inst, clamp01(a.level));
    log(cueIndex, "action");
}
void CuePlayer9::armFollow() noexcept {
    followInSec_ = -1;
    if (active_ < 0 || standby_ < 0 ||
        static_cast<std::size_t>(standby_) >= list_->cues.size())
        return;
    const Cue9& next = list_->cues[static_cast<std::size_t>(standby_)];
    const Cue9& cur = list_->cues[static_cast<std::size_t>(active_)];
    if (next.trigger == CueTrigger9::Follow)
        followInSec_ = cur.delaySec + cur.fadeSec + next.followSec;
    else if (next.trigger == CueTrigger9::Hang)
        followInSec_ = next.followSec;
}
void CuePlayer9::fireCue(std::size_t index, const char* what) {
    const Cue9& cue = list_->cues[index];
    active_ = static_cast<int>(index);
    standby_ = static_cast<int>(index) + 1;
    if (static_cast<std::size_t>(standby_) >= list_->cues.size()) standby_ = -1;
    activeElapsed_ = 0;
    log(active_, what);
    for (const auto& a : cue.actions) {
        const double delay = cue.delaySec + a.delaySec;
        if (delay > 0) pending_.push_back(Pending{delay, a, active_});
        else applyAction(a, active_);
    }
    armFollow();
}
bool CuePlayer9::go() {
    if (standby_ < 0 || static_cast<std::size_t>(standby_) >= list_->cues.size())
        return false;
    fireCue(static_cast<std::size_t>(standby_), "go");
    return true;
}
void CuePlayer9::restoreState(std::size_t index, const char* what) {
    const TrackedState9 st = trackedStateAt(*list_, index);
    for (std::size_t i = 0; i < show_->instanceCount(); ++i) {
        const auto it = st.running.find(static_cast<int>(i));
        const bool run = it != st.running.end() && it->second;
        if (run) {
            show_->go(i);
            const auto lv = st.levels.find(static_cast<int>(i));
            if (lv != st.levels.end()) show_->setTemp(i, clamp01(lv->second));
        } else {
            show_->stomp(i);
            show_->setTemp(i, -1); // clear temp
            show_->flash(i, false);
        }
    }
    pending_.clear();
    active_ = static_cast<int>(index);
    standby_ = static_cast<int>(index) + 1;
    if (static_cast<std::size_t>(standby_) >= list_->cues.size()) standby_ = -1;
    activeElapsed_ = 0;
    log(active_, what);
    armFollow();
}
bool CuePlayer9::back() {
    if (active_ <= 0) return false;
    restoreState(static_cast<std::size_t>(active_ - 1), "back");
    return true;
}
bool CuePlayer9::gotoIndex(std::size_t index) {
    if (index >= list_->cues.size()) return false;
    restoreState(index, "goto");
    return true;
}
bool CuePlayer9::gotoCue(double number) {
    const int i = list_->indexOfNumber(number);
    return i >= 0 && gotoIndex(static_cast<std::size_t>(i));
}
void CuePlayer9::advance(double dtSec) {
    if (!(dtSec > 0)) return;
    double remaining = dtSec;
    for (int guard = 0; guard < 10000 && remaining > 0; ++guard) {
        // Next event horizon: earliest pending action or follow timer.
        double step = remaining;
        if (followInSec_ >= 0) step = std::min(step, followInSec_);
        for (const auto& p : pending_) step = std::min(step, p.dueInSec);
        clock_ += step;
        activeElapsed_ += step;
        remaining -= step;
        if (followInSec_ >= 0) followInSec_ -= step;
        for (auto& p : pending_) p.dueInSec -= step;
        bool progressed = step > 0;
        for (std::size_t i = 0; i < pending_.size();) {
            if (pending_[i].dueInSec <= 1e-9) {
                applyAction(pending_[i].action, pending_[i].cueIndex);
                pending_.erase(pending_.begin() + static_cast<std::ptrdiff_t>(i));
                progressed = true;
            } else ++i;
        }
        if (followInSec_ >= 0 && followInSec_ <= 1e-9) {
            followInSec_ = -1;
            if (standby_ >= 0 &&
                static_cast<std::size_t>(standby_) < list_->cues.size()) {
                fireCue(static_cast<std::size_t>(standby_), "follow-go");
                progressed = true;
            }
        }
        if (!progressed) break;
    }
}
void CuePlayer9::reset() noexcept {
    active_ = -1;
    standby_ = list_->cues.empty() ? -1 : 0;
    clock_ = 0;
    activeElapsed_ = 0;
    followInSec_ = -1;
    pending_.clear();
    events_.clear();
}
double CuePlayer9::progress01() const noexcept {
    if (active_ < 0 || static_cast<std::size_t>(active_) >= list_->cues.size())
        return 0.0;
    const Cue9& cue = list_->cues[static_cast<std::size_t>(active_)];
    const double total = cue.delaySec + cue.fadeSec;
    if (total <= 0) return 1.0;
    return clamp01(activeElapsed_ / total);
}

// ------------------------------------------------------------------- text
std::string rigToText(const Rig9& rig) {
    std::ostringstream o;
    o << "fx9-rig 1\n";
    o << "rig name=" << quote(rig.name) << "\n";
    for (const auto& p : rig.profiles) {
        o << "profile name=" << quote(p.name)
          << " dimmer=" << (p.hasDimmer ? 1 : 0)
          << " mix=" << colorMixName(p.colorMix)
          << " panRange=" << fmt(p.panRangeDeg)
          << " tiltRange=" << fmt(p.tiltRangeDeg)
          << " panUsable=" << fmt(p.panUsable)
          << " tiltUsable=" << fmt(p.tiltUsable)
          << " invertPan=" << (p.invertPan ? 1 : 0)
          << " invertTilt=" << (p.invertTilt ? 1 : 0)
          << " maxStrobe=" << fmt(p.maxStrobeHz)
          << " dimmerGamma=" << fmt(p.dimmerGamma)
          << " colorGamma=" << fmt(p.colorGamma)
          << " power=" << fmt(p.powerW) << " idle=" << fmt(p.idlePowerW)
          << " zoomMin=" << fmt(p.zoomMinDeg)
          << " zoomMax=" << fmt(p.zoomMaxDeg)
          << " attrs=" << joinAttrs(p.attributes) << "\n";
        for (const auto& s : p.wheel)
            o << "wheel name=" << quote(s.name) << " r=" << fmt(s.r)
              << " g=" << fmt(s.g) << " b=" << fmt(s.b) << "\n";
    }
    // Assignment as runs of equal profile index.
    for (std::size_t i = 0; i < rig.assignment.size();) {
        std::size_t j = i;
        while (j + 1 < rig.assignment.size() &&
               rig.assignment[j + 1] == rig.assignment[i])
            ++j;
        o << "assign begin=" << i << " end=" << j
          << " profile=" << rig.assignment[i] << "\n";
        i = j + 1;
    }
    o << "end\n";
    return o.str();
}
bool rigFromText(std::string_view text, Rig9& out, std::string* error) {
    auto fail = [&](std::string msg) {
        if (error) *error = std::move(msg);
        return false;
    };
    Rig9 tmp;
    bool header = false, ended = false;
    for (const auto& line : splitLines(text)) {
        std::vector<std::string> toks;
        if (!tokenize(line, toks)) return fail("unterminated quote");
        if (toks.empty()) continue;
        if (!header) {
            if (toks.size() != 2 || toks[0] != "fx9-rig" || toks[1] != "1")
                return fail("missing fx9-rig header");
            header = true;
            continue;
        }
        Kv kv;
        if (toks[0] == "end") { ended = true; break; }
        if (!parseKv(std::span<const std::string>(toks).subspan(1), kv))
            return fail("malformed line: " + toks[0]);
        if (toks[0] == "rig") {
            tmp.name = kv.str("name", "Rig");
        } else if (toks[0] == "profile") {
            FixtureProfile9 p;
            p.name = kv.str("name");
            p.hasDimmer = kv.boolean("dimmer", true);
            if (!colorMixFromName(kv.str("mix", "rgbw"), p.colorMix))
                return fail("unknown colour mix");
            p.panRangeDeg = kv.num("panRange", 540);
            p.tiltRangeDeg = kv.num("tiltRange", 270);
            p.panUsable = kv.num("panUsable", 1);
            p.tiltUsable = kv.num("tiltUsable", 1);
            p.invertPan = kv.boolean("invertPan", false);
            p.invertTilt = kv.boolean("invertTilt", false);
            p.maxStrobeHz = kv.num("maxStrobe", 20);
            p.dimmerGamma = kv.num("dimmerGamma", 1);
            p.colorGamma = kv.num("colorGamma", 1);
            p.powerW = kv.num("power", 100);
            p.idlePowerW = kv.num("idle", 5);
            p.zoomMinDeg = kv.num("zoomMin", 5);
            p.zoomMaxDeg = kv.num("zoomMax", 50);
            if (!parseAttrs(kv.str("attrs"), p.attributes))
                return fail("bad attribute list");
            if (tmp.addProfile(std::move(p)) < 0) return fail("too many profiles");
        } else if (toks[0] == "wheel") {
            if (tmp.profiles.empty()) return fail("wheel slot before any profile");
            WheelSlot9 s;
            s.name = kv.str("name");
            s.r = kv.num("r", 1); s.g = kv.num("g", 1); s.b = kv.num("b", 1);
            tmp.profiles.back().wheel.push_back(std::move(s));
        } else if (toks[0] == "assign") {
            const long long begin = kv.integer("begin", -1);
            const long long end = kv.integer("end", -1);
            const long long profile = kv.integer("profile", -1);
            if (begin < 0 || end < begin || profile < 0 ||
                static_cast<std::size_t>(profile) >= tmp.profiles.size())
                return fail("bad assign line");
            tmp.assignRange(static_cast<std::size_t>(begin),
                            static_cast<std::size_t>(end),
                            static_cast<int>(profile));
        } else {
            return fail("unknown line: " + toks[0]);
        }
    }
    if (!header) return fail("missing fx9-rig header");
    if (!ended) return fail("missing end line");
    for (const auto& p : tmp.profiles)
        if (fx2::hasErrors(p.validate()))
            return fail("invalid profile '" + p.name + "'");
    out = std::move(tmp);
    return true;
}
std::string cueListToText(const CueList9& list) {
    std::ostringstream o;
    o << "fx9-cuelist 1\n";
    o << "list name=" << quote(list.name) << "\n";
    for (const auto& c : list.cues) {
        o << "cue number=" << fmt(c.number) << " name=" << quote(c.name)
          << " fade=" << fmt(c.fadeSec) << " delay=" << fmt(c.delaySec)
          << " trigger=" << cueTriggerName(c.trigger)
          << " follow=" << fmt(c.followSec)
          << " block=" << (c.block ? 1 : 0) << " mib=" << (c.mib ? 1 : 0)
          << " notes=" << quote(c.notes) << "\n";
        for (const auto& a : c.actions)
            o << "action instance=" << a.instance
              << " name=" << quote(a.instanceName)
              << " command=" << fx8::commandName(a.command)
              << " level=" << fmt(a.level)
              << " delay=" << fmt(a.delaySec) << "\n";
    }
    o << "end\n";
    return o.str();
}
bool cueListFromText(std::string_view text, CueList9& out, std::string* error) {
    auto fail = [&](std::string msg) {
        if (error) *error = std::move(msg);
        return false;
    };
    CueList9 tmp;
    bool header = false, ended = false;
    Cue9* current = nullptr;
    for (const auto& line : splitLines(text)) {
        std::vector<std::string> toks;
        if (!tokenize(line, toks)) return fail("unterminated quote");
        if (toks.empty()) continue;
        if (!header) {
            if (toks.size() != 2 || toks[0] != "fx9-cuelist" || toks[1] != "1")
                return fail("missing fx9-cuelist header");
            header = true;
            continue;
        }
        if (toks[0] == "end") { ended = true; break; }
        Kv kv;
        if (!parseKv(std::span<const std::string>(toks).subspan(1), kv))
            return fail("malformed line: " + toks[0]);
        if (toks[0] == "list") {
            tmp.name = kv.str("name", "Cue List");
        } else if (toks[0] == "cue") {
            Cue9 c;
            c.number = kv.num("number", -1);
            c.name = kv.str("name");
            c.fadeSec = kv.num("fade", 3);
            c.delaySec = kv.num("delay", 0);
            if (!cueTriggerFromName(kv.str("trigger", "manual"), c.trigger))
                return fail("unknown cue trigger");
            c.followSec = kv.num("follow", 0);
            c.block = kv.boolean("block", false);
            c.mib = kv.boolean("mib", false);
            c.notes = kv.str("notes");
            const int idx = tmp.insert(std::move(c));
            if (idx < 0) return fail("duplicate cue number or list full");
            current = &tmp.cues[static_cast<std::size_t>(idx)];
        } else if (toks[0] == "action") {
            if (!current) return fail("action before any cue");
            CueAction9 a;
            a.instance = static_cast<int>(kv.integer("instance", -1));
            a.instanceName = kv.str("name");
            if (!fx8::commandFromName(kv.str("command", "go"), a.command))
                return fail("unknown command");
            a.level = kv.num("level", -1);
            a.delaySec = kv.num("delay", 0);
            current->actions.push_back(std::move(a));
        } else {
            return fail("unknown line: " + toks[0]);
        }
    }
    if (!header) return fail("missing fx9-cuelist header");
    if (!ended) return fail("missing end line");
    if (fx2::hasErrors(tmp.validate())) return fail("invalid cue list");
    out = std::move(tmp);
    return true;
}
std::string auditConfigToText(const AuditConfig9& c) {
    std::ostringstream o;
    o << "fx9-audit 1 maxFlashes=" << fmt(c.maxFlashesPerSec)
      << " flashThreshold=" << fmt(c.flashThreshold)
      << " maxStrobeFixtures=" << c.maxStrobeFixtures
      << " strobeThreshold=" << fmt(c.strobeAttrThreshold)
      << " maxPower=" << fmt(c.maxPowerW)
      << " maxSlew=" << fmt(c.maxSlewPerSec)
      << " maxBlackout=" << fmt(c.maxBlackoutSec)
      << " blackoutThreshold=" << fmt(c.blackoutThreshold)
      << " maxFullOn=" << fmt(c.maxFullOnSec)
      << " fullOnThreshold=" << fmt(c.fullOnThreshold)
      << " maxMeanDimmer=" << fmt(c.maxMeanDimmer)
      << " deadWarn=" << (c.deadFixtureWarn ? 1 : 0)
      << " alwaysOnWarn=" << (c.alwaysOnWarn ? 1 : 0)
      << " maxFindings=" << c.maxFindings << "\n";
    return o.str();
}
bool auditConfigFromText(std::string_view text, AuditConfig9& out,
                         std::string* error) {
    auto fail = [&](std::string msg) {
        if (error) *error = std::move(msg);
        return false;
    };
    std::vector<std::string> toks;
    if (!tokenize(text, toks) || toks.size() < 2 || toks[0] != "fx9-audit" ||
        toks[1] != "1")
        return fail("missing fx9-audit header");
    Kv kv;
    if (!parseKv(std::span<const std::string>(toks).subspan(2), kv))
        return fail("malformed audit config");
    AuditConfig9 c;
    c.maxFlashesPerSec = kv.num("maxFlashes", c.maxFlashesPerSec);
    c.flashThreshold = kv.num("flashThreshold", c.flashThreshold);
    c.maxStrobeFixtures = static_cast<int>(kv.integer("maxStrobeFixtures", -1));
    c.strobeAttrThreshold = kv.num("strobeThreshold", c.strobeAttrThreshold);
    c.maxPowerW = kv.num("maxPower", -1);
    c.maxSlewPerSec = kv.num("maxSlew", -1);
    c.maxBlackoutSec = kv.num("maxBlackout", -1);
    c.blackoutThreshold = kv.num("blackoutThreshold", c.blackoutThreshold);
    c.maxFullOnSec = kv.num("maxFullOn", -1);
    c.fullOnThreshold = kv.num("fullOnThreshold", c.fullOnThreshold);
    c.maxMeanDimmer = kv.num("maxMeanDimmer", -1);
    c.deadFixtureWarn = kv.boolean("deadWarn", true);
    c.alwaysOnWarn = kv.boolean("alwaysOnWarn", true);
    c.maxFindings = static_cast<int>(kv.integer("maxFindings", 200));
    out = c;
    return true;
}

// --------------------------------------------------------------------- AI
AuditSuggestion9 suggestAudit(std::string_view intent, double bpm, double energy,
                              const fx2::TeachLog* teach) {
    AuditSuggestion9 s;
    std::string why;
    if (containsCi(intent, "epilep") || containsCi(intent, "photosens") ||
        containsCi(intent, "seizure") || containsCi(intent, "strict")) {
        (void)auditProfileByName("Strict", s.config);
        s.profileName = "Strict";
        why = "photosensitivity safety requested: 2 flashes/s cap, few strobes";
        s.confidence = 0.9;
    } else if (containsCi(intent, "broadcast") || containsCi(intent, "tv") ||
               containsCi(intent, "camera") || containsCi(intent, "stream")) {
        (void)auditProfileByName("Broadcast", s.config);
        s.profileName = "Broadcast";
        why = "camera work: gentle slew and a mean-dimmer ceiling";
        s.confidence = 0.85;
    } else if (containsCi(intent, "theatre") || containsCi(intent, "theater") ||
               containsCi(intent, "musical") || containsCi(intent, "drama")) {
        (void)auditProfileByName("Theatre Safe", s.config);
        s.profileName = "Theatre Safe";
        why = "theatre pacing: long blackouts allowed, strobe kept rare";
        s.confidence = 0.85;
    } else if (containsCi(intent, "club") || containsCi(intent, "techno") ||
               containsCi(intent, "rave") || containsCi(intent, "drop") ||
               energy > 0.75 || bpm >= 135) {
        (void)auditProfileByName("Club", s.config);
        s.profileName = "Club";
        why = "high-energy show: strobe headroom, short blackout allowance";
        s.confidence = 0.8;
    } else {
        (void)auditProfileByName("Theatre Safe", s.config);
        s.profileName = "Theatre Safe";
        why = "no strong intent signal: safe theatre defaults";
        s.confidence = 0.55;
    }
    if (containsCi(intent, "safe") && s.config.maxFlashesPerSec > 2) {
        s.config.maxFlashesPerSec = 2;
        why += "; 'safe' tightens the flash cap to 2/s";
    }
    if (teach) s.confidence = std::clamp(s.confidence + teach->bias(), 0.0, 1.0);
    s.rationale = why;
    return s;
}
std::string explainAudit(const AuditReport9& report) {
    std::ostringstream o;
    o << "Audit " << report.summary() << ".";
    for (const auto& f : report.findings) {
        o << "\n[" << severityName(f.severity) << "] " << f.code << " at "
          << fmt(f.atSec) << "s";
        if (f.fixture >= 0) o << " fixture " << f.fixture;
        o << ": " << f.message << " (value " << fmt(f.value) << ", limit "
          << fmt(f.limit) << ")";
    }
    return o.str();
}
std::string explainCueList(const CueList9& list) {
    const auto an = analyzeCueList(list);
    std::ostringstream o;
    o << "Cue list '" << list.name << "': " << an.cues << " cues, "
      << an.actions << " actions, " << an.followCount << " follow, "
      << an.hangCount << " hang, " << an.blockCount << " block, "
      << an.mibCount << " MIB; estimated " << fmt(an.estimatedDurationSec)
      << "s of fades/waits across " << an.instancesUsed.size()
      << " effect instances.";
    for (const auto& c : list.cues)
        o << "\nQ" << fmt(c.number) << " " << c.name << " fade "
          << fmt(c.fadeSec) << "s " << cueTriggerName(c.trigger)
          << (c.block ? " block" : "") << (c.mib ? " MIB" : "") << " ("
          << c.actions.size() << " actions)";
    return o.str();
}
std::string explainProfile(const FixtureProfile9& p) {
    std::ostringstream o;
    o << p.name << ": " << colorMixName(p.colorMix) << " colour, "
      << (p.hasDimmer ? "physical" : "virtual") << " dimmer, pan "
      << fmt(p.panRangeDeg) << "deg tilt " << fmt(p.tiltRangeDeg)
      << "deg, strobe to " << fmt(p.maxStrobeHz) << " Hz, "
      << fmt(p.powerW) << " W max.";
    if (p.colorMix == ColorMix9::Wheel)
        o << " Wheel: " << p.wheel.size() << " slots.";
    return o.str();
}

} // namespace lumen::fx9

// M8.03 beam cones — see beams.hpp. Demo/virtual only.
#include "lumen/beams/beams.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace lumen::beams {
namespace {
constexpr double kPi = 3.14159265358979323846;
double rad(double d) { return d * kPi / 180.0; }
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
bool fin(double v) { return std::isfinite(v); }
double smooth(double a, double b, double x) {  // 1 at a -> 0 at b
    if (x <= a) return 1;
    if (x >= b) return 0;
    double t = (x - a) / (b - a);
    return 1 - t * t * (3 - 2 * t);
}
std::string num(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.6g", v);
    return buf;
}
const char* surfaceName(Surface s) {
    return s == Surface::Floor ? "floor" : s == Surface::Wall ? "wall"
                                                               : "none";
}
// Minimal strict JSON field extraction for our own save format.
bool fieldNum(const std::string& obj, const char* key, double& out) {
    std::string pat = std::string("\"") + key + "\"";
    size_t p = obj.find(pat);
    if (p == std::string::npos) return false;
    p = obj.find(':', p + pat.size());
    if (p == std::string::npos) return false;
    const char* s = obj.c_str() + p + 1;
    char* end = nullptr;
    out = std::strtod(s, &end);
    return end != s && fin(out);
}
bool fieldBool(const std::string& obj, const char* key, bool& out) {
    std::string pat = std::string("\"") + key + "\"";
    size_t p = obj.find(pat);
    if (p == std::string::npos) return false;
    p = obj.find(':', p + pat.size());
    if (p == std::string::npos) return false;
    size_t q = obj.find_first_not_of(" \t\r\n", p + 1);
    if (obj.compare(q, 4, "true") == 0) { out = true; return true; }
    if (obj.compare(q, 5, "false") == 0) { out = false; return true; }
    return false;
}
}  // namespace

bool BeamScene::validate(const BeamFixture& b, std::string* why) {
    auto bad = [&](const char* m) { if (why) *why = m; return false; };
    if (b.id < 0 || b.id > 9999) return bad("id out of range");
    if (!fin(b.origin.x) || !fin(b.origin.y) || !fin(b.origin.z) ||
        b.origin.x < -15 || b.origin.x > 15 || b.origin.y < 0.2 ||
        b.origin.y > 15 || b.origin.z < -12 || b.origin.z > 15)
        return bad("origin out of range");
    if (!fin(b.panDeg) || b.panDeg < -270 || b.panDeg > 270)
        return bad("pan out of range");
    if (!fin(b.tiltDeg) || b.tiltDeg < -20 || b.tiltDeg > 135)
        return bad("tilt out of range");
    if (!fin(b.innerDeg) || !fin(b.outerDeg) || b.innerDeg < 1 ||
        b.innerDeg > 40 || b.outerDeg < 2 || b.outerDeg > 70 ||
        b.innerDeg >= b.outerDeg)
        return bad("inner/outer cone invalid");
    for (double v : {b.zoom01, b.focus01, b.iris01, b.intensity01,
                     b.strobeDuty01, b.shutter01, b.color.r, b.color.g,
                     b.color.b})
        if (!fin(v) || v < 0 || v > 1) return bad("0..1 field out of range");
    if (!fin(b.strobeHz) || b.strobeHz < 0 || b.strobeHz > 30 ||
        (b.strobeHz > 0 && b.strobeHz < 0.1))
        return bad("strobe Hz out of range");
    if (b.goboPatternId < -1 || b.goboPatternId > 63)
        return bad("gobo pattern id out of range");
    return true;
}

Vec3 BeamScene::directionOf(const BeamFixture& b) {
    double p = rad(b.panDeg), t = rad(b.tiltDeg);
    return {std::sin(t) * std::sin(p), -std::cos(t),
            std::sin(t) * std::cos(p)};
}
double BeamScene::effOuterDeg(const BeamFixture& b) {
    double zoomScale = 0.6 + 0.8 * b.zoom01;
    double irisScale = 0.25 + 0.75 * b.iris01;
    return std::min(75.0, b.outerDeg * zoomScale * irisScale);
}
double BeamScene::effInnerDeg(const BeamFixture& b) {
    double zoomScale = 0.6 + 0.8 * b.zoom01;
    double irisScale = 0.25 + 0.75 * b.iris01;
    return std::min(b.innerDeg * zoomScale * irisScale,
                    effOuterDeg(b) * 0.95);
}

ConeGeometry BeamScene::geometryOf(const BeamFixture& b) {
    ConeGeometry g;
    g.apex = b.origin;
    g.direction = directionOf(b);
    g.effInnerDeg = effInnerDeg(b);
    g.effOuterDeg = effOuterDeg(b);
    double best = kMaxThrowM;
    Surface surf = Surface::None;
    Vec3 normal{0, 1, 0};
    if (g.direction.y < -1e-9) {
        double t = b.origin.y / -g.direction.y;
        if (t > 0 && t < best) { best = t; surf = Surface::Floor; }
    }
    if (g.direction.z < -1e-9) {
        double t = (-8.0 - b.origin.z) / g.direction.z;
        if (t > 0 && t < best) {
            best = t; surf = Surface::Wall; normal = {0, 0, 1};
        }
    }
    g.length = best;
    g.surface = surf;
    g.baseCenter = {b.origin.x + g.direction.x * best,
                    b.origin.y + g.direction.y * best,
                    b.origin.z + g.direction.z * best};
    g.baseRadius = std::tan(rad(g.effOuterDeg) / 2) * best;
    double cosInc = std::abs(g.direction.x * normal.x +
                             g.direction.y * normal.y +
                             g.direction.z * normal.z);
    g.ellipseMinor = g.baseRadius;
    g.ellipseMajor = surf == Surface::None
                         ? g.baseRadius
                         : std::min(4 * g.baseRadius,
                                    g.baseRadius / std::max(cosInc, 0.25));
    return g;
}

double BeamScene::angularProfile(const BeamFixture& b, double offAxisDeg) {
    double inner = effInnerDeg(b) / 2, outer = effOuterDeg(b) / 2;
    // Focus softness pulls the full-brightness plateau inward, widening
    // the falloff band; hard focus keeps the plateau to the inner edge.
    double plateau = inner * (1 - 0.75 * b.focus01);
    return smooth(plateau, outer, std::abs(offAxisDeg));
}
double BeamScene::distanceFalloff(double distM) {
    double d = std::max(0.0, distM);
    return 1.0 / (1.0 + (d / 6.0) * (d / 6.0));
}
double BeamScene::strobeFactor(const BeamFixture& b, double tSeconds) {
    if (b.strobeHz <= 0) return 1;
    if (b.strobeDuty01 <= 0) return 0;
    if (b.strobeDuty01 >= 1) return 1;
    double phase = std::fmod(tSeconds * b.strobeHz, 1.0);
    if (phase < 0) phase += 1;
    return phase < b.strobeDuty01 ? 1 : 0;
}
double BeamScene::goboMask(int patternId, double u, double v) {
    if (patternId < 0) return 1;
    // Deterministic mask hook only (no gobo artwork): rings/spokes/dots
    // selected by id family, in normalized cone coordinates u,v in -1..1/0..1.
    double r = std::sqrt(u * u + (v - 0.5) * (v - 0.5));
    switch (patternId % 4) {
        case 0: return 0.35 + 0.65 * (0.5 + 0.5 * std::cos(r * 18));
        case 1: return 0.35 + 0.65 * (0.5 + 0.5 * std::cos(
                                         std::atan2(v - 0.5, u + 1e-9) *
                                         (3 + patternId % 5)));
        case 2: return (std::fmod(std::abs(u) * 4 + v * 2, 1.0) < 0.55)
                           ? 1.0 : 0.25;
        default: return clamp01(1.15 - r * 1.4);
    }
}
Rgb BeamScene::mixAdditive(const std::vector<Rgb>& contributions) {
    Rgb out;
    for (const Rgb& c : contributions) {
        out.r += std::max(0.0, c.r);
        out.g += std::max(0.0, c.g);
        out.b += std::max(0.0, c.b);
    }
    return {clamp01(out.r), clamp01(out.g), clamp01(out.b)};
}

double BeamScene::intensityAt(int i, Vec3 p, double tSeconds) const {
    if (i < 0 || i >= (int)beams_.size()) return 0;
    const BeamFixture& b = beams_[i];
    if (!b.enabled) return 0;
    Vec3 d{p.x - b.origin.x, p.y - b.origin.y, p.z - b.origin.z};
    double dist = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    if (dist < 1e-9) return 0;
    Vec3 dir = directionOf(b);
    double axial = d.x * dir.x + d.y * dir.y + d.z * dir.z;
    if (axial <= 0) return 0;
    double cosA = std::clamp(axial / dist, -1.0, 1.0);
    double offAxis = std::acos(cosA) * 180 / kPi;
    ConeGeometry g = geometryOf(b);
    double axialFade = axial <= g.length
                           ? 1
                           : std::max(0.0, 1 - (axial - g.length) / 0.5);
    return angularProfile(b, offAxis) * distanceFalloff(dist) *
           b.intensity01 * b.shutter01 * strobeFactor(b, tSeconds) *
           (0.25 + 0.75 * b.iris01) * axialFade;
}

bool BeamScene::setBeamCount(int n) {
    if (n < 1 || n > kMaxBeams) return fail("beam count 1..32");
    static const Rgb kPalette[] = {{0.13, 0.83, 0.93}, {0.39, 0.40, 0.95},
                                   {0.93, 0.28, 0.85}, {0.98, 0.75, 0.14},
                                   {0.20, 0.83, 0.60}, {0.96, 0.45, 0.20}};
    beams_.clear();
    for (int i = 0; i < n; i++) {
        BeamFixture b;
        b.id = i + 1;
        double f = n == 1 ? 0.5 : double(i) / (n - 1);
        b.origin = {-5 + 10 * f, 6.2, -2.5};
        b.panDeg = -16 + 32 * f;
        b.tiltDeg = 30;
        b.innerDeg = 7 + (i % 3) * 2;
        b.outerDeg = 16 + (i % 3) * 3;
        b.color = kPalette[i % 6];
        b.intensity01 = 0.95;
        b.goboPatternId = (i == 2) ? 5 : -1;  // show the mask hook
        beams_.push_back(b);
    }
    selected_ = 0;
    touch();
    return true;
}
bool BeamScene::edit(int i, BeamFixture b) {
    if (i < 0 || i >= (int)beams_.size()) return fail("beam index invalid");
    std::string why;
    if (!validate(b, &why)) return fail(why.c_str());
    beams_[i] = b;
    touch();
    return true;
}
bool BeamScene::setBeam(int i, const BeamFixture& b) { return edit(i, b); }
bool BeamScene::selectBeam(int i) {
    if (i < 0 || i >= (int)beams_.size()) return fail("beam index invalid");
    selected_ = i;
    touch();
    return true;
}
bool BeamScene::setPanTilt(int i, double pan, double tilt) {
    if (i < 0 || i >= (int)beams_.size()) return fail("beam index invalid");
    BeamFixture b = beams_[i]; b.panDeg = pan; b.tiltDeg = tilt;
    return edit(i, b);
}
bool BeamScene::setOptics(int i, double zoom, double focus, double iris) {
    if (i < 0 || i >= (int)beams_.size()) return fail("beam index invalid");
    BeamFixture b = beams_[i];
    b.zoom01 = zoom; b.focus01 = focus; b.iris01 = iris;
    return edit(i, b);
}
bool BeamScene::setColor(int i, double r, double g, double bl) {
    if (i < 0 || i >= (int)beams_.size()) return fail("beam index invalid");
    BeamFixture b = beams_[i]; b.color = {r, g, bl};
    return edit(i, b);
}
bool BeamScene::setIntensity(int i, double v) {
    if (i < 0 || i >= (int)beams_.size()) return fail("beam index invalid");
    BeamFixture b = beams_[i]; b.intensity01 = v;
    return edit(i, b);
}
bool BeamScene::setStrobe(int i, double hz, double duty) {
    if (i < 0 || i >= (int)beams_.size()) return fail("beam index invalid");
    BeamFixture b = beams_[i]; b.strobeHz = hz; b.strobeDuty01 = duty;
    return edit(i, b);
}
bool BeamScene::setShutter(int i, double v) {
    if (i < 0 || i >= (int)beams_.size()) return fail("beam index invalid");
    BeamFixture b = beams_[i]; b.shutter01 = v;
    return edit(i, b);
}
bool BeamScene::setGobo(int i, int patternId) {
    if (i < 0 || i >= (int)beams_.size()) return fail("beam index invalid");
    BeamFixture b = beams_[i]; b.goboPatternId = patternId;
    return edit(i, b);
}
bool BeamScene::setView(int v) {
    if (v < 0 || v > 1) return fail("view 0 front / 1 side");
    view_ = v == 0 ? View::Front : View::Side;
    touch();
    return true;
}
bool BeamScene::setQuality(int q) {
    if (q < 0 || q > 2) return fail("quality 0..2");
    quality_ = q;
    touch();
    return true;
}
bool BeamScene::setTime(double t) {
    if (!fin(t) || t < 0 || t > 86400) return fail("time out of range");
    timeS_ = t;
    touch();
    return true;
}
bool BeamScene::tick(double dt) {
    if (!fin(dt) || dt < 0 || dt > 60) return fail("dt out of range");
    return setTime(timeS_ + dt);
}

const RenderResult& BeamScene::render() const {
    if (!dirty_) return cache_;
    const Quality& q = kQualities[quality_];
    RenderResult r;
    r.width = q.width; r.height = q.height;
    r.beamsRendered = std::min<int>((int)beams_.size(), q.maxBeams);
    r.beamsTruncated = (int)beams_.size() - r.beamsRendered;
    std::vector<Rgb> acc(q.width * q.height);
    // Projected cone segments (screen-space approximation).
    struct Seg { double ax, ay, bx, by, baseR, innerRatio, focus;
                 const BeamFixture* b; ConeGeometry g; double gain; };
    std::vector<Seg> segs;
    for (int i = 0; i < r.beamsRendered; i++) {
        const BeamFixture& b = beams_[i];
        if (!b.enabled) continue;
        ConeGeometry g = geometryOf(b);
        auto proj = [&](Vec3 p, double& u, double& v) {
            u = view_ == View::Front ? p.x : p.z;
            v = p.y;
        };
        Seg s; s.b = &b; s.g = g; s.baseR = g.baseRadius;
        s.innerRatio = g.effOuterDeg > 0 ? g.effInnerDeg / g.effOuterDeg : 0;
        s.focus = b.focus01;
        proj(g.apex, s.ax, s.ay);
        proj(g.baseCenter, s.bx, s.by);
        s.gain = b.intensity01 * b.shutter01 *
                 strobeFactor(b, timeS_) * (0.25 + 0.75 * b.iris01);
        if (s.gain > 0) segs.push_back(s);
    }
    double lumSum = 0, lumMax = 0;
    std::uint64_t hash = 1469598103934665603ull;
    r.pixels.reserve(q.width * q.height);
    for (int y = 0; y < q.height; y++) {
        double wy = 8.0 * (1 - (y + 0.5) / q.height);       // 0..8 m up
        for (int x = 0; x < q.width; x++) {
            double wx = -8.0 + 16.0 * (x + 0.5) / q.width;  // -8..8 m
            Rgb c{0.02, 0.025, 0.045};                       // dark stage
            if (wy < 0.25) c = {0.05, 0.055, 0.08};          // floor band
            for (const Seg& s : segs) {
                double dx = s.bx - s.ax, dy = s.by - s.ay;
                double len2 = dx * dx + dy * dy;
                double t = len2 > 0 ? std::clamp(((wx - s.ax) * dx +
                                                  (wy - s.ay) * dy) / len2,
                                                 0.0, 1.0)
                                    : 0;
                double px = s.ax + dx * t, py = s.ay + dy * t;
                double dist = std::hypot(wx - px, wy - py);
                double width = 0.07 + (s.baseR - 0.07) * t;
                double ratio = width > 0 ? dist / width : 99;
                double plateau = s.innerRatio * (1 - 0.75 * s.focus);
                double profile = smooth(plateau, 1.0, ratio);
                if (profile <= 0) continue;
                double along = distanceFalloff(t * s.g.length) /
                               distanceFalloff(0);
                double mask = goboMask(s.b->goboPatternId,
                                       (wx - px) / std::max(width, 1e-9), t);
                double a = profile * (0.25 + 0.75 * along) * s.gain *
                           mask * 0.85;
                // Additive accumulation where cones overlap.
                c.r += s.b->color.r * a;
                c.g += s.b->color.g * a;
                c.b += s.b->color.b * a;
            }
            // Soft clamp keeps overlaps brighter without hard clipping.
            auto tone = [](double v) { return 1 - std::exp(-v * 1.7); };
            int ri = int(std::lround(tone(c.r) * 255));
            int gi = int(std::lround(tone(c.g) * 255));
            int bi = int(std::lround(tone(c.b) * 255));
            char buf[8];
            std::snprintf(buf, sizeof buf, "#%02x%02x%02x", ri, gi, bi);
            r.pixels.emplace_back(buf);
            for (int v : {ri, gi, bi}) {
                hash ^= std::uint64_t(v);
                hash *= 1099511628211ull;
            }
            double lum = (ri + gi + bi) / (3.0 * 255);
            lumSum += lum;
            lumMax = std::max(lumMax, lum);
        }
    }
    r.meanLuminance = lumSum / (q.width * q.height);
    r.maxLuminance = lumMax;
    char hbuf[20];
    std::snprintf(hbuf, sizeof hbuf, "%016llx",
                  (unsigned long long)hash);
    r.checksum = hbuf;
    cache_ = std::move(r);
    dirty_ = false;
    return cache_;
}

std::string BeamScene::saveJson() const {
    std::string s = "{\"version\":1,\"view\":" +
                    std::to_string(view_ == View::Front ? 0 : 1) +
                    ",\"quality\":" + std::to_string(quality_) +
                    ",\"selected\":" + std::to_string(selected_) +
                    ",\"timeS\":" + num(timeS_) + ",\"beams\":[";
    for (size_t i = 0; i < beams_.size(); i++) {
        const BeamFixture& b = beams_[i];
        if (i) s += ",";
        s += "{\"id\":" + std::to_string(b.id) +
             ",\"ox\":" + num(b.origin.x) + ",\"oy\":" + num(b.origin.y) +
             ",\"oz\":" + num(b.origin.z) +
             ",\"pan\":" + num(b.panDeg) + ",\"tilt\":" + num(b.tiltDeg) +
             ",\"inner\":" + num(b.innerDeg) +
             ",\"outer\":" + num(b.outerDeg) +
             ",\"zoom\":" + num(b.zoom01) + ",\"focus\":" + num(b.focus01) +
             ",\"iris\":" + num(b.iris01) +
             ",\"r\":" + num(b.color.r) + ",\"g\":" + num(b.color.g) +
             ",\"b\":" + num(b.color.b) +
             ",\"intensity\":" + num(b.intensity01) +
             ",\"strobeHz\":" + num(b.strobeHz) +
             ",\"strobeDuty\":" + num(b.strobeDuty01) +
             ",\"shutter\":" + num(b.shutter01) +
             ",\"gobo\":" + std::to_string(b.goboPatternId) +
             ",\"enabled\":" + (b.enabled ? "true" : "false") + "}";
    }
    return s + "]}";
}

bool BeamScene::loadJson(const std::string& json) {
    double version, view, quality, selected, timeS;
    if (!fieldNum(json, "version", version) || version != 1)
        return fail("unsupported beams JSON version");
    if (!fieldNum(json, "view", view) || !fieldNum(json, "quality", quality) ||
        !fieldNum(json, "selected", selected) ||
        !fieldNum(json, "timeS", timeS))
        return fail("missing beams JSON header fields");
    size_t arr = json.find("\"beams\"");
    if (arr == std::string::npos) return fail("missing beams array");
    arr = json.find('[', arr);
    if (arr == std::string::npos) return fail("missing beams array");
    std::vector<BeamFixture> next;
    size_t p = arr + 1;
    while (true) {
        size_t open = json.find('{', p);
        size_t closeArr = json.find(']', p);
        if (closeArr == std::string::npos) return fail("unterminated beams");
        if (open == std::string::npos || closeArr < open) break;
        int depth = 0;
        size_t q = open;
        for (; q < json.size(); q++) {
            if (json[q] == '{') depth++;
            else if (json[q] == '}' && --depth == 0) break;
        }
        if (q >= json.size()) return fail("unterminated beam object");
        std::string obj = json.substr(open, q - open + 1);
        BeamFixture b;
        double id, gobo;
        bool ok = fieldNum(obj, "id", id) && fieldNum(obj, "ox", b.origin.x) &&
                  fieldNum(obj, "oy", b.origin.y) &&
                  fieldNum(obj, "oz", b.origin.z) &&
                  fieldNum(obj, "pan", b.panDeg) &&
                  fieldNum(obj, "tilt", b.tiltDeg) &&
                  fieldNum(obj, "inner", b.innerDeg) &&
                  fieldNum(obj, "outer", b.outerDeg) &&
                  fieldNum(obj, "zoom", b.zoom01) &&
                  fieldNum(obj, "focus", b.focus01) &&
                  fieldNum(obj, "iris", b.iris01) &&
                  fieldNum(obj, "r", b.color.r) &&
                  fieldNum(obj, "g", b.color.g) &&
                  fieldNum(obj, "b", b.color.b) &&
                  fieldNum(obj, "intensity", b.intensity01) &&
                  fieldNum(obj, "strobeHz", b.strobeHz) &&
                  fieldNum(obj, "strobeDuty", b.strobeDuty01) &&
                  fieldNum(obj, "shutter", b.shutter01) &&
                  fieldNum(obj, "gobo", gobo) &&
                  fieldBool(obj, "enabled", b.enabled);
        if (!ok) return fail("beam object missing/invalid fields");
        b.id = int(id);
        b.goboPatternId = int(gobo);
        if (double(b.id) != id || double(b.goboPatternId) != gobo)
            return fail("id/gobo must be integers");
        std::string why;
        if (!validate(b, &why)) return fail(why.c_str());
        for (const BeamFixture& e : next)
            if (e.id == b.id) return fail("duplicate beam id");
        next.push_back(b);
        if ((int)next.size() > kMaxBeams) return fail("too many beams");
        p = q + 1;
    }
    if (next.empty()) return fail("beams array empty");
    if (view < 0 || view > 1 || view != int(view) || quality < 0 ||
        quality > 2 || quality != int(quality) || selected < 0 ||
        selected >= (double)next.size() || selected != int(selected) ||
        timeS < 0 || timeS > 86400)
        return fail("beams JSON header out of range");
    // Atomic commit only after full validation.
    beams_ = std::move(next);
    view_ = view == 0 ? View::Front : View::Side;
    quality_ = int(quality);
    selected_ = int(selected);
    timeS_ = timeS;
    touch();
    return true;
}

std::string BeamScene::stateJson() const {
    const RenderResult& r = render();
    std::string s = "{\"beamCount\":" + std::to_string(beams_.size()) +
        ",\"selected\":" + std::to_string(selected_) +
        ",\"view\":" + std::to_string(view_ == View::Front ? 0 : 1) +
        ",\"viewName\":\"" + (view_ == View::Front ? "front" : "side") +
        "\",\"quality\":" + std::to_string(quality_) +
        ",\"qualityName\":\"" + kQualities[quality_].name +
        "\",\"previewW\":" + std::to_string(r.width) +
        ",\"previewH\":" + std::to_string(r.height) +
        ",\"beamsRendered\":" + std::to_string(r.beamsRendered) +
        ",\"beamsTruncated\":" + std::to_string(r.beamsTruncated) +
        ",\"timeS\":" + num(timeS_) +
        ",\"meanLuminance\":" + num(r.meanLuminance) +
        ",\"maxLuminance\":" + num(r.maxLuminance) +
        ",\"checksum\":\"" + r.checksum + "\",\"beams\":[";
    for (size_t i = 0; i < beams_.size(); i++) {
        const BeamFixture& b = beams_[i];
        ConeGeometry g = geometryOf(b);
        if (i) s += ",";
        s += "{\"id\":" + std::to_string(b.id) +
             ",\"ox\":" + num(b.origin.x) + ",\"oy\":" + num(b.origin.y) +
             ",\"oz\":" + num(b.origin.z) +
             ",\"pan\":" + num(b.panDeg) + ",\"tilt\":" + num(b.tiltDeg) +
             ",\"inner\":" + num(b.innerDeg) +
             ",\"outer\":" + num(b.outerDeg) +
             ",\"effInner\":" + num(g.effInnerDeg) +
             ",\"effOuter\":" + num(g.effOuterDeg) +
             ",\"zoom\":" + num(b.zoom01) + ",\"focus\":" + num(b.focus01) +
             ",\"iris\":" + num(b.iris01) +
             ",\"r\":" + num(b.color.r) + ",\"g\":" + num(b.color.g) +
             ",\"b\":" + num(b.color.b) +
             ",\"intensity\":" + num(b.intensity01) +
             ",\"strobeHz\":" + num(b.strobeHz) +
             ",\"strobeDuty\":" + num(b.strobeDuty01) +
             ",\"strobeFactor\":" + num(strobeFactor(b, timeS_)) +
             ",\"shutter\":" + num(b.shutter01) +
             ",\"gobo\":" + std::to_string(b.goboPatternId) +
             ",\"enabled\":" + (b.enabled ? "true" : "false") +
             ",\"length\":" + num(g.length) +
             ",\"baseRadius\":" + num(g.baseRadius) +
             ",\"ellipseMajor\":" + num(g.ellipseMajor) +
             ",\"ellipseMinor\":" + num(g.ellipseMinor) +
             ",\"surface\":\"" + surfaceName(g.surface) +
             "\",\"baseX\":" + num(g.baseCenter.x) +
             ",\"baseY\":" + num(g.baseCenter.y) +
             ",\"baseZ\":" + num(g.baseCenter.z) + "}";
    }
    s += "],\"pixels\":[";
    for (size_t i = 0; i < r.pixels.size(); i++) {
        if (i) s += ",";
        s += "\"" + r.pixels[i] + "\"";
    }
    s += "],\"disclaimer\":\"CPU raster approximation, additive "
         "screen-space cones, simple alpha falloff; no volumetric "
         "scattering, no GPU, no photometry, no DMX/network output "
         "(demo/virtual)\"}";
    return s;
}

}  // namespace lumen::beams

using lumen::beams::BeamScene;
namespace {
BeamScene* as(void* h) { return static_cast<BeamScene*>(h); }
thread_local std::string g_buf;
const char* keep(std::string s) { g_buf = std::move(s); return g_buf.c_str(); }
}  // namespace

extern "C" {
void* lumen_beams_create_demo() { return new BeamScene(); }
void lumen_beams_destroy(void* h) { delete as(h); }
const char* lumen_beams_state_json(void* h) {
    return h ? keep(as(h)->stateJson()) : "{}";
}
const char* lumen_beams_last_error(void* h) {
    return h ? keep(as(h)->lastError()) : "";
}
const char* lumen_beams_save(void* h) {
    return h ? keep(as(h)->saveJson()) : "";
}
int lumen_beams_load(void* h, const char* json) {
    return h && json && as(h)->loadJson(json) ? 1 : 0;
}
int lumen_beams_set_beam_count(void* h, int n) {
    return h && as(h)->setBeamCount(n) ? 1 : 0;
}
int lumen_beams_select(void* h, int i) {
    return h && as(h)->selectBeam(i) ? 1 : 0;
}
int lumen_beams_set_pan_tilt(void* h, int i, double pan, double tilt) {
    return h && as(h)->setPanTilt(i, pan, tilt) ? 1 : 0;
}
int lumen_beams_set_optics(void* h, int i, double zoom, double focus,
                           double iris) {
    return h && as(h)->setOptics(i, zoom, focus, iris) ? 1 : 0;
}
int lumen_beams_set_color(void* h, int i, double r, double g, double b) {
    return h && as(h)->setColor(i, r, g, b) ? 1 : 0;
}
int lumen_beams_set_intensity(void* h, int i, double v) {
    return h && as(h)->setIntensity(i, v) ? 1 : 0;
}
int lumen_beams_set_strobe(void* h, int i, double hz, double duty) {
    return h && as(h)->setStrobe(i, hz, duty) ? 1 : 0;
}
int lumen_beams_set_shutter(void* h, int i, double v) {
    return h && as(h)->setShutter(i, v) ? 1 : 0;
}
int lumen_beams_set_gobo(void* h, int i, int patternId) {
    return h && as(h)->setGobo(i, patternId) ? 1 : 0;
}
int lumen_beams_set_view(void* h, int v) {
    return h && as(h)->setView(v) ? 1 : 0;
}
int lumen_beams_set_quality(void* h, int q) {
    return h && as(h)->setQuality(q) ? 1 : 0;
}
int lumen_beams_tick(void* h, double dt) {
    return h && as(h)->tick(dt) ? 1 : 0;
}
}

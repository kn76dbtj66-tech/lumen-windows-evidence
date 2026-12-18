// S18.04 volumetric haze CPU ray-march (see haze.hpp). Demo/virtual only.
#include "lumen/haze/haze.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <utility>

namespace lumen::haze {
namespace {
constexpr double kPi = 3.141592653589793;
double clamp(double v, double lo, double hi) { return std::min(hi, std::max(lo, v)); }
bool finite(double v) { return std::isfinite(v); }
Vec3 add(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 sub(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 mul(Vec3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
double len(Vec3 a) { return std::sqrt(dot(a, a)); }
Vec3 norm(Vec3 a) { double l = len(a); return l > 1e-12 ? mul(a, 1 / l) : Vec3{0, -1, 0}; }
double smooth(double a, double b, double x) {
    double t = clamp((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t);
}
// Deterministic value noise (hash lattice, trilinear smoothstep).
double hash3(int x, int y, int z, std::uint32_t seed) {
    std::uint32_t h = seed + std::uint32_t(x) * 374761393u +
                      std::uint32_t(y) * 668265263u + std::uint32_t(z) * 2147483647u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return double((h ^ (h >> 16)) & 0xffffu) / 65535.0;
}
double noise3(Vec3 p, std::uint32_t seed) {
    int ix = int(std::floor(p.x)), iy = int(std::floor(p.y)), iz = int(std::floor(p.z));
    double fx = p.x - ix, fy = p.y - iy, fz = p.z - iz;
    auto s = [](double t) { return t * t * (3 - 2 * t); };
    double c[2][2][2];
    for (int i = 0; i < 2; i++) for (int j = 0; j < 2; j++) for (int k = 0; k < 2; k++)
        c[i][j][k] = hash3(ix + i, iy + j, iz + k, seed);
    double x0 = c[0][0][0] + s(fx) * (c[1][0][0] - c[0][0][0]);
    double x1 = c[0][1][0] + s(fx) * (c[1][1][0] - c[0][1][0]);
    double x2 = c[0][0][1] + s(fx) * (c[1][0][1] - c[0][0][1]);
    double x3 = c[0][1][1] + s(fx) * (c[1][1][1] - c[0][1][1]);
    double y0 = x0 + s(fy) * (x1 - x0), y1 = x2 + s(fy) * (x3 - x2);
    return y0 + s(fz) * (y1 - y0);  // 0..1
}
std::string num(double v) { char b[40]; std::snprintf(b, sizeof b, "%.6g", v); return b; }

// Minimal JSON parser for persistence validation (objects/arrays/numbers/
// strings/bools/null). Rejects trailing garbage and non-finite numbers.
struct JVal {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    bool boolean = false; double number = 0; std::string str;
    std::vector<JVal> arr; std::map<std::string, JVal> obj;
    const JVal* get(const char* k) const {
        if (type != Obj) return nullptr;
        auto it = obj.find(k); return it == obj.end() ? nullptr : &it->second;
    }
};
struct Parser {
    const char* p; const char* end; bool ok = true;
    void ws() { while (p < end && (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r')) p++; }
    bool eat(char c) { ws(); if (p < end && *p == c) { p++; return true; } return false; }
    JVal value() {
        ws(); JVal v;
        if (p >= end) { ok = false; return v; }
        if (*p == '{') { p++; v.type = JVal::Obj;
            if (eat('}')) return v;
            while (ok) { JVal k = value();
                if (k.type != JVal::Str || !eat(':')) { ok = false; break; }
                v.obj[k.str] = value();
                if (eat('}')) break;
                if (!eat(',')) { ok = false; break; } }
            return v; }
        if (*p == '[') { p++; v.type = JVal::Arr;
            if (eat(']')) return v;
            while (ok) { v.arr.push_back(value());
                if (eat(']')) break;
                if (!eat(',')) { ok = false; break; } }
            return v; }
        if (*p == '"') { p++; v.type = JVal::Str;
            while (p < end && *p != '"') {
                if (*p == '\\' && p + 1 < end) p++;
                v.str += *p++; }
            if (p >= end) ok = false; else p++;
            return v; }
        if (end - p >= 4 && std::string(p, p + 4) == "true") {
            p += 4; v.type = JVal::Bool; v.boolean = true; return v; }
        if (end - p >= 5 && std::string(p, p + 5) == "false") {
            p += 5; v.type = JVal::Bool; return v; }
        if (end - p >= 4 && std::string(p, p + 4) == "null") { p += 4; return v; }
        char* e = nullptr; v.number = std::strtod(p, &e);
        if (e == p || !finite(v.number)) { ok = false; return v; }
        p = e; v.type = JVal::Num; return v;
    }
};
bool getNum(const JVal& o, const char* k, double lo, double hi, double& out) {
    const JVal* v = o.get(k);
    if (!v || v->type != JVal::Num || v->number < lo || v->number > hi) return false;
    out = v->number; return true;
}
}  // namespace

double HazeScene::phaseHG(double cosTheta, double g) {
    double d = 1 + g * g - 2 * g * clamp(cosTheta, -1, 1);
    return (1 - g * g) / std::pow(std::max(d, 1e-6), 1.5);  // 4pi omitted (gain)
}
double HazeScene::machineMultiplier() const {
    return 0.05 + 0.95 * machine_.output * machine_.warmup01;
}
int HazeScene::virtualChannel(int ch) const {
    double v = ch == 0 ? machine_.output : ch == 1 ? machine_.fan : -1;
    return v < 0 ? -1 : int(std::lround(clamp(v, 0, 1) * 255));
}
double HazeScene::densityAt(Vec3 p) const {
    if (p.y < 0 || p.y > 9) return 0;
    double amp = field_.noiseAmp * (1 - 0.6 * machine_.fan);  // fan mixes haze
    Vec3 q = mul(add(p, {timeS_ * machine_.fan * 0.15, 0, 0}), field_.noiseScale);
    double n = noise3(q, field_.seed);
    double v = field_.baseDensity * machineMultiplier() *
               std::exp(-field_.heightFalloff * p.y) * (1 + amp * (2 * n - 1));
    return std::max(0.0, v);
}
double HazeScene::beamIrradianceAt(int i, Vec3 p) const {
    if (i < 0 || i >= int(beams_.size())) return 0;
    const Beam& b = beams_[i];
    Vec3 to = sub(p, b.pos); double d = len(to);
    if (d < 1e-6) return 0;
    double cosAng = dot(mul(to, 1 / d), b.dir);
    double half = b.coneDeg * 0.5 * kPi / 180;
    double cone = smooth(std::cos(half), std::cos(half * 0.65), cosAng);
    if (cone <= 0) return 0;
    double ext = std::exp(-field_.baseDensity * machineMultiplier() * d * 0.7);
    return b.intensity * cone * ext / (1 + 0.05 * d * d);
}

bool HazeScene::setBeamCount(int n) {
    if (n < 1 || n > 16) return fail("beam count 1..16");
    static const double palette[6][3] = {{0.13, 0.83, 0.93}, {0.39, 0.40, 0.95},
        {0.93, 0.28, 0.60}, {0.98, 0.80, 0.08}, {0.20, 0.90, 0.55}, {0.65, 0.35, 0.98}};
    double angle = beams_.empty() ? 14 : beams_[0].coneDeg;
    beams_.clear();
    for (int i = 0; i < n; i++) {
        double f = n == 1 ? 0.5 : double(i) / (n - 1);
        Beam b; b.pos = {-6 + 12 * f, 6.5, -4};
        Vec3 target{6 - 12 * f, 0, 1.5};  // crossing beams
        b.dir = norm(sub(target, b.pos));
        b.coneDeg = angle;
        auto& c = palette[i % 6]; b.r = c[0]; b.g = c[1]; b.b = c[2];
        b.intensity = 1.6;
        beams_.push_back(b);
    }
    touch(); return true;
}
bool HazeScene::setBeam(int i, const Beam& b) {
    if (i < 0 || i >= int(beams_.size())) return fail("beam index");
    if (!finite(b.pos.x + b.pos.y + b.pos.z + b.dir.x + b.dir.y + b.dir.z) ||
        len(b.dir) < 1e-6 || b.coneDeg < 2 || b.coneDeg > 60 ||
        b.r < 0 || b.r > 1 || b.g < 0 || b.g > 1 || b.b < 0 || b.b > 1 ||
        b.intensity < 0 || b.intensity > 4 || b.pos.y < 0 || b.pos.y > 12)
        return fail("beam values out of range");
    beams_[i] = b; beams_[i].dir = norm(b.dir); touch(); return true;
}
bool HazeScene::setBeamAngle(double deg) {
    if (!finite(deg) || deg < 2 || deg > 60) return fail("cone angle 2..60 deg");
    for (auto& b : beams_) b.coneDeg = deg;
    touch(); return true;
}
bool HazeScene::setDensity(double sigma) {
    if (!finite(sigma) || sigma < 0 || sigma > 0.30) return fail("density 0..0.30 /m");
    field_.baseDensity = sigma; touch(); return true;
}
bool HazeScene::setField(double amp, double scale, double falloff) {
    if (!finite(amp + scale + falloff) || amp < 0 || amp > 1 || scale < 0.02 ||
        scale > 3 || falloff < 0 || falloff > 1) return fail("field values");
    field_.noiseAmp = amp; field_.noiseScale = scale; field_.heightFalloff = falloff;
    touch(); return true;
}
bool HazeScene::setCameraAngle(double yaw, double pitch) {
    if (!finite(yaw + pitch) || yaw < -60 || yaw > 60 || pitch < -30 || pitch > 45)
        return fail("camera angle range");
    camera_.yawDeg = yaw; camera_.pitchDeg = pitch; touch(); return true;
}
bool HazeScene::setQuality(int q) {
    if (q < 0 || q > 2) return fail("quality 0..2");
    quality_ = q; touch(); return true;
}
bool HazeScene::setMachine(double output, double fan) {
    if (!finite(output + fan) || output < 0 || output > 1 || fan < 0 || fan > 1)
        return fail("machine output/fan 0..1");
    machine_.output = output; machine_.fan = fan; touch(); return true;
}
bool HazeScene::tick(double dt) {
    if (!finite(dt) || dt < 0 || dt > 3600) return fail("dt 0..3600 s");
    timeS_ += dt;
    if (machine_.output > 0)  // heater warm-up toward ready
        machine_.warmup01 = clamp(machine_.warmup01 + dt / machine_.warmupSeconds, 0, 1);
    machine_.fluid01 = clamp(machine_.fluid01 - dt * machine_.output * 0.0002, 0, 1);
    touch(); return true;
}

const RenderResult& HazeScene::render() const {
    if (!dirty_) return cache_;
    const Quality& q = kQualities[quality_];
    RenderResult r; r.width = q.width; r.height = q.height; r.steps = q.steps;
    r.samplesUsed = long(q.width) * q.height * q.steps;
    double yaw = camera_.yawDeg * kPi / 180, pitch = camera_.pitchDeg * kPi / 180;
    Vec3 fwd{-std::sin(yaw) * std::cos(pitch), std::sin(pitch),
             -std::cos(yaw) * std::cos(pitch)};
    Vec3 right = norm(cross(fwd, {0, 1, 0}));
    Vec3 up = cross(right, fwd);
    double tanF = std::tan(camera_.fovDeg * 0.5 * kPi / 180);
    const double t0 = 1.0, t1 = 26.0, ds = (t1 - t0) / q.steps;
    std::uint64_t hash = 1469598103934665603ull;
    double sumLum = 0, sumT = 0, sumScatter = 0;
    r.pixels.reserve(q.width * q.height);
    for (int y = 0; y < q.height; y++) for (int x = 0; x < q.width; x++) {
        double u = (2.0 * (x + 0.5) / q.width - 1) * tanF * q.width / q.height;
        double v = (1 - 2.0 * (y + 0.5) / q.height) * tanF;
        Vec3 dir = norm(add(add(fwd, mul(right, u)), mul(up, v)));
        double L[3] = {0, 0, 0}, T = 1, scatter = 0;
        for (int s = 0; s < q.steps; s++) {  // fixed step budget ray-march
            Vec3 p = add(camera_.pos, mul(dir, t0 + (s + 0.5) * ds));
            double sigma = densityAt(p);
            if (sigma > 0) {
                Vec3 toCam = norm(sub(camera_.pos, p));
                for (int i = 0; i < int(beams_.size()); i++) {
                    double irr = beamIrradianceAt(i, p);
                    if (irr <= 0) continue;
                    double ph = phaseHG(dot(beams_[i].dir, toCam));
                    double w = T * 0.85 * sigma * irr * ph * ds * 18.0;  // additive
                    L[0] += w * beams_[i].r; L[1] += w * beams_[i].g;
                    L[2] += w * beams_[i].b; scatter += w;
                }
                T *= std::exp(-sigma * ds);  // Beer-Lambert transmittance
            }
        }
        // Floor pool: beam axis/floor ellipse approx, attenuated by haze.
        if (dir.y < -1e-4) {
            double tf = -camera_.pos.y / dir.y;
            if (tf > t0 && tf < t1) {
                Vec3 p = add(camera_.pos, mul(dir, tf));
                double tfT = std::exp(-densityAt(mul(add(camera_.pos, p), 0.5)) * tf);
                for (auto& b : beams_) {
                    if (b.dir.y > -1e-4) continue;
                    double ta = -b.pos.y / b.dir.y;
                    Vec3 c = add(b.pos, mul(b.dir, ta));
                    double rad = std::max(0.2, std::tan(b.coneDeg * 0.5 * kPi / 180) * ta);
                    double d2 = (p.x - c.x) * (p.x - c.x) + (p.z - c.z) * (p.z - c.z);
                    double pool = b.intensity * std::exp(-d2 / (rad * rad)) * 0.55 * tfT;
                    L[0] += pool * b.r; L[1] += pool * b.g; L[2] += pool * b.b;
                }
                L[0] += 0.03 * T; L[1] += 0.035 * T; L[2] += 0.05 * T;  // floor base
            }
        }
        double bg = 0.02 + 0.03 * clamp(dir.y + 0.4, 0, 1);  // dark backdrop
        int rgb[3];
        for (int c = 0; c < 3; c++) {
            double toned = 1 - std::exp(-(L[c] + bg * T));
            rgb[c] = int(std::lround(clamp(toned, 0, 1) * 255));
            hash ^= std::uint64_t(rgb[c]); hash *= 1099511628211ull;
        }
        char buf[8]; std::snprintf(buf, sizeof buf, "#%02x%02x%02x", rgb[0], rgb[1], rgb[2]);
        r.pixels.emplace_back(buf);
        double lum = (0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2]) / 255;
        sumLum += lum; r.maxLuminance = std::max(r.maxLuminance, lum);
        sumT += T; sumScatter += scatter;
    }
    int n = q.width * q.height;
    r.meanLuminance = sumLum / n; r.meanTransmittance = sumT / n;
    r.beamVisibility = sumScatter / n;
    char hb[20]; std::snprintf(hb, sizeof hb, "%016llx", (unsigned long long)hash);
    r.checksum = hb;
    cache_ = std::move(r); dirty_ = false;
    return cache_;
}

std::string HazeScene::saveJson() const {
    std::string s = "{\"kind\":\"lumen-haze\",\"version\":1,\"quality\":" +
        std::to_string(quality_) + ",\"density\":" + num(field_.baseDensity) +
        ",\"noiseAmp\":" + num(field_.noiseAmp) + ",\"noiseScale\":" +
        num(field_.noiseScale) + ",\"heightFalloff\":" + num(field_.heightFalloff) +
        ",\"seed\":" + std::to_string(field_.seed) + ",\"camera\":{\"yaw\":" +
        num(camera_.yawDeg) + ",\"pitch\":" + num(camera_.pitchDeg) +
        "},\"machine\":{\"output\":" + num(machine_.output) + ",\"fan\":" +
        num(machine_.fan) + ",\"warmup01\":" + num(machine_.warmup01) +
        ",\"fluid01\":" + num(machine_.fluid01) + "},\"beams\":[";
    for (size_t i = 0; i < beams_.size(); i++) {
        auto& b = beams_[i];
        if (i) s += ",";
        s += "{\"pos\":[" + num(b.pos.x) + "," + num(b.pos.y) + "," + num(b.pos.z) +
             "],\"dir\":[" + num(b.dir.x) + "," + num(b.dir.y) + "," + num(b.dir.z) +
             "],\"coneDeg\":" + num(b.coneDeg) + ",\"color\":[" + num(b.r) + "," +
             num(b.g) + "," + num(b.b) + "],\"intensity\":" + num(b.intensity) + "}";
    }
    return s + "]}";
}
bool HazeScene::loadJson(const std::string& json) {
    Parser ps{json.data(), json.data() + json.size()};
    JVal root = ps.value(); ps.ws();
    if (!ps.ok || ps.p != ps.end || root.type != JVal::Obj)
        return fail("invalid JSON");
    const JVal* kind = root.get("kind");
    if (!kind || kind->type != JVal::Str || kind->str != "lumen-haze")
        return fail("not a lumen-haze document");
    HazeScene tmp = *this;  // atomic: validate into copy, commit at end
    double v;
    if (!getNum(root, "quality", 0, 2, v) || v != int(v)) return fail("quality");
    tmp.quality_ = int(v);
    if (!getNum(root, "density", 0, 0.30, tmp.field_.baseDensity) ||
        !getNum(root, "noiseAmp", 0, 1, tmp.field_.noiseAmp) ||
        !getNum(root, "noiseScale", 0.02, 3, tmp.field_.noiseScale) ||
        !getNum(root, "heightFalloff", 0, 1, tmp.field_.heightFalloff) ||
        !getNum(root, "seed", 0, 4e9, v)) return fail("field values");
    tmp.field_.seed = std::uint32_t(v);
    const JVal* cam = root.get("camera"); const JVal* mac = root.get("machine");
    const JVal* beams = root.get("beams");
    if (!cam || !mac || !beams || beams->type != JVal::Arr ||
        beams->arr.empty() || beams->arr.size() > 16) return fail("sections");
    if (!getNum(*cam, "yaw", -60, 60, tmp.camera_.yawDeg) ||
        !getNum(*cam, "pitch", -30, 45, tmp.camera_.pitchDeg) ||
        !getNum(*mac, "output", 0, 1, tmp.machine_.output) ||
        !getNum(*mac, "fan", 0, 1, tmp.machine_.fan) ||
        !getNum(*mac, "warmup01", 0, 1, tmp.machine_.warmup01) ||
        !getNum(*mac, "fluid01", 0, 1, tmp.machine_.fluid01))
        return fail("camera/machine values");
    tmp.beams_.clear();
    for (auto& bj : beams->arr) {
        Beam b; const JVal* pos = bj.get("pos"); const JVal* dir = bj.get("dir");
        const JVal* col = bj.get("color");
        auto vec = [](const JVal* a, double lo, double hi, double out[3]) {
            if (!a || a->type != JVal::Arr || a->arr.size() != 3) return false;
            for (int i = 0; i < 3; i++) {
                if (a->arr[i].type != JVal::Num || a->arr[i].number < lo ||
                    a->arr[i].number > hi) return false;
                out[i] = a->arr[i].number; }
            return true; };
        double p3[3], d3[3], c3[3];
        if (!vec(pos, -30, 30, p3) || !vec(dir, -1, 1, d3) || !vec(col, 0, 1, c3) ||
            !getNum(bj, "coneDeg", 2, 60, b.coneDeg) ||
            !getNum(bj, "intensity", 0, 4, b.intensity) || p3[1] < 0 || p3[1] > 12)
            return fail("beam values");
        b.pos = {p3[0], p3[1], p3[2]}; b.dir = {d3[0], d3[1], d3[2]};
        if (len(b.dir) < 1e-6) return fail("beam direction");
        b.dir = norm(b.dir); b.r = c3[0]; b.g = c3[1]; b.b = c3[2];
        tmp.beams_.push_back(b);
    }
    *this = tmp; touch(); return true;
}
std::string HazeScene::stateJson() const {
    const RenderResult& r = render();
    std::string s = "{\"beamCount\":" + std::to_string(beams_.size()) +
        ",\"beamAngleDeg\":" + num(beamAngleDeg()) + ",\"density\":" +
        num(field_.baseDensity) + ",\"noiseAmp\":" + num(field_.noiseAmp) +
        ",\"heightFalloff\":" + num(field_.heightFalloff) + ",\"cameraYaw\":" +
        num(camera_.yawDeg) + ",\"cameraPitch\":" + num(camera_.pitchDeg) +
        ",\"quality\":" + std::to_string(quality_) + ",\"qualityName\":\"" +
        kQualities[quality_].name + "\",\"steps\":" + std::to_string(r.steps) +
        ",\"samplesUsed\":" + std::to_string(r.samplesUsed) +
        ",\"previewW\":" + std::to_string(r.width) + ",\"previewH\":" +
        std::to_string(r.height) + ",\"checksum\":\"" + r.checksum +
        "\",\"meanLuminance\":" + num(r.meanLuminance) + ",\"maxLuminance\":" +
        num(r.maxLuminance) + ",\"meanTransmittance\":" + num(r.meanTransmittance) +
        ",\"beamVisibility\":" + num(r.beamVisibility) + ",\"machine\":{\"output\":" +
        num(machine_.output) + ",\"fan\":" + num(machine_.fan) + ",\"warmup01\":" +
        num(machine_.warmup01) + ",\"fluid01\":" + num(machine_.fluid01) +
        ",\"virtualChannels\":[" + std::to_string(virtualChannel(0)) + "," +
        std::to_string(virtualChannel(1)) + "]},\"beams\":[";
    for (size_t i = 0; i < beams_.size(); i++) {
        auto& b = beams_[i];
        if (i) s += ",";
        char col[8]; std::snprintf(col, sizeof col, "#%02x%02x%02x",
            int(b.r * 255), int(b.g * 255), int(b.b * 255));
        s += "{\"pos\":[" + num(b.pos.x) + "," + num(b.pos.y) + "," + num(b.pos.z) +
             "],\"coneDeg\":" + num(b.coneDeg) + ",\"color\":\"" + col +
             "\",\"intensity\":" + num(b.intensity) + "}";
    }
    s += "],\"pixels\":[";
    for (size_t i = 0; i < r.pixels.size(); i++) {
        if (i) s += ",";
        s += "\"" + r.pixels[i] + "\"";
    }
    return s + "],\"disclaimer\":\"CPU ray-march, single scattering, demo/"
               "virtual only: no GPU, no photometry, no DMX output\"}";
}
}  // namespace lumen::haze

namespace {
struct Box { lumen::haze::HazeScene scene; std::string buf; };
Box* box(void* h) { return static_cast<Box*>(h); }
const char* ret(Box* b, std::string s) { b->buf = std::move(s); return b->buf.c_str(); }
}  // namespace
extern "C" {
void* lumen_haze_create_demo() { return new Box(); }
void lumen_haze_destroy(void* h) { delete box(h); }
const char* lumen_haze_state_json(void* h) { return h ? ret(box(h), box(h)->scene.stateJson()) : "{}"; }
const char* lumen_haze_last_error(void* h) { return h ? box(h)->scene.lastError().c_str() : ""; }
const char* lumen_haze_save(void* h) { return h ? ret(box(h), box(h)->scene.saveJson()) : ""; }
int lumen_haze_load(void* h, const char* j) { return h && j && box(h)->scene.loadJson(j); }
int lumen_haze_set_beam_count(void* h, int n) { return h && box(h)->scene.setBeamCount(n); }
int lumen_haze_set_beam_angle(void* h, double d) { return h && box(h)->scene.setBeamAngle(d); }
int lumen_haze_set_density(void* h, double d) { return h && box(h)->scene.setDensity(d); }
int lumen_haze_set_camera_angle(void* h, double y, double p) { return h && box(h)->scene.setCameraAngle(y, p); }
int lumen_haze_set_quality(void* h, int q) { return h && box(h)->scene.setQuality(q); }
int lumen_haze_set_machine(void* h, double o, double f) { return h && box(h)->scene.setMachine(o, f); }
int lumen_haze_tick(void* h, double dt) { return h && box(h)->scene.tick(dt); }
}

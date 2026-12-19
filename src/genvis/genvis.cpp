// LUMEN genvis — deterministic generative visuals, SIMULATED audio only.
// CPU raster, seeded; no real audio input, no DMX/network output.
#include "lumen/genvis/genvis.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <utility>

namespace lumen::genvis {
namespace {
constexpr double kPi = 3.14159265358979323846;
double clampd(double v, double lo, double hi) {
    return std::max(lo, std::min(hi, v));
}
double frac(double v) { return v - std::floor(v); }
// SplitMix64-style deterministic hash -> [0,1)
double hash01(uint64_t x) {
    x += 0x9e3779b97f4a7c15ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    x ^= x >> 31;
    return (x >> 11) * (1.0 / 9007199254740992.0);
}
struct Rgb { double r, g, b; };
Rgb hsv(double h, double s, double v) {
    h = frac(h) * 6.0;
    int i = int(std::floor(h));
    double f = h - i, p = v * (1 - s), q = v * (1 - s * f),
           t = v * (1 - s * (1 - f));
    switch (i % 6) {
        case 0: return {v, t, p}; case 1: return {q, v, p};
        case 2: return {p, v, t}; case 3: return {p, q, v};
        case 4: return {t, p, v}; default: return {v, p, q};
    }
}
// palette: base hue, hue spread, saturation
const double kPalettes[kPaletteCount][3] = {
    {0.66, 0.22, 0.85},  // Photon indigo->cyan
    {0.02, 0.13, 0.90},  // Ember
    {0.78, 0.20, 0.88},  // Ultraviolet
    {0.38, 0.10, 0.70},  // Mint mono
};
Rgb palColor(const Params& p, const Derived& d, double v, double value) {
    const auto& pal = kPalettes[std::clamp(p.palette, 0, kPaletteCount - 1)];
    return hsv(pal[0] + pal[1] * frac(v) + d.hue, pal[2],
               clampd(value, 0.0, 1.0));
}
void put(Frame& f, int x, int y, Rgb c, double gain) {
    if (x < 0 || y < 0 || x >= f.width || y >= f.height) return;
    size_t i = (size_t(y) * f.width + x) * 3;
    auto ch = [&](double v) {
        return uint8_t(clampd(v * gain, 0.0, 1.0) * 255.0 + 0.5);
    };
    f.rgb[i] = ch(c.r); f.rgb[i + 1] = ch(c.g); f.rgb[i + 2] = ch(c.b);
}
void add(Frame& f, int x, int y, Rgb c, double gain) {
    if (x < 0 || y < 0 || x >= f.width || y >= f.height) return;
    size_t i = (size_t(y) * f.width + x) * 3;
    auto ch = [&](uint8_t cur, double v) {
        return uint8_t(clampd(cur / 255.0 + v * gain, 0.0, 1.0) * 255.0 + 0.5);
    };
    f.rgb[i] = ch(f.rgb[i], c.r); f.rgb[i + 1] = ch(f.rgb[i + 1], c.g);
    f.rgb[i + 2] = ch(f.rgb[i + 2], c.b);
}
Frame blank(int w, int h) {
    Frame f; f.width = w; f.height = h; f.rgb.assign(size_t(w) * h * 3, 0);
    return f;
}
std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if (uint8_t(c) < 0x20) { char b[8]; std::snprintf(b, 8, "\\u%04x", c); o += b; }
        else o += c;
    }
    return o;
}
std::string num(double v) {
    char b[40]; std::snprintf(b, sizeof b, "%.6g", v); return b;
}
}  // namespace

const char* sceneName(Scene s) {
    switch (s) {
        case Scene::Particles: return "particles";
        case Scene::Ribbon: return "ribbon";
        case Scene::Spectrum: return "spectrum";
        case Scene::Tunnel: return "tunnel";
        case Scene::PlasmaFlow: return "plasma";
    }
    return "particles";
}
bool sceneFromName(const std::string& n, Scene& out) {
    for (int i = 0; i < kSceneCount; ++i)
        if (n == sceneName(Scene(i))) { out = Scene(i); return true; }
    return false;
}
const char* paletteName(int id) {
    static const char* names[kPaletteCount] = {"Photon", "Ember",
                                               "Ultraviolet", "Mint"};
    return (id >= 0 && id < kPaletteCount) ? names[id] : "?";
}

bool Params::valid(std::string& why) const {
    auto bad = [&](const char* m) { why = m; return false; };
    if (!(speed >= 0 && speed <= 3)) return bad("speed out of range 0..3");
    if (!(scale >= 0.2 && scale <= 3)) return bad("scale out of range 0.2..3");
    if (!(hueShift >= 0 && hueShift <= 1)) return bad("hueShift out of range 0..1");
    if (!(reactivity >= 0 && reactivity <= 2)) return bad("reactivity out of range 0..2");
    if (!(brightness >= 0 && brightness <= 1.5)) return bad("brightness out of range 0..1.5");
    if (palette < 0 || palette >= kPaletteCount) return bad("palette out of range");
    if (particles < 0 || particles > 100000) return bad("particles out of range");
    return true;
}
int Params::effectiveParticles() const {
    return std::clamp(particles, 0, kMaxParticles);
}

Bands simulatedBands(double t, double bpm) {
    // Deterministic SIMULATED spectrum: beat-synced bass, wandering
    // mid/high. This is not audio analysis; there is no audio input.
    double beat = frac(t * bpm / 60.0);
    Bands b;
    b.bass = clampd(std::exp(-beat * 4.0) * 0.9 +
                    0.15 * (0.5 + 0.5 * std::sin(t * 0.7)), 0, 1);
    b.mid = clampd(0.45 + 0.35 * std::sin(t * 1.7 + 1.3) *
                              std::sin(t * 0.43), 0, 1);
    b.high = clampd(0.35 + 0.35 * std::sin(t * 3.1 + 4.0) *
                               std::sin(t * 0.9 + 2.0), 0, 1);
    b.level = clampd(0.5 * b.bass + 0.3 * b.mid + 0.2 * b.high, 0, 1);
    return b;
}

Derived derive(const Params& p, const Bands& b, double beatPulse) {
    double r = p.reactivity;
    Derived d;
    d.scale = p.scale * (1.0 + r * 0.6 * clampd(b.bass, 0, 1));
    d.hue = p.hueShift + r * 0.08 * clampd(b.mid, 0, 1);
    d.speed = p.speed * (1.0 + r * 0.8 * clampd(b.high, 0, 1));
    d.burst = r * clampd(beatPulse, 0, 1);
    d.glow = 0.25 * r * clampd(b.level, 0, 1) + 0.35 * d.burst;
    return d;
}

uint64_t Frame::checksum() const {
    uint64_t h = 1469598103934665603ull;
    for (uint8_t c : rgb) { h ^= c; h *= 1099511628211ull; }
    return h;
}
std::string Frame::checksumHex() const {
    char b[20]; std::snprintf(b, sizeof b, "%016llx",
                              (unsigned long long)checksum());
    return b;
}
std::string Frame::hexAt(int x, int y) const {
    if (x < 0 || y < 0 || x >= width || y >= height) return "#000000";
    size_t i = (size_t(y) * width + x) * 3;
    char b[10];
    std::snprintf(b, sizeof b, "#%02x%02x%02x", rgb[i], rgb[i + 1], rgb[i + 2]);
    return b;
}
Frame blendFrames(const Frame& a, const Frame& b, double alpha) {
    alpha = clampd(alpha, 0, 1);
    Frame f = a;
    if (b.rgb.size() != a.rgb.size()) return f;
    for (size_t i = 0; i < f.rgb.size(); ++i)
        f.rgb[i] = uint8_t(a.rgb[i] * (1 - alpha) + b.rgb[i] * alpha + 0.5);
    return f;
}

Frame renderScene(Scene s, const Params& p, const Bands& bands,
                  double beatPulse, double t, int w, int h) {
    w = std::clamp(w, 8, 256); h = std::clamp(h, 8, 256);
    Derived d = derive(p, bands, beatPulse);
    double tt = t * std::max(0.0, d.speed);
    double gain = p.brightness * (0.75 + d.glow);
    Frame f = blank(w, h);
    // Dark backdrop gradient (all scenes).
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            put(f, x, y, palColor(p, d, double(x) / w, 0.05 + 0.05 * y / h), 1.0);

    if (s == Scene::Particles) {
        int n = p.effectiveParticles();  // perf guard: fixed budget
        for (int i = 0; i < n; ++i) {
            uint64_t base = uint64_t(p.seed) * 1000003ull + uint64_t(i) * 97ull;
            double a0 = hash01(base + 1) * 2 * kPi;
            double rad = 0.08 + 0.42 * hash01(base + 2);
            double spin = (0.15 + 0.5 * hash01(base + 3)) *
                          (hash01(base + 4) < 0.5 ? -1 : 1);
            double ang = a0 + tt * spin;
            double rr = rad * d.scale * (1.0 + 0.35 * d.burst) *
                        (0.85 + 0.15 * std::sin(tt * 2 + i));
            double cx = 0.5 + rr * std::cos(ang) * (double(h) / w) * 1.6;
            double cy = 0.5 + rr * std::sin(ang);
            int px = int(cx * w), py = int(cy * h);
            int sz = hash01(base + 5) < 0.18 ? 1 : 0;
            Rgb c = palColor(p, d, hash01(base + 6), 0.95);
            for (int dy = -sz; dy <= sz; ++dy)
                for (int dx = -sz; dx <= sz; ++dx)
                    add(f, px + dx, py + dy, c, gain * (dx || dy ? 0.35 : 0.9));
        }
    } else if (s == Scene::Ribbon) {
        for (int x = 0; x < w; ++x) {
            double u = double(x) / (w - 1);
            double amp = (0.10 + 0.30 * bands.level + 0.12 * d.burst) * d.scale;
            double cy = 0.5 + amp * std::sin(u * 6.28 * 2 * d.scale + tt * 3) *
                                  std::sin(u * kPi);
            double cy2 = 0.5 + amp * 0.6 *
                         std::sin(u * 6.28 * 3 * d.scale - tt * 2.2 + 1.7) *
                         std::sin(u * kPi);
            for (int y = 0; y < h; ++y) {
                double v = double(y) / (h - 1);
                double g1 = std::exp(-std::pow((v - cy) * h / 2.2, 2));
                double g2 = std::exp(-std::pow((v - cy2) * h / 2.2, 2));
                if (g1 > 0.02) add(f, x, y, palColor(p, d, u, 1), gain * g1);
                if (g2 > 0.02) add(f, x, y, palColor(p, d, u + 0.5, 1), gain * g2 * 0.7);
            }
        }
    } else if (s == Scene::Spectrum) {
        const int bars = 24;
        for (int i = 0; i < bars; ++i) {
            double u = double(i) / (bars - 1);
            double band = u < 0.5 ? bands.bass + (bands.mid - bands.bass) * u * 2
                                  : bands.mid + (bands.high - bands.mid) * (u - 0.5) * 2;
            double wob = 0.75 + 0.25 * std::sin(tt * 4 + i * 1.7 +
                                                hash01(p.seed + i) * 6.28);
            double height = clampd((0.08 + 0.85 * band * wob) *
                                   (0.7 + 0.3 * d.scale) +
                                   0.15 * d.burst * (1 - u), 0.02, 1.0);
            int x0 = i * w / bars, x1 = std::max(x0 + 1, (i + 1) * w / bars - 1);
            int top = int((1 - height) * (h - 1));
            for (int x = x0; x < x1; ++x)
                for (int y = top; y < h; ++y) {
                    double v = 1 - double(y) / h;
                    double seg = frac(v * 8) < 0.18 ? 0.45 : 1.0;  // LED segments
                    put(f, x, y, palColor(p, d, u * 0.8 + v * 0.3, 0.25 + 0.75 * v),
                        gain * seg);
                }
        }
    } else if (s == Scene::Tunnel) {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                double dx = (double(x) / w - 0.5) * (double(w) / h);
                double dy = double(y) / h - 0.5;
                double r = std::sqrt(dx * dx + dy * dy) + 1e-6;
                double ang = std::atan2(dy, dx);
                double fold = std::abs(frac(ang / (kPi / 3)) - 0.5) * 2;  // kaleido x6
                double rings = 0.5 + 0.5 * std::sin(
                    (1.0 / (r * d.scale + 0.08)) * 2.2 - tt * 4 +
                    fold * 3 + d.burst * 2);
                double spokes = 0.5 + 0.5 * std::sin(fold * 9 + tt);
                double v = std::pow(rings * (0.45 + 0.55 * spokes), 1.6) *
                           clampd(1.2 - r, 0.15, 1);
                put(f, x, y, palColor(p, d, r * 0.7 + fold * 0.2, v), gain);
            }
    } else {  // PlasmaFlow
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                double u = double(x) / w, v = double(y) / h;
                double flow = 0.35 * std::sin(v * 9 * d.scale + tt * 1.3) +
                              0.25 * d.burst * std::sin(u * 12 - tt * 3);
                double pl = std::sin((u + flow * 0.3) * 11 * d.scale + tt * 1.8) +
                            std::sin((v - flow * 0.2) * 13 * d.scale - tt * 1.4) +
                            std::sin((u + v) * 8 * d.scale + tt) +
                            std::sin(std::sqrt(std::pow(u - 0.5, 2) +
                                               std::pow(v - 0.5, 2)) *
                                     18 * d.scale - tt * 2.4);
                double n = pl / 4 * 0.5 + 0.5;
                put(f, x, y, palColor(p, d, n, 0.15 + 0.85 * std::pow(n, 1.5)),
                    gain);
            }
    }
    return f;
}

// ---------------------------------------------------------------- engine
Engine::Engine() {
    auto mk = [&](const char* name, Scene sc, Params pr) {
        presets_.push_back({name, sc, pr});
    };
    Params a; mk("Photon Particles", Scene::Particles, a);
    Params b; b.palette = 2; b.speed = 1.4; mk("UV Ribbon", Scene::Ribbon, b);
    Params c; c.reactivity = 1.6; mk("Bass Spectrum", Scene::Spectrum, c);
    Params dd; dd.palette = 1; dd.scale = 1.3; mk("Ember Tunnel", Scene::Tunnel, dd);
    Params e; e.palette = 3; e.speed = 0.7; mk("Mint Plasma", Scene::PlasmaFlow, e);
    Params g; g.seed = 7; g.particles = 400; g.reactivity = 1.8;
    mk("Burst Field", Scene::Particles, g);
}

bool Engine::setScene(Scene s, double fadeSec) {
    if (int(s) < 0 || int(s) >= kSceneCount) { error_ = "scene out of range"; return false; }
    if (!(fadeSec >= 0 && fadeSec <= 10)) { error_ = "fade out of range 0..10"; return false; }
    from_ = scene_; fromParams_ = params_; scene_ = s;
    fadeDur_ = fadeSec; fadeT_ = fadeSec > 0 ? 0 : 1;
    error_.clear(); return true;
}
bool Engine::setParams(const Params& p) {
    std::string why;
    if (!p.valid(why)) { error_ = why; return false; }
    params_ = p; error_.clear(); return true;
}
bool Engine::setBands(const Bands& b) {
    for (double v : {b.bass, b.mid, b.high, b.level})
        if (!(v >= 0 && v <= 1)) { error_ = "band out of range 0..1"; return false; }
    bands_ = b; sim_ = false; error_.clear(); return true;
}
bool Engine::setSimAudio(bool on, double bpm) {
    if (!(bpm >= 40 && bpm <= 240)) { error_ = "bpm out of range 40..240"; return false; }
    sim_ = on; bpm_ = bpm; error_.clear(); return true;
}
void Engine::triggerBeat(double strength) {
    pulse_ = clampd(std::max(pulse_, strength), 0, 1);
}
void Engine::tick(double dt) {
    if (!(dt > 0) || dt > 5) return;
    time_ += dt;
    pulse_ *= std::exp(-dt * 5.0);            // beat pulse envelope decay
    if (pulse_ < 0.001) pulse_ = 0;
    if (fadeT_ < 1 && fadeDur_ > 0)
        fadeT_ = clampd(fadeT_ + dt / fadeDur_, 0, 1);
    if (sim_) {
        Bands prev = bands_;
        bands_ = simulatedBands(time_, bpm_);
        // Simulated beat: bass attack crossing fires the envelope.
        if (bands_.bass > 0.75 && prev.bass <= bands_.bass)
            triggerBeat(bands_.bass);
    }
}
Frame Engine::render() const {
    Frame cur = renderScene(scene_, params_, bands_, pulse_, time_);
    if (fadeT_ >= 1) return cur;
    Frame old = renderScene(from_, fromParams_, bands_, pulse_, time_);
    double a = fadeT_ * fadeT_ * (3 - 2 * fadeT_);  // smoothstep
    return blendFrames(old, cur, a);
}
bool Engine::applyPreset(int index, double fadeSec) {
    if (index < 0 || index >= int(presets_.size())) {
        error_ = "preset index out of range"; return false;
    }
    Preset pr = presets_[index];
    if (!setScene(pr.scene, fadeSec)) return false;
    params_ = pr.params; error_.clear(); return true;
}
bool Engine::savePreset(const std::string& name) {
    if (name.empty() || name.size() > 48) { error_ = "preset name 1..48 chars"; return false; }
    for (auto& pr : presets_)
        if (pr.name == name) { error_ = "duplicate preset name"; return false; }
    if (presets_.size() >= 64) { error_ = "preset bank full (64)"; return false; }
    presets_.push_back({name, scene_, params_});
    error_.clear(); return true;
}
bool Engine::deletePreset(int index) {
    if (index < 0 || index >= int(presets_.size())) {
        error_ = "preset index out of range"; return false;
    }
    presets_.erase(presets_.begin() + index);
    error_.clear(); return true;
}

namespace {
std::string paramsJson(const Params& p) {
    return "{\"seed\":" + std::to_string(p.seed) +
           ",\"speed\":" + num(p.speed) + ",\"scale\":" + num(p.scale) +
           ",\"hueShift\":" + num(p.hueShift) +
           ",\"reactivity\":" + num(p.reactivity) +
           ",\"brightness\":" + num(p.brightness) +
           ",\"palette\":" + std::to_string(p.palette) +
           ",\"particles\":" + std::to_string(p.particles) + "}";
}
// Minimal strict JSON parser (objects/arrays/strings/numbers/bool/null).
struct JVal {
    enum T { Null, Bool, Num, Str, Arr, Obj } t = Null;
    bool b = false; double n = 0; std::string s;
    std::vector<JVal> a; std::map<std::string, JVal> o;
    const JVal* get(const char* k) const {
        if (t != Obj) return nullptr;
        auto it = o.find(k); return it == o.end() ? nullptr : &it->second;
    }
};
struct Parser {
    const char* p; const char* e; bool ok = true;
    void ws() { while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) ++p; }
    bool eat(char c) { ws(); if (p < e && *p == c) { ++p; return true; } return false; }
    JVal value() {
        ws(); JVal v;
        if (p >= e) { ok = false; return v; }
        if (*p == '{') {
            ++p; v.t = JVal::Obj;
            if (eat('}')) return v;
            while (ok) {
                JVal k = value();
                if (k.t != JVal::Str || !eat(':')) { ok = false; return v; }
                v.o[k.s] = value();
                if (eat('}')) break;
                if (!eat(',')) { ok = false; return v; }
            }
            return v;
        }
        if (*p == '[') {
            ++p; v.t = JVal::Arr;
            if (eat(']')) return v;
            while (ok) {
                v.a.push_back(value());
                if (eat(']')) break;
                if (!eat(',')) { ok = false; return v; }
            }
            return v;
        }
        if (*p == '"') {
            ++p; v.t = JVal::Str;
            while (p < e && *p != '"') {
                if (*p == '\\') {
                    ++p; if (p >= e) { ok = false; return v; }
                    v.s += (*p == 'n' ? '\n' : *p == 't' ? '\t' : *p);
                    ++p;
                } else v.s += *p++;
            }
            if (p >= e) { ok = false; return v; }
            ++p; return v;
        }
        if (e - p >= 4 && std::string(p, p + 4) == "true") { p += 4; v.t = JVal::Bool; v.b = true; return v; }
        if (e - p >= 5 && std::string(p, p + 5) == "false") { p += 5; v.t = JVal::Bool; return v; }
        if (e - p >= 4 && std::string(p, p + 4) == "null") { p += 4; return v; }
        char* end = nullptr;
        v.n = std::strtod(p, &end);
        if (end == p) { ok = false; return v; }
        p = end; v.t = JVal::Num; return v;
    }
};
bool readParams(const JVal& j, Params& out, std::string& why) {
    Params p;
    auto getd = [&](const char* k, double& dst) {
        const JVal* v = j.get(k);
        if (!v || v->t != JVal::Num) { why = std::string("missing/invalid ") + k; return false; }
        dst = v->n; return true;
    };
    double seed, palette, particles;
    if (!getd("seed", seed) || !getd("speed", p.speed) ||
        !getd("scale", p.scale) || !getd("hueShift", p.hueShift) ||
        !getd("reactivity", p.reactivity) ||
        !getd("brightness", p.brightness) || !getd("palette", palette) ||
        !getd("particles", particles)) return false;
    if (seed < 0 || seed > 4294967295.0 || seed != std::floor(seed) ||
        palette != std::floor(palette) || particles != std::floor(particles)) {
        why = "seed/palette/particles must be integers"; return false;
    }
    p.seed = uint32_t(seed); p.palette = int(palette);
    p.particles = int(particles);
    if (!p.valid(why)) return false;
    out = p; return true;
}
}  // namespace

std::string Engine::saveJson() const {
    std::string o = "{\"format\":\"lumen-genvis\",\"version\":1,\"scene\":\"" +
                    std::string(sceneName(scene_)) + "\",\"params\":" +
                    paramsJson(params_) + ",\"presets\":[";
    for (size_t i = 0; i < presets_.size(); ++i) {
        if (i) o += ",";
        o += "{\"name\":\"" + esc(presets_[i].name) + "\",\"scene\":\"" +
             sceneName(presets_[i].scene) + "\",\"params\":" +
             paramsJson(presets_[i].params) + "}";
    }
    return o + "]}";
}

bool Engine::loadJson(const std::string& json) {
    Parser ps{json.data(), json.data() + json.size()};
    JVal root = ps.value(); ps.ws();
    auto fail = [&](const std::string& m) { error_ = m; return false; };
    if (!ps.ok || ps.p != ps.e || root.t != JVal::Obj)
        return fail("malformed JSON");
    const JVal* fmt = root.get("format");
    if (!fmt || fmt->t != JVal::Str || fmt->s != "lumen-genvis")
        return fail("bad format tag");
    const JVal* ver = root.get("version");
    if (!ver || ver->t != JVal::Num || ver->n != 1)
        return fail("unsupported version");
    const JVal* sc = root.get("scene");
    Scene newScene;
    if (!sc || sc->t != JVal::Str || !sceneFromName(sc->s, newScene))
        return fail("unknown scene");
    const JVal* pr = root.get("params");
    Params newParams; std::string why;
    if (!pr || !readParams(*pr, newParams, why)) return fail(why);
    const JVal* bank = root.get("presets");
    if (!bank || bank->t != JVal::Arr || bank->a.empty() || bank->a.size() > 64)
        return fail("preset bank must have 1..64 entries");
    std::vector<Preset> newPresets;
    for (const JVal& item : bank->a) {
        const JVal* nm = item.get("name");
        const JVal* isc = item.get("scene");
        const JVal* ipr = item.get("params");
        Preset preset;
        if (!nm || nm->t != JVal::Str || nm->s.empty() || nm->s.size() > 48)
            return fail("bad preset name");
        for (auto& q : newPresets)
            if (q.name == nm->s) return fail("duplicate preset name");
        if (!isc || isc->t != JVal::Str ||
            !sceneFromName(isc->s, preset.scene))
            return fail("unknown preset scene");
        if (!ipr || !readParams(*ipr, preset.params, why)) return fail(why);
        preset.name = nm->s;
        newPresets.push_back(preset);
    }
    // Atomic: everything validated before any state changes.
    scene_ = from_ = newScene; params_ = fromParams_ = newParams;
    presets_ = std::move(newPresets); fadeT_ = 1; fadeDur_ = 0;
    error_.clear(); return true;
}

std::string Engine::stateJson() const {
    Frame f = render();
    Derived d = derived();
    std::string o = "{\"scene\":\"" + std::string(sceneName(scene_)) +
        "\",\"sceneIndex\":" + std::to_string(int(scene_)) +
        ",\"fromScene\":\"" + sceneName(from_) +
        "\",\"fade\":" + num(fadeT_) + ",\"time\":" + num(time_) +
        ",\"beatPulse\":" + num(pulse_) +
        ",\"simAudio\":" + (sim_ ? "true" : "false") +
        ",\"bpm\":" + num(bpm_) +
        ",\"bands\":{\"bass\":" + num(bands_.bass) +
        ",\"mid\":" + num(bands_.mid) + ",\"high\":" + num(bands_.high) +
        ",\"level\":" + num(bands_.level) + "}" +
        ",\"derived\":{\"scale\":" + num(d.scale) + ",\"hue\":" + num(d.hue) +
        ",\"speed\":" + num(d.speed) + ",\"burst\":" + num(d.burst) +
        ",\"glow\":" + num(d.glow) + "}" +
        ",\"params\":" + paramsJson(params_) +
        ",\"effectiveParticles\":" + std::to_string(params_.effectiveParticles()) +
        ",\"particleBudget\":" + std::to_string(kMaxParticles) +
        ",\"scenes\":[";
    for (int i = 0; i < kSceneCount; ++i) {
        if (i) o += ",";
        o += "\"" + std::string(sceneName(Scene(i))) + "\"";
    }
    o += "],\"palettes\":[";
    for (int i = 0; i < kPaletteCount; ++i) {
        if (i) o += ",";
        o += "\"" + std::string(paletteName(i)) + "\"";
    }
    o += "],\"presets\":[";
    for (size_t i = 0; i < presets_.size(); ++i) {
        if (i) o += ",";
        o += "{\"name\":\"" + esc(presets_[i].name) + "\",\"scene\":\"" +
             sceneName(presets_[i].scene) + "\"}";
    }
    o += "],\"frameW\":" + std::to_string(f.width) +
         ",\"frameH\":" + std::to_string(f.height) +
         ",\"checksum\":\"" + f.checksumHex() + "\",\"frame\":[";
    for (int y = 0; y < f.height; ++y)
        for (int x = 0; x < f.width; ++x) {
            if (x || y) o += ",";
            o += "\"" + f.hexAt(x, y) + "\"";
        }
    o += "]}";
    stateCache_ = o;
    return o;
}
}  // namespace lumen::genvis

using lumen::genvis::Engine;
using lumen::genvis::Params;
using lumen::genvis::Scene;
static Engine* eng(void* p) { return static_cast<Engine*>(p); }

extern "C" {
void* lumen_genvis_create_demo() { return new Engine(); }
void lumen_genvis_destroy(void* p) { delete eng(p); }
const char* lumen_genvis_state_json(void* p) {
    // stateJson caches into the engine; return its stable buffer.
    static thread_local std::string hold;
    hold = p ? eng(p)->stateJson() : "{}";
    return hold.c_str();
}
const char* lumen_genvis_last_error(void* p) {
    return p ? eng(p)->lastError().c_str() : "no engine";
}
const char* lumen_genvis_save(void* p) {
    static thread_local std::string hold;
    hold = p ? eng(p)->saveJson() : "";
    return hold.c_str();
}
int lumen_genvis_load(void* p, const char* json) {
    return (p && json && eng(p)->loadJson(json)) ? 1 : 0;
}
int lumen_genvis_set_scene(void* p, int scene, double fadeSec) {
    return (p && eng(p)->setScene(Scene(scene), fadeSec)) ? 1 : 0;
}
int lumen_genvis_set_param(void* p, int which, double value) {
    if (!p) return 0;
    Params pr = eng(p)->params();
    switch (which) {
        case 0: pr.speed = value; break;
        case 1: pr.scale = value; break;
        case 2: pr.hueShift = value; break;
        case 3: pr.reactivity = value; break;
        case 4: pr.brightness = value; break;
        case 5: pr.palette = int(value); break;
        case 6: pr.particles = int(value); break;
        case 7: pr.seed = uint32_t(value < 0 ? 0 : value); break;
        default: return 0;
    }
    return eng(p)->setParams(pr) ? 1 : 0;
}
int lumen_genvis_set_bands(void* p, double bass, double mid, double high) {
    if (!p) return 0;
    double level = 0.5 * bass + 0.3 * mid + 0.2 * high;
    return eng(p)->setBands({bass, mid, high, level}) ? 1 : 0;
}
int lumen_genvis_set_sim(void* p, int on, double bpm) {
    return (p && eng(p)->setSimAudio(on != 0, bpm)) ? 1 : 0;
}
void lumen_genvis_beat(void* p, double strength) {
    if (p) eng(p)->triggerBeat(strength);
}
void lumen_genvis_tick(void* p, double dt) { if (p) eng(p)->tick(dt); }
int lumen_genvis_apply_preset(void* p, int index, double fadeSec) {
    return (p && eng(p)->applyPreset(index, fadeSec)) ? 1 : 0;
}
int lumen_genvis_save_preset(void* p, const char* name) {
    return (p && name && eng(p)->savePreset(name)) ? 1 : 0;
}
int lumen_genvis_delete_preset(void* p, int index) {
    return (p && eng(p)->deletePreset(index)) ? 1 : 0;
}
}  // extern "C"

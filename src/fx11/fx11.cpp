// LUMEN fx11 implementation — see include/lumen/fx11/fx11.hpp.
#include "lumen/fx11/fx11.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <limits>
#include <map>
#include <numeric>
#include <sstream>

namespace lumen::fx11 {
namespace {
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
bool finite(double v) noexcept { return std::isfinite(v); }
double clamp01(double v) noexcept {
    return finite(v) ? std::clamp(v, 0.0, 1.0) : v;
}
std::string lower(std::string_view s) {
    std::string o(s);
    for (char& c : o) c = static_cast<char>(std::tolower((unsigned char)c));
    return o;
}
bool containsCi(std::string_view hay, std::string_view needle) {
    return !needle.empty() &&
           lower(hay).find(lower(needle)) != std::string::npos;
}
std::string fmt(double v) {
    std::ostringstream o;
    o << std::setprecision(4) << std::defaultfloat << v;
    return o.str();
}
std::string fmt17(double v) {
    std::ostringstream o;
    o << std::setprecision(17) << v;
    return o.str();
}
std::string quote(const std::string& s) {
    std::string o = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') o += '\\';
        o += c;
    }
    return o + '"';
}
std::vector<std::string> tokens(std::string_view line, bool& ok) {
    std::vector<std::string> out;
    ok = true;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && std::isspace((unsigned char)line[i])) ++i;
        if (i >= line.size() || line[i] == '#') break;
        std::string tok;
        if (line[i] == '"') {
            ++i;
            bool closed = false;
            while (i < line.size()) {
                if (line[i] == '\\' && i + 1 < line.size()) {
                    tok += line[i + 1];
                    i += 2;
                } else if (line[i] == '"') {
                    closed = true;
                    ++i;
                    break;
                } else tok += line[i++];
            }
            if (!closed) { ok = false; return out; }
        } else {
            while (i < line.size() && !std::isspace((unsigned char)line[i]))
                tok += line[i++];
        }
        out.push_back(std::move(tok));
    }
    return out;
}
bool parseNum(const std::string& s, double& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    out = std::strtod(s.c_str(), &end);
    return end != s.c_str() && *end == '\0' && finite(out);
}
bool parseInt(const std::string& s, long long& out) {
    double d;
    if (!parseNum(s, d) || std::floor(d) != d || d < -4e18 || d > 4e18)
        return false;
    out = static_cast<long long>(d);
    return true;
}
std::vector<std::string> linesOf(std::string_view text) {
    std::vector<std::string> out;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        auto nl = text.find('\n', pos);
        if (nl == std::string_view::npos) {
            out.emplace_back(text.substr(pos));
            break;
        }
        out.emplace_back(text.substr(pos, nl - pos));
        pos = nl + 1;
    }
    return out;
}
bool usable(const fx9::BakedShow9& b) noexcept {
    return b.fixtureCount > 0 && !b.attributes.empty() && b.fps > 0 &&
           finite(b.fps) && b.frameCount >= 0 &&
           b.frames.size() ==
               static_cast<std::size_t>(b.frameCount) * b.cells();
}
bool sameShape(const fx9::BakedShow9& a, const fx9::BakedShow9& b) noexcept {
    return a.fixtureCount == b.fixtureCount && a.attributes == b.attributes &&
           std::abs(a.fps - b.fps) < 1e-9;
}
fx9::BakedShow9 rebuild(const fx9::BakedShow9& src,
                        std::vector<double> frames) {
    return fx9::makeBake(src.fixtureCount, src.attributes, src.fps,
                         std::move(frames));
}
// Mean dimmer of one frame (NaN cells skipped); falls back to the mean of
// all driven cells when there is no dimmer column. 0 when nothing driven.
double frameMean(const fx9::BakedShow9& b, int f, int dimCol) noexcept {
    const std::size_t cols = b.attributes.size();
    const auto frame = b.frame(f);
    double sum = 0;
    long long n = 0;
    if (dimCol >= 0) {
        for (int fx = 0; fx < b.fixtureCount; ++fx) {
            const double v = frame[std::size_t(fx) * cols + std::size_t(dimCol)];
            if (finite(v)) { sum += v; ++n; }
        }
    } else {
        for (double v : frame)
            if (finite(v)) { sum += v; ++n; }
    }
    return n ? sum / double(n) : 0.0;
}
// Mean |delta| between two frames over cells driven in either
// (NaN<->value counts as a full 1.0 move). 0 when no cell is driven.
double frameDelta(const fx9::BakedShow9& b, int f0, int f1) noexcept {
    const std::size_t cells = b.cells();
    if (!cells) return 0;
    const auto a = b.frame(f0), c = b.frame(f1);
    double sum = 0;
    long long n = 0;
    for (std::size_t i = 0; i < cells; ++i) {
        const bool fa = finite(a[i]), fc = finite(c[i]);
        if (!fa && !fc) continue;
        sum += (fa && fc) ? std::abs(a[i] - c[i]) : 1.0;
        ++n;
    }
    return n ? sum / double(n) : 0.0;
}
} // namespace

// ---------------------------------------------------------------- blending
std::string_view blendModeName(BlendMode11 m) noexcept {
    switch (m) {
        case BlendMode11::Htp: return "htp";
        case BlendMode11::Ltp: return "ltp";
        case BlendMode11::Add: return "add";
        case BlendMode11::Subtract: return "subtract";
        case BlendMode11::Multiply: return "multiply";
        case BlendMode11::Screen: return "screen";
        case BlendMode11::Average: return "average";
        case BlendMode11::Difference: return "difference";
        case BlendMode11::Overlay: return "overlay";
        case BlendMode11::Min: return "min";
    }
    return "htp";
}
bool blendModeFromName(std::string_view name, BlendMode11& out) noexcept {
    const std::string n = lower(name);
    for (auto m : {BlendMode11::Htp, BlendMode11::Ltp, BlendMode11::Add,
                   BlendMode11::Subtract, BlendMode11::Multiply,
                   BlendMode11::Screen, BlendMode11::Average,
                   BlendMode11::Difference, BlendMode11::Overlay,
                   BlendMode11::Min})
        if (n == blendModeName(m)) { out = m; return true; }
    if (n == "highest") { out = BlendMode11::Htp; return true; }
    if (n == "latest" || n == "replace") { out = BlendMode11::Ltp; return true; }
    return false;
}
std::string_view fadeCurveName(FadeCurve11 c) noexcept {
    switch (c) {
        case FadeCurve11::Linear: return "linear";
        case FadeCurve11::Smooth: return "smooth";
        case FadeCurve11::EaseIn: return "ease-in";
        case FadeCurve11::EaseOut: return "ease-out";
        case FadeCurve11::Step: return "step";
    }
    return "smooth";
}
bool fadeCurveFromName(std::string_view name, FadeCurve11& out) noexcept {
    const std::string n = lower(name);
    for (auto c : {FadeCurve11::Linear, FadeCurve11::Smooth,
                   FadeCurve11::EaseIn, FadeCurve11::EaseOut,
                   FadeCurve11::Step})
        if (n == fadeCurveName(c)) { out = c; return true; }
    return false;
}
double fadeWeight11(FadeCurve11 curve, double t) noexcept {
    if (!finite(t)) return 0;
    t = std::clamp(t, 0.0, 1.0);
    switch (curve) {
        case FadeCurve11::Linear: return t;
        case FadeCurve11::Smooth: return t * t * t * (t * (t * 6 - 15) + 10);
        case FadeCurve11::EaseIn: return t * t;
        case FadeCurve11::EaseOut: return 1 - (1 - t) * (1 - t);
        case FadeCurve11::Step: return t < 0.5 ? 0.0 : 1.0;
    }
    return t;
}
std::vector<Issue> validateBlendConfig(const BlendConfig11& cfg) {
    std::vector<Issue> issues;
    if (!finite(cfg.mix) || cfg.mix < 0 || cfg.mix > 1)
        issues.push_back({true, "blend mix must be in [0,1]"});
    std::vector<AttributeId> seen;
    for (const auto& [a, m] : cfg.perAttribute) {
        (void)m;
        if (std::find(seen.begin(), seen.end(), a) != seen.end())
            issues.push_back({false, "duplicate per-attribute blend override"});
        seen.push_back(a);
    }
    return issues;
}
BlendMode11 blendModeFor(const BlendConfig11& cfg, AttributeId a) noexcept {
    for (const auto& [id, m] : cfg.perAttribute)
        if (id == a) return m;
    return cfg.mode;
}
double blendValue11(double a, double b, BlendMode11 mode, double mix,
                    bool clamp) noexcept {
    if (!finite(mix) || mix <= 0) return a;
    mix = std::min(mix, 1.0);
    if (mix >= 1 && (mode == BlendMode11::Ltp || mode == BlendMode11::Average))
        return clamp ? clamp01(b) : b;
    if (!finite(a)) return finite(b) ? (clamp ? clamp01(b) : b) : kNaN;
    if (!finite(b)) return a;
    double full;  // result at mix == 1
    switch (mode) {
        case BlendMode11::Htp: full = std::max(a, b); break;
        case BlendMode11::Min: full = std::min(a, b); break;
        case BlendMode11::Ltp:
        case BlendMode11::Average: full = b; break;
        case BlendMode11::Add: full = a + b; break;
        case BlendMode11::Subtract: full = a - b; break;
        case BlendMode11::Multiply: full = a * b; break;
        case BlendMode11::Screen: full = 1 - (1 - a) * (1 - b); break;
        case BlendMode11::Difference: full = std::abs(a - b); break;
        case BlendMode11::Overlay:
            full = a < 0.5 ? 2 * a * b : 1 - 2 * (1 - a) * (1 - b);
            break;
        default: full = b; break;
    }
    const double r = a + mix * (full - a);
    return clamp ? clamp01(r) : r;
}
BlenderResult11 cookBlender(std::span<const AttributeId> attributes,
                            const BlendConfig11& cfg) {
    BlenderResult11 res;
    res.issues = validateBlendConfig(cfg);
    if (attributes.empty())
        res.issues.push_back({true, "blender needs at least one attribute"});
    if (fx2::hasErrors(res.issues)) return res;
    res.blender.cfg_ = cfg;
    res.blender.attrs_.assign(attributes.begin(), attributes.end());
    res.blender.modes_.reserve(attributes.size());
    for (auto a : attributes) res.blender.modes_.push_back(blendModeFor(cfg, a));
    res.ok = true;
    return res;
}
void Blender11::apply(std::span<const double> a, std::span<const double> b,
                      std::span<double> out) const noexcept {
    const std::size_t cols = attrs_.size();
    if (!cols) return;
    const std::size_t n = std::min({a.size(), b.size(), out.size()});
    for (std::size_t i = 0; i < n; ++i)
        out[i] = blendValue11(a[i], b[i], modes_[i % cols], cfg_.mix,
                              cfg_.clamp01);
}
void Blender11::applyCrossfade(std::span<const double> a,
                               std::span<const double> b, double t,
                               std::span<double> out) const noexcept {
    const std::size_t cols = attrs_.size();
    if (!cols) return;
    const double w = fadeWeight11(cfg_.curve, t);
    const std::size_t n = std::min({a.size(), b.size(), out.size()});
    for (std::size_t i = 0; i < n; ++i)
        out[i] = blendValue11(a[i], b[i], modes_[i % cols], w, cfg_.clamp01);
}
BlendResult11 blendBakes(const fx9::BakedShow9& a, const fx9::BakedShow9& b,
                         const BlendConfig11& cfg, int offsetFrames,
                         bool loopB) {
    BlendResult11 res;
    if (!usable(a) || !usable(b)) {
        res.issues.push_back({true, "blend needs two usable bakes"});
        return res;
    }
    if (!sameShape(a, b)) {
        res.issues.push_back(
            {true, "blend shape mismatch (fixtures/attributes/fps)"});
        return res;
    }
    auto cooked = cookBlender(a.attributes, cfg);
    res.issues = cooked.issues;
    if (!cooked.ok) return res;
    std::vector<double> frames = a.frames;
    const std::size_t cells = a.cells();
    for (int f = 0; f < a.frameCount; ++f) {
        long long bf = static_cast<long long>(f) - offsetFrames;
        if (loopB && b.frameCount > 0) {
            bf %= b.frameCount;
            if (bf < 0) bf += b.frameCount;
        }
        if (bf < 0 || bf >= b.frameCount) continue;  // a passes through
        cooked.blender.apply(
            std::span<const double>(a.frames).subspan(
                static_cast<std::size_t>(f) * cells, cells),
            b.frame(static_cast<int>(bf)),
            std::span<double>(frames).subspan(
                static_cast<std::size_t>(f) * cells, cells));
    }
    res.baked = rebuild(a, std::move(frames));
    res.ok = true;
    return res;
}
BlendResult11 crossfadeBakes(const fx9::BakedShow9& a,
                             const fx9::BakedShow9& b, int fadeFrames,
                             const BlendConfig11& cfg) {
    BlendResult11 res;
    if (!usable(a) || !usable(b) || a.frameCount == 0 || b.frameCount == 0) {
        res.issues.push_back({true, "crossfade needs two non-empty bakes"});
        return res;
    }
    if (!sameShape(a, b)) {
        res.issues.push_back(
            {true, "crossfade shape mismatch (fixtures/attributes/fps)"});
        return res;
    }
    auto cooked = cookBlender(a.attributes, cfg);
    res.issues = cooked.issues;
    if (!cooked.ok) return res;
    const int fade = std::clamp(fadeFrames, 0,
                                std::min(a.frameCount, b.frameCount));
    const int total = a.frameCount + b.frameCount - fade;
    const std::size_t cells = a.cells();
    std::vector<double> frames(static_cast<std::size_t>(total) * cells, kNaN);
    for (int f = 0; f < total; ++f) {
        auto out = std::span<double>(frames).subspan(
            static_cast<std::size_t>(f) * cells, cells);
        const int aOnly = a.frameCount - fade;
        if (f < aOnly) {
            auto src = a.frame(f);
            std::copy(src.begin(), src.end(), out.begin());
        } else if (f >= a.frameCount) {
            auto src = b.frame(f - aOnly);
            std::copy(src.begin(), src.end(), out.begin());
        } else {
            const int k = f - aOnly;  // 0..fade-1
            const double t = double(k + 1) / double(fade + 1);
            // Crossfade weight replaces mix; mode still applies per column.
            BlendConfig11 shaped = cfg;
            shaped.mix = 1.0;
            auto bl = cookBlender(a.attributes, shaped);
            bl.blender.applyCrossfade(a.frame(f), b.frame(k), t, out);
        }
    }
    res.baked = rebuild(a, std::move(frames));
    res.ok = true;
    return res;
}
BlendResult11 compositeLayers(std::span<const BakeLayer11> layers) {
    BlendResult11 res;
    if (layers.size() > kMaxLayers)
        res.issues.push_back({true, "too many layers"});
    const BakeLayer11* base = nullptr;
    for (const auto& l : layers)
        if (l.enabled && usable(l.baked)) { base = &l; break; }
    if (!base || fx2::hasErrors(res.issues)) {
        res.issues.push_back({true, "no enabled usable base layer"});
        return res;
    }
    fx9::BakedShow9 acc = base->baked;
    bool pastBase = false;
    for (const auto& l : layers) {
        if (!l.enabled) continue;
        if (!pastBase) {
            if (&l == base) pastBase = true;
            continue;
        }
        if (!usable(l.baked) || !sameShape(acc, l.baked)) {
            res.issues.push_back(
                {false, "layer '" + l.name + "' skipped: shape mismatch"});
            continue;
        }
        auto step = blendBakes(acc, l.baked, l.blend, l.offsetFrames, l.loop);
        if (!step.ok) {
            res.issues.insert(res.issues.end(), step.issues.begin(),
                              step.issues.end());
            continue;
        }
        acc = std::move(step.baked);
    }
    res.baked = std::move(acc);
    res.ok = true;
    return res;
}
std::vector<std::pair<std::string, BlendConfig11>> factoryBlendPresets() {
    using M = BlendMode11;
    auto per = [](std::initializer_list<std::pair<AttributeId, M>> v) {
        return std::vector<std::pair<AttributeId, M>>(v);
    };
    BlendConfig11 htp;  // dimmer HTP, everything else latest
    htp.mode = M::Ltp;
    htp.perAttribute = per({{attr::Dimmer, M::Htp}, {attr::Strobe, M::Htp}});
    BlendConfig11 add;
    add.mode = M::Add; add.mix = 0.8;
    add.perAttribute = per({{attr::Pan, M::Ltp}, {attr::Tilt, M::Ltp},
                            {attr::Gobo, M::Ltp}, {attr::ColorWheel, M::Ltp}});
    BlendConfig11 screen;
    screen.mode = M::Screen; screen.mix = 0.7;
    BlendConfig11 gentle;
    gentle.mode = M::Average; gentle.mix = 0.5;
    gentle.curve = FadeCurve11::Smooth;
    BlendConfig11 multiply;
    multiply.mode = M::Multiply; multiply.mix = 0.85;
    BlendConfig11 overlay;
    overlay.mode = M::Overlay; overlay.mix = 0.6;
    overlay.perAttribute = per({{attr::Dimmer, M::Htp}});
    return {{"HTP Stack", htp}, {"Additive Wash", add},
            {"Screen Glow", screen}, {"Gentle Average", gentle},
            {"Multiply Mask", multiply}, {"Colour Overlay", overlay}};
}
bool blendPresetByName(std::string_view name, BlendConfig11& out) {
    for (auto& [n, cfg] : factoryBlendPresets())
        if (lower(n) == lower(name)) { out = cfg; return true; }
    return false;
}

// ---------------------------------------------------------- timeline surgery
fx9::BakedShow9 trimBake(const fx9::BakedShow9& baked, int startFrame,
                         int frameCount) {
    if (!usable(baked) || frameCount <= 0) return {};
    const int start = std::clamp(startFrame, 0, baked.frameCount);
    const int count = std::min(frameCount, baked.frameCount - start);
    if (count <= 0) return {};
    const std::size_t cells = baked.cells();
    return rebuild(baked,
                   std::vector<double>(
                       baked.frames.begin() + std::size_t(start) * cells,
                       baked.frames.begin() +
                           std::size_t(start + count) * cells));
}
fx9::BakedShow9 trimBakeSec(const fx9::BakedShow9& baked, double startSec,
                            double durSec) {
    if (!usable(baked) || !finite(startSec) || !finite(durSec) || durSec <= 0)
        return {};
    return trimBake(baked, int(std::llround(startSec * baked.fps)),
                    int(std::llround(durSec * baked.fps)));
}
fx9::BakedShow9 concatBakes(std::span<const fx9::BakedShow9> bakes) {
    const fx9::BakedShow9* first = nullptr;
    for (const auto& b : bakes)
        if (usable(b) && b.frameCount > 0) { first = &b; break; }
    if (!first) return {};
    std::vector<double> frames;
    for (const auto& b : bakes) {
        if (!usable(b) || !sameShape(*first, b)) continue;
        frames.insert(frames.end(), b.frames.begin(), b.frames.end());
    }
    return rebuild(*first, std::move(frames));
}
fx9::BakedShow9 insertBake(const fx9::BakedShow9& base,
                           const fx9::BakedShow9& insert, int atFrame,
                           InsertMode11 mode) {
    if (!usable(base) || !usable(insert) || !sameShape(base, insert) ||
        insert.frameCount == 0)
        return {};
    const std::size_t cells = base.cells();
    const int at = std::clamp(atFrame, 0, base.frameCount);
    if (mode == InsertMode11::InsertShift) {
        std::vector<double> frames;
        frames.reserve(base.frames.size() + insert.frames.size());
        frames.insert(frames.end(), base.frames.begin(),
                      base.frames.begin() + std::size_t(at) * cells);
        frames.insert(frames.end(), insert.frames.begin(),
                      insert.frames.end());
        frames.insert(frames.end(),
                      base.frames.begin() + std::size_t(at) * cells,
                      base.frames.end());
        return rebuild(base, std::move(frames));
    }
    const int total = std::max(base.frameCount, at + insert.frameCount);
    std::vector<double> frames(std::size_t(total) * cells, kNaN);
    std::copy(base.frames.begin(), base.frames.end(), frames.begin());
    std::copy(insert.frames.begin(), insert.frames.end(),
              frames.begin() + std::size_t(at) * cells);
    return rebuild(base, std::move(frames));
}
std::pair<fx9::BakedShow9, fx9::BakedShow9> splitBake(
    const fx9::BakedShow9& baked, int atFrame) {
    if (!usable(baked)) return {};
    const int at = std::clamp(atFrame, 0, baked.frameCount);
    fx9::BakedShow9 head = at > 0 ? trimBake(baked, 0, at) : fx9::BakedShow9{};
    fx9::BakedShow9 tail = at < baked.frameCount
                               ? trimBake(baked, at, baked.frameCount - at)
                               : fx9::BakedShow9{};
    // Keep shape metadata on an empty side so callers can still concat.
    if (head.fixtureCount == 0 && baked.frameCount > 0)
        head = rebuild(baked, {});
    if (tail.fixtureCount == 0 && baked.frameCount > 0)
        tail = rebuild(baked, {});
    return {std::move(head), std::move(tail)};
}
fx9::BakedShow9 loopBake(const fx9::BakedShow9& baked, int repeats,
                         int seamCrossfadeFrames) {
    if (!usable(baked) || baked.frameCount == 0 || repeats < 1) return {};
    if (repeats == 1) return baked;
    if (seamCrossfadeFrames <= 0) {
        std::vector<fx9::BakedShow9> parts;
        parts.reserve(static_cast<std::size_t>(repeats));
        for (int i = 0; i < repeats; ++i) parts.push_back(baked);
        return concatBakes(parts);
    }
    fx9::BakedShow9 acc = baked;
    BlendConfig11 cfg;
    cfg.mode = BlendMode11::Ltp;
    cfg.curve = FadeCurve11::Smooth;
    for (int i = 1; i < repeats; ++i) {
        auto step = crossfadeBakes(acc, baked, seamCrossfadeFrames, cfg);
        if (!step.ok) return {};
        acc = std::move(step.baked);
    }
    return acc;
}
fx9::BakedShow9 freezeFrame(const fx9::BakedShow9& baked, int frame,
                            int durationFrames) {
    if (!usable(baked) || baked.frameCount == 0 || durationFrames <= 0)
        return {};
    const int f = std::clamp(frame, 0, baked.frameCount - 1);
    const std::size_t cells = baked.cells();
    std::vector<double> frames(std::size_t(durationFrames) * cells);
    for (int i = 0; i < durationFrames; ++i)
        std::copy_n(baked.frames.begin() + std::size_t(f) * cells, cells,
                    frames.begin() + std::size_t(i) * cells);
    return rebuild(baked, std::move(frames));
}
std::vector<Issue> validateWarp(std::span<const TimeWarpPoint11> points) {
    std::vector<Issue> issues;
    if (points.size() < 2) {
        issues.push_back({true, "time warp needs at least two points"});
        return issues;
    }
    for (std::size_t i = 0; i < points.size(); ++i) {
        if (!finite(points[i].inSec) || !finite(points[i].outSec))
            issues.push_back({true, "time warp point is not finite"});
        if (i && (points[i].inSec <= points[i - 1].inSec ||
                  points[i].outSec <= points[i - 1].outSec))
            issues.push_back(
                {true, "time warp points must strictly increase"});
    }
    return issues;
}
namespace {
// Sample `baked` at fractional frame position into out[cells]: linear for
// continuous attributes, hold-earlier for discrete; NaN-aware.
void sampleAt(const fx9::BakedShow9& baked, double pos,
              std::span<double> out) noexcept {
    const std::size_t cols = baked.attributes.size();
    const int last = baked.frameCount - 1;
    pos = std::clamp(pos, 0.0, double(last));
    const int f0 = int(std::floor(pos));
    const int f1 = std::min(f0 + 1, last);
    const double t = pos - f0;
    const auto a = baked.frame(f0), b = baked.frame(f1);
    for (std::size_t i = 0; i < out.size() && i < a.size(); ++i) {
        const bool discrete =
            fx10::isDiscreteAttr10(baked.attributes[i % cols]);
        if (discrete || t <= 0 || f0 == f1) { out[i] = a[i]; continue; }
        if (!finite(a[i]) && !finite(b[i])) out[i] = kNaN;
        else if (!finite(a[i])) out[i] = b[i];
        else if (!finite(b[i])) out[i] = a[i];
        else out[i] = a[i] + t * (b[i] - a[i]);
    }
}
} // namespace
fx9::BakedShow9 warpBake(const fx9::BakedShow9& baked,
                         std::span<const TimeWarpPoint11> points) {
    if (!usable(baked) || baked.frameCount == 0 ||
        fx2::hasErrors(validateWarp(points)))
        return {};
    const double outDur = points.back().outSec;
    if (outDur <= 0) return {};
    const int outFrames =
        std::max(1, int(std::llround(outDur * baked.fps)));
    const std::size_t cells = baked.cells();
    std::vector<double> frames(std::size_t(outFrames) * cells, kNaN);
    for (int f = 0; f < outFrames; ++f) {
        const double outT = f / baked.fps;
        double inT;
        if (outT <= points.front().outSec) inT = points.front().inSec;
        else if (outT >= points.back().outSec) inT = points.back().inSec;
        else {
            inT = points.back().inSec;
            for (std::size_t i = 1; i < points.size(); ++i) {
                if (outT <= points[i].outSec) {
                    const double span =
                        points[i].outSec - points[i - 1].outSec;
                    const double u =
                        span > 0 ? (outT - points[i - 1].outSec) / span : 0;
                    inT = points[i - 1].inSec +
                          u * (points[i].inSec - points[i - 1].inSec);
                    break;
                }
            }
        }
        sampleAt(baked, inT * baked.fps,
                 std::span<double>(frames).subspan(
                     std::size_t(f) * cells, cells));
    }
    return rebuild(baked, std::move(frames));
}
fx9::BakedShow9 resampleBake(const fx9::BakedShow9& baked, double newFps) {
    if (!usable(baked) || baked.frameCount == 0 || !finite(newFps) ||
        newFps <= 0 || newFps > 240)
        return {};
    if (std::abs(newFps - baked.fps) < 1e-9) return baked;
    const double dur = baked.frameCount / baked.fps;
    const int outFrames = std::max(1, int(std::llround(dur * newFps)));
    const std::size_t cells = baked.cells();
    std::vector<double> frames(std::size_t(outFrames) * cells, kNaN);
    for (int f = 0; f < outFrames; ++f)
        sampleAt(baked, (f / newFps) * baked.fps,
                 std::span<double>(frames).subspan(
                     std::size_t(f) * cells, cells));
    return fx9::makeBake(baked.fixtureCount, baked.attributes, newFps,
                         std::move(frames));
}

// --------------------------------------------------------- markers/segments
std::string_view markerKindName(MarkerKind11 k) noexcept {
    switch (k) {
        case MarkerKind11::Onset: return "onset";
        case MarkerKind11::SceneCut: return "scene-cut";
        case MarkerKind11::Peak: return "peak";
        case MarkerKind11::Valley: return "valley";
        case MarkerKind11::Beat: return "beat";
        case MarkerKind11::Manual: return "manual";
    }
    return "manual";
}
bool markerKindFromName(std::string_view name, MarkerKind11& out) noexcept {
    const std::string n = lower(name);
    for (auto k : {MarkerKind11::Onset, MarkerKind11::SceneCut,
                   MarkerKind11::Peak, MarkerKind11::Valley,
                   MarkerKind11::Beat, MarkerKind11::Manual})
        if (n == markerKindName(k)) { out = k; return true; }
    return false;
}
std::vector<Marker11> detectMarkers(const fx9::BakedShow9& baked,
                                    const MarkerConfig11& cfg) {
    std::vector<Marker11> candidates;
    if (!usable(baked) || baked.frameCount < 2) return candidates;
    const int dimCol = baked.attrColumn(attr::Dimmer);
    std::vector<double> mean(static_cast<std::size_t>(baked.frameCount));
    for (int f = 0; f < baked.frameCount; ++f)
        mean[static_cast<std::size_t>(f)] = frameMean(baked, f, dimCol);
    for (int f = 1; f < baked.frameCount; ++f) {
        const double d = frameDelta(baked, f - 1, f);
        if (d >= cfg.onsetThreshold) {
            Marker11 m;
            m.frame = f;
            m.timeSec = f / baked.fps;
            m.kind = d >= cfg.sceneCutThreshold ? MarkerKind11::SceneCut
                                                : MarkerKind11::Onset;
            m.strength = clamp01(d);
            candidates.push_back(m);
        }
    }
    if (cfg.includePeaks) {
        const int win = std::max(1, int(std::llround(0.25 * baked.fps)));
        for (int f = 1; f + 1 < baked.frameCount; ++f) {
            const double v = mean[static_cast<std::size_t>(f)];
            double lo = v, hi = v;
            for (int g = std::max(0, f - win);
                 g <= std::min(baked.frameCount - 1, f + win); ++g) {
                lo = std::min(lo, mean[static_cast<std::size_t>(g)]);
                hi = std::max(hi, mean[static_cast<std::size_t>(g)]);
            }
            const bool isPeak = v >= hi - 1e-12 && v - lo >= cfg.peakProminence &&
                                v >= mean[static_cast<std::size_t>(f - 1)] &&
                                v > mean[static_cast<std::size_t>(f + 1)];
            const bool isValley = v <= lo + 1e-12 &&
                                  hi - v >= cfg.peakProminence &&
                                  v <= mean[static_cast<std::size_t>(f - 1)] &&
                                  v < mean[static_cast<std::size_t>(f + 1)];
            if (isPeak || isValley) {
                Marker11 m;
                m.frame = f;
                m.timeSec = f / baked.fps;
                m.kind = isPeak ? MarkerKind11::Peak : MarkerKind11::Valley;
                m.strength = clamp01(isPeak ? v - lo : hi - v);
                candidates.push_back(m);
            }
        }
    }
    // Strongest-first acceptance under the min-gap rule (deterministic
    // tie-break: earlier frame, then kind), then back to time order.
    // Onsets/scene cuts are structural: they outrank peaks/valleys inside
    // the min-gap window (a plateau edge is both, and the cut is the
    // musically useful marker). Within a family, strongest wins.
    auto family = [](MarkerKind11 k) {
        return (k == MarkerKind11::Onset || k == MarkerKind11::SceneCut)
                   ? 0 : 1;
    };
    std::sort(candidates.begin(), candidates.end(),
              [&](const Marker11& a, const Marker11& b) {
                  if (family(a.kind) != family(b.kind))
                      return family(a.kind) < family(b.kind);
                  if (a.strength != b.strength) return a.strength > b.strength;
                  if (a.frame != b.frame) return a.frame < b.frame;
                  return int(a.kind) < int(b.kind);
              });
    const int gapFrames =
        std::max(0, int(std::llround(cfg.minGapSec * baked.fps)));
    std::vector<Marker11> accepted;
    for (const auto& c : candidates) {
        bool clash = false;
        for (const auto& a : accepted)
            if (std::abs(a.frame - c.frame) <= gapFrames && gapFrames > 0)
                clash = true;
        if (!clash) accepted.push_back(c);
        if (int(accepted.size()) >= std::max(0, cfg.maxMarkers)) break;
    }
    std::sort(accepted.begin(), accepted.end(),
              [](const Marker11& a, const Marker11& b) {
                  if (a.frame != b.frame) return a.frame < b.frame;
                  return int(a.kind) < int(b.kind);
              });
    return accepted;
}
std::vector<Marker11> quantizeMarkers(std::span<const Marker11> markers,
                                      double bpm, double offsetSec,
                                      int subdiv, double fps) {
    std::vector<Marker11> out(markers.begin(), markers.end());
    std::sort(out.begin(), out.end(), [](const Marker11& a, const Marker11& b) {
        return a.timeSec < b.timeSec;
    });
    if (!finite(bpm) || bpm <= 0 || subdiv < 1) return out;
    const double step = 60.0 / bpm / subdiv;
    std::map<std::pair<long long, int>, Marker11> merged;
    for (auto m : out) {
        const long long idx =
            std::llround((m.timeSec - offsetSec) / step);
        m.timeSec = offsetSec + double(idx) * step;
        if (m.timeSec < 0) m.timeSec = 0;
        if (fps > 0) m.frame = int(std::llround(m.timeSec * fps));
        auto key = std::make_pair(idx, int(m.kind));
        auto it = merged.find(key);
        if (it == merged.end() || m.strength > it->second.strength)
            merged[key] = m;
    }
    out.clear();
    for (auto& [k, m] : merged) out.push_back(m);
    std::sort(out.begin(), out.end(), [](const Marker11& a, const Marker11& b) {
        if (a.timeSec != b.timeSec) return a.timeSec < b.timeSec;
        return int(a.kind) < int(b.kind);
    });
    return out;
}
std::vector<Marker11> beatGridMarkers(double durationSec, double bpm,
                                      double offsetSec, int beatsPerBar,
                                      double fps) {
    std::vector<Marker11> out;
    if (!finite(durationSec) || durationSec <= 0 || !finite(bpm) || bpm <= 0 ||
        beatsPerBar < 1)
        return out;
    const double beat = 60.0 / bpm;
    for (long long i = 0;; ++i) {
        const double t = offsetSec + double(i) * beat;
        if (t > durationSec + 1e-9) break;
        if (t < 0) continue;
        Marker11 m;
        m.timeSec = t;
        m.frame = fps > 0 ? int(std::llround(t * fps)) : 0;
        m.kind = MarkerKind11::Beat;
        m.strength = (i % beatsPerBar == 0) ? 1.0 : 0.5;
        m.label = std::to_string(i / beatsPerBar + 1) + "." +
                  std::to_string(i % beatsPerBar + 1);
        out.push_back(m);
        if (out.size() >= kMaxMarkers) break;
    }
    return out;
}
std::string_view segmentKindName(SegmentKind11 k) noexcept {
    switch (k) {
        case SegmentKind11::Blackout: return "blackout";
        case SegmentKind11::Low: return "low";
        case SegmentKind11::Static: return "static";
        case SegmentKind11::Build: return "build";
        case SegmentKind11::Peak: return "peak";
        case SegmentKind11::Drop: return "drop";
        case SegmentKind11::Dynamic: return "dynamic";
    }
    return "static";
}
namespace {
Segment11 measureSegment(const fx9::BakedShow9& baked, int start, int end) {
    Segment11 s;
    s.startFrame = start;
    s.endFrame = end;
    s.startSec = baked.fps > 0 ? start / baked.fps : 0;
    s.endSec = baked.fps > 0 ? end / baked.fps : 0;
    const int dimCol = baked.attrColumn(attr::Dimmer);
    double sum = 0, peak = 0, firstSum = 0, secondSum = 0, deltaSum = 0;
    long long n = 0, firstN = 0, secondN = 0, deltaN = 0;
    const int mid = start + (end - start) / 2;
    for (int f = start; f < end; ++f) {
        const double m = frameMean(baked, f, dimCol);
        sum += m;
        ++n;
        if (f < mid || end - start < 2) { firstSum += m; ++firstN; }
        else { secondSum += m; ++secondN; }
        if (dimCol >= 0)
            for (int fx = 0; fx < baked.fixtureCount; ++fx) {
                const double v = baked.at(f, fx, dimCol);
                if (finite(v)) peak = std::max(peak, v);
            }
        else peak = std::max(peak, m);
        if (f > start) { deltaSum += frameDelta(baked, f - 1, f); ++deltaN; }
    }
    s.meanDimmer = n ? sum / double(n) : 0;
    s.peakDimmer = peak;
    s.meanDelta = deltaN ? deltaSum / double(deltaN) : 0;
    s.trend = (firstN && secondN)
                  ? secondSum / double(secondN) - firstSum / double(firstN)
                  : 0;
    // Colour of just this slice.
    if (end > start) {
        auto slice = trimBake(baked, start, end - start);
        auto cs = colourStats(slice);
        s.dominantHueDeg = cs.dominantHueDeg;
        s.meanSaturation = cs.meanSaturation;
    }
    if (s.peakDimmer < 0.02) s.kind = SegmentKind11::Blackout;
    else if (s.meanDimmer < 0.15) s.kind = SegmentKind11::Low;
    else if (s.trend >= 0.2) s.kind = SegmentKind11::Build;
    else if (s.trend <= -0.2) s.kind = SegmentKind11::Drop;
    else if (s.meanDimmer >= 0.7) s.kind = SegmentKind11::Peak;
    else if (s.meanDelta >= 0.08) s.kind = SegmentKind11::Dynamic;
    else s.kind = SegmentKind11::Static;
    s.label = std::string(segmentKindName(s.kind));
    return s;
}
} // namespace
std::vector<Segment11> segmentBake(const fx9::BakedShow9& baked,
                                   std::span<const Marker11> markers) {
    std::vector<Segment11> out;
    if (!usable(baked) || baked.frameCount == 0) return out;
    std::vector<int> cuts{0};
    for (const auto& m : markers)
        if (m.frame > 0 && m.frame < baked.frameCount) cuts.push_back(m.frame);
    std::sort(cuts.begin(), cuts.end());
    cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
    cuts.push_back(baked.frameCount);
    for (std::size_t i = 1; i < cuts.size(); ++i)
        out.push_back(measureSegment(baked, cuts[i - 1], cuts[i]));
    return out;
}
std::vector<Segment11> mergeShortSegments(std::span<const Segment11> segments,
                                          double minDurSec, double fps) {
    std::vector<Segment11> out(segments.begin(), segments.end());
    if (out.size() < 2 || minDurSec <= 0) return out;
    bool changed = true;
    while (changed && out.size() > 1) {
        changed = false;
        for (std::size_t i = 0; i < out.size(); ++i) {
            if (out[i].durationSec() >= minDurSec) continue;
            const std::size_t keep = i == 0 ? 0 : i - 1;
            const std::size_t drop = i == 0 ? 1 : i;
            Segment11& k = out[keep];
            const Segment11 d = out[drop];
            const double kd = k.durationSec(), dd = d.durationSec();
            const double tot = kd + dd;
            auto wavg = [&](double a, double b) {
                return tot > 0 ? (a * kd + b * dd) / tot : a;
            };
            k.meanDimmer = wavg(k.meanDimmer, d.meanDimmer);
            k.meanDelta = wavg(k.meanDelta, d.meanDelta);
            k.meanSaturation = wavg(k.meanSaturation, d.meanSaturation);
            k.peakDimmer = std::max(k.peakDimmer, d.peakDimmer);
            k.startFrame = std::min(k.startFrame, d.startFrame);
            k.endFrame = std::max(k.endFrame, d.endFrame);
            k.startSec = fps > 0 ? k.startFrame / fps : std::min(k.startSec, d.startSec);
            k.endSec = fps > 0 ? k.endFrame / fps : std::max(k.endSec, d.endSec);
            out.erase(out.begin() + static_cast<long>(drop));
            changed = true;
            break;
        }
    }
    return out;
}

// ------------------------------------------------------------------- colour
Hsv11 rgbToHsv11(double r, double g, double b) noexcept {
    r = clamp01(r); g = clamp01(g); b = clamp01(b);
    if (!finite(r) || !finite(g) || !finite(b)) return {};
    const double mx = std::max({r, g, b}), mn = std::min({r, g, b});
    const double d = mx - mn;
    Hsv11 hsv;
    hsv.v = mx;
    hsv.s = mx > 0 ? d / mx : 0;
    if (d <= 1e-12) { hsv.h = 0; return hsv; }
    double h;
    if (mx == r) h = 60 * std::fmod((g - b) / d, 6.0);
    else if (mx == g) h = 60 * ((b - r) / d + 2);
    else h = 60 * ((r - g) / d + 4);
    hsv.h = h < 0 ? h + 360 : h;
    return hsv;
}
std::array<double, 3> hsvToRgb11(double h, double s, double v) noexcept {
    if (!finite(h) || !finite(s) || !finite(v)) return {0, 0, 0};
    h = std::fmod(std::fmod(h, 360.0) + 360.0, 360.0);
    s = clamp01(s); v = clamp01(v);
    const double c = v * s;
    const double x = c * (1 - std::abs(std::fmod(h / 60.0, 2.0) - 1));
    const double m = v - c;
    std::array<double, 3> rgb{};
    if (h < 60) rgb = {c, x, 0};
    else if (h < 120) rgb = {x, c, 0};
    else if (h < 180) rgb = {0, c, x};
    else if (h < 240) rgb = {0, x, c};
    else if (h < 300) rgb = {x, 0, c};
    else rgb = {c, 0, x};
    return {rgb[0] + m, rgb[1] + m, rgb[2] + m};
}
namespace {
struct ColourCols { int dim, r, g, b; };
ColourCols colourCols(const fx9::BakedShow9& baked) noexcept {
    return {baked.attrColumn(attr::Dimmer), baked.attrColumn(attr::Red),
            baked.attrColumn(attr::Green), baked.attrColumn(attr::Blue)};
}
// Visit every fully-driven RGB cell: fn(r,g,b,dimmerWeight).
template <typename Fn>
void forColourCell(const fx9::BakedShow9& baked, Fn&& fn) {
    const auto c = colourCols(baked);
    if (c.r < 0 || c.g < 0 || c.b < 0) return;
    const std::size_t cols = baked.attributes.size();
    for (std::size_t base = 0; base + cols <= baked.frames.size();
         base += cols) {
        const double r = baked.frames[base + std::size_t(c.r)];
        const double g = baked.frames[base + std::size_t(c.g)];
        const double b = baked.frames[base + std::size_t(c.b)];
        if (!finite(r) || !finite(g) || !finite(b)) continue;
        double w = 1.0;
        if (c.dim >= 0) {
            const double d = baked.frames[base + std::size_t(c.dim)];
            w = finite(d) ? clamp01(d) : 0.0;
        }
        fn(clamp01(r), clamp01(g), clamp01(b), w);
    }
}
} // namespace
std::vector<PaletteEntry11> extractPalette(const fx9::BakedShow9& baked,
                                           int maxColors,
                                           int binsPerChannel) {
    std::vector<PaletteEntry11> out;
    if (!usable(baked) || maxColors < 1) return out;
    const int bins = std::clamp(binsPerChannel, 2, 16);
    struct Bucket { double w = 0, r = 0, g = 0, b = 0; long long cells = 0; };
    std::vector<Bucket> buckets(std::size_t(bins) * bins * bins);
    double totalW = 0;
    forColourCell(baked, [&](double r, double g, double b, double w) {
        if (w <= 0 || std::max({r, g, b}) < 0.05) return;
        auto idx = [&](double v) {
            return std::min(bins - 1, int(v * bins));
        };
        const int key = (idx(r) * bins + idx(g)) * bins + idx(b);
        auto& bk = buckets[std::size_t(key)];
        bk.w += w; bk.r += r * w; bk.g += g * w; bk.b += b * w;
        ++bk.cells;
        totalW += w;
    });
    if (totalW <= 0) return out;
    for (const auto& bk : buckets) {
        if (bk.w <= 0) continue;
        PaletteEntry11 e;
        e.r = bk.r / bk.w; e.g = bk.g / bk.w; e.b = bk.b / bk.w;
        const auto hsv = rgbToHsv11(e.r, e.g, e.b);
        e.hueDeg = hsv.s > 0.05 ? hsv.h : -1;
        e.weight = bk.w / totalW;
        e.cells = bk.cells;
        out.push_back(e);
    }
    std::sort(out.begin(), out.end(),
              [](const PaletteEntry11& a, const PaletteEntry11& b) {
                  if (a.weight != b.weight) return a.weight > b.weight;
                  return a.cells > b.cells;
              });
    if (int(out.size()) > maxColors) out.resize(static_cast<std::size_t>(maxColors));
    return out;
}
std::vector<double> hueHistogram(const fx9::BakedShow9& baked, int bins) {
    bins = std::clamp(bins, 1, 360);
    std::vector<double> hist(static_cast<std::size_t>(bins), 0.0);
    if (!usable(baked)) return hist;
    double total = 0;
    forColourCell(baked, [&](double r, double g, double b, double w) {
        const auto hsv = rgbToHsv11(r, g, b);
        const double vote = hsv.s * hsv.v * w;
        if (vote <= 0) return;
        int idx = int(hsv.h / 360.0 * bins);
        idx = std::clamp(idx, 0, bins - 1);
        hist[static_cast<std::size_t>(idx)] += vote;
        total += vote;
    });
    if (total > 0)
        for (auto& v : hist) v /= total;
    return hist;
}
ColourStats11 colourStats(const fx9::BakedShow9& baked) {
    ColourStats11 s;
    if (!usable(baked)) return s;
    double satSum = 0, valSum = 0, wSum = 0, colourful = 0;
    double sinSum = 0, cosSum = 0, hueW = 0;
    constexpr double kDeg = 3.14159265358979323846 / 180.0;
    forColourCell(baked, [&](double r, double g, double b, double w) {
        if (w <= 0) return;
        const auto hsv = rgbToHsv11(r, g, b);
        ++s.colourCells;
        satSum += hsv.s * w;
        valSum += hsv.v * w;
        wSum += w;
        if (hsv.s > 0.25 && hsv.v > 0.1) colourful += w;
        const double vote = hsv.s * hsv.v * w;
        if (vote > 0) {
            sinSum += std::sin(hsv.h * kDeg) * vote;
            cosSum += std::cos(hsv.h * kDeg) * vote;
            hueW += vote;
        }
    });
    if (wSum <= 0 || s.colourCells == 0) return s;
    s.hasColour = true;
    s.meanSaturation = satSum / wSum;
    s.meanValue = valSum / wSum;
    s.colourfulFraction = colourful / wSum;
    if (hueW > 0) {
        double h = std::atan2(sinSum, cosSum) / kDeg;
        if (h < 0) h += 360;
        s.dominantHueDeg = h;
        const double R = std::sqrt(sinSum * sinSum + cosSum * cosSum) / hueW;
        s.hueSpreadDeg =
            R > 1e-9 ? std::sqrt(std::max(0.0, -2 * std::log(R))) / kDeg : 180;
    }
    return s;
}
fx9::BakedShow9 saturateBake(const fx9::BakedShow9& baked, double factor) {
    if (!usable(baked) || !finite(factor) || factor < 0) return {};
    const auto c = colourCols(baked);
    std::vector<double> frames = baked.frames;
    if (c.r < 0 || c.g < 0 || c.b < 0) return rebuild(baked, std::move(frames));
    const std::size_t cols = baked.attributes.size();
    for (std::size_t base = 0; base + cols <= frames.size(); base += cols) {
        double& r = frames[base + std::size_t(c.r)];
        double& g = frames[base + std::size_t(c.g)];
        double& b = frames[base + std::size_t(c.b)];
        if (!finite(r) || !finite(g) || !finite(b)) continue;
        const double lum = 0.2126 * r + 0.7152 * g + 0.0722 * b;
        r = clamp01(lum + (r - lum) * factor);
        g = clamp01(lum + (g - lum) * factor);
        b = clamp01(lum + (b - lum) * factor);
    }
    return rebuild(baked, std::move(frames));
}
fx9::BakedShow9 tintBake(const fx9::BakedShow9& baked, double r, double g,
                         double b, double strength) {
    if (!usable(baked) || !finite(r) || !finite(g) || !finite(b) ||
        !finite(strength))
        return {};
    const double t = clamp01(strength);
    const auto c = colourCols(baked);
    std::vector<double> frames = baked.frames;
    if (c.r < 0 || c.g < 0 || c.b < 0) return rebuild(baked, std::move(frames));
    const std::size_t cols = baked.attributes.size();
    const double tr = clamp01(r), tg = clamp01(g), tb = clamp01(b);
    for (std::size_t base = 0; base + cols <= frames.size(); base += cols) {
        double& cr = frames[base + std::size_t(c.r)];
        double& cg = frames[base + std::size_t(c.g)];
        double& cb = frames[base + std::size_t(c.b)];
        if (!finite(cr) || !finite(cg) || !finite(cb)) continue;
        cr = clamp01(cr + t * (tr - cr));
        cg = clamp01(cg + t * (tg - cg));
        cb = clamp01(cb + t * (tb - cb));
    }
    return rebuild(baked, std::move(frames));
}

// ----------------------------------------------------------------- dynamics
std::vector<FrameEnergy11> frameEnergies(const fx9::BakedShow9& baked) {
    std::vector<FrameEnergy11> out;
    if (!usable(baked)) return out;
    const int dimCol = baked.attrColumn(attr::Dimmer);
    out.reserve(static_cast<std::size_t>(baked.frameCount));
    for (int f = 0; f < baked.frameCount; ++f) {
        FrameEnergy11 e;
        double sum = 0, sq = 0, peak = 0;
        long long n = 0, active = 0;
        const auto frame = baked.frame(f);
        const std::size_t cols = baked.attributes.size();
        for (int fx = 0; fx < baked.fixtureCount; ++fx) {
            double v;
            if (dimCol >= 0)
                v = frame[std::size_t(fx) * cols + std::size_t(dimCol)];
            else {
                // No dimmer: use the fixture's brightest driven cell.
                v = kNaN;
                for (std::size_t c = 0; c < cols; ++c) {
                    const double cell = frame[std::size_t(fx) * cols + c];
                    if (finite(cell)) v = finite(v) ? std::max(v, cell) : cell;
                }
            }
            if (!finite(v)) continue;
            sum += v; sq += v * v; peak = std::max(peak, v);
            if (v > 0.05) ++active;
            ++n;
        }
        if (n) {
            e.meanDimmer = sum / double(n);
            e.rms = std::sqrt(sq / double(n));
            e.peakDimmer = peak;
            e.activeFraction = double(active) / double(n);
        }
        e.deltaFromPrev = f > 0 ? frameDelta(baked, f - 1, f) : 0;
        out.push_back(e);
    }
    return out;
}
double percentile11(std::span<const double> values, double q) {
    if (values.empty() || !finite(q)) return 0;
    std::vector<double> v(values.begin(), values.end());
    std::sort(v.begin(), v.end());
    const double pos = clamp01(q) * double(v.size() - 1);
    const std::size_t lo = std::size_t(std::floor(pos));
    const std::size_t hi = std::min(lo + 1, v.size() - 1);
    return v[lo] + (pos - double(lo)) * (v[hi] - v[lo]);
}
Dynamics11 analyseDynamics(const fx9::BakedShow9& baked) {
    Dynamics11 d;
    const auto energies = frameEnergies(baked);
    if (energies.empty()) return d;
    std::vector<double> means;
    means.reserve(energies.size());
    double sum = 0, sq = 0, deltaSum = 0;
    long long quiet = 0, loud = 0;
    for (std::size_t f = 0; f < energies.size(); ++f) {
        const auto& e = energies[f];
        means.push_back(e.meanDimmer);
        sum += e.meanDimmer;
        sq += e.rms * e.rms;
        d.peakDimmer = std::max(d.peakDimmer, e.peakDimmer);
        if (e.meanDimmer < 0.05) ++quiet;
        if (e.meanDimmer > 0.8) ++loud;
        if (f > 0) {
            deltaSum += e.deltaFromPrev;
            if (e.deltaFromPrev > d.maxDelta) {
                d.maxDelta = e.deltaFromPrev;
                d.busiestFrame = int(f);
            }
        }
        if (d.quietestFrame < 0 ||
            e.meanDimmer < energies[std::size_t(d.quietestFrame)].meanDimmer)
            d.quietestFrame = int(f);
    }
    const double n = double(energies.size());
    d.meanDimmer = sum / n;
    d.rms = std::sqrt(sq / n);
    d.crestFactor = d.rms > 0 ? d.peakDimmer / d.rms : 0;
    const double p95 = percentile11(means, 0.95);
    const double p05 = percentile11(means, 0.05);
    d.dynamicRangeDb =
        (p95 > 0 && p05 > 0) ? 20 * std::log10(p95 / p05) : 0;
    d.quietFraction = double(quiet) / n;
    d.loudFraction = double(loud) / n;
    d.meanDelta = energies.size() > 1 ? deltaSum / (n - 1) : 0;
    if (d.busiestFrame < 0 && energies.size() > 1) d.busiestFrame = 1;
    return d;
}
std::string Dynamics11::summary() const {
    std::ostringstream o;
    o << "mean " << fmt(meanDimmer) << ", peak " << fmt(peakDimmer)
      << ", rms " << fmt(rms) << ", crest " << fmt(crestFactor)
      << ", range " << fmt(dynamicRangeDb) << " dB, quiet "
      << fmt(quietFraction * 100) << "%, loud " << fmt(loudFraction * 100)
      << "%, mean delta " << fmt(meanDelta);
    return o.str();
}

// ------------------------------------------------- simplify / encode / keys
namespace {
double quantizeValue(double v, int bits) noexcept {
    if (!finite(v)) return kNaN;
    const double levels = double((1 << bits) - 1);
    return std::round(clamp01(v) * levels) / levels;
}
} // namespace
fx9::BakedShow9 quantizeBake(const fx9::BakedShow9& baked, int bits) {
    if (!usable(baked) || bits < 1 || bits > 16) return {};
    std::vector<double> frames = baked.frames;
    for (auto& v : frames) v = quantizeValue(v, bits);
    return rebuild(baked, std::move(frames));
}
SimplifyResult11 simplifyBake(const fx9::BakedShow9& baked, double deadband) {
    SimplifyResult11 res;
    if (!usable(baked)) return res;
    res.totalCells = static_cast<long long>(baked.frames.size());
    if (!finite(deadband) || deadband <= 0) {
        res.baked = baked;
        return res;
    }
    const std::size_t cells = baked.cells();
    std::vector<double> frames = baked.frames;
    double errSum = 0;
    long long errN = 0;
    for (std::size_t i = 0; i < cells; ++i) {
        double held = baked.frames[i];
        for (int f = 1; f < baked.frameCount; ++f) {
            const std::size_t idx = std::size_t(f) * cells + i;
            const double v = baked.frames[idx];
            const bool transition = finite(v) != finite(held);
            if (transition || (finite(v) && std::abs(v - held) > deadband))
                held = v;
            else
                frames[idx] = held;
        }
    }
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const double a = baked.frames[i], b = frames[i];
        if (finite(a) && finite(b)) {
            const double e = std::abs(a - b);
            if (e > 0) ++res.cellsChanged;
            res.maxError = std::max(res.maxError, e);
            errSum += e;
            ++errN;
        } else if (finite(a) != finite(b)) {
            ++res.cellsChanged;  // should not happen; counted if it does
        }
    }
    res.meanError = errN ? errSum / double(errN) : 0;
    res.baked = rebuild(baked, std::move(frames));
    return res;
}
std::vector<int> selectKeyframes(const fx9::BakedShow9& baked,
                                 double tolerance) {
    std::vector<int> keys;
    if (!usable(baked) || baked.frameCount == 0) return keys;
    keys.push_back(0);
    if (baked.frameCount == 1) return keys;
    const double tol = finite(tolerance) ? std::max(0.0, tolerance) : 0;
    const std::size_t cells = baked.cells();
    int lastKey = 0;
    for (int f = 1; f < baked.frameCount - 1; ++f) {
        const auto a = baked.frame(lastKey), b = baked.frame(f);
        double worst = 0;
        for (std::size_t i = 0; i < cells; ++i) {
            const bool fa = finite(a[i]), fb = finite(b[i]);
            if (!fa && !fb) continue;
            worst = std::max(worst, (fa && fb) ? std::abs(a[i] - b[i]) : 1.0);
            if (worst > tol) break;
        }
        if (worst > tol) {
            keys.push_back(f);
            lastKey = f;
        }
    }
    keys.push_back(baked.frameCount - 1);
    std::sort(keys.begin(), keys.end());
    keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
    return keys;
}
fx9::BakedShow9 reconstructFromKeyframes(const fx9::BakedShow9& baked,
                                         std::span<const int> keyframes) {
    if (!usable(baked) || baked.frameCount == 0 || keyframes.empty())
        return {};
    std::vector<int> keys;
    for (int k : keyframes)
        if (k >= 0 && k < baked.frameCount) keys.push_back(k);
    if (keys.empty()) return {};
    std::sort(keys.begin(), keys.end());
    keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
    const std::size_t cells = baked.cells();
    std::vector<double> frames(baked.frames.size(), kNaN);
    for (int f = 0; f < baked.frameCount; ++f) {
        // Find bracketing keys.
        auto it = std::upper_bound(keys.begin(), keys.end(), f);
        const int k1 = it == keys.end() ? keys.back() : *it;
        const int k0 = it == keys.begin() ? keys.front() : *(it - 1);
        auto out = std::span<double>(frames).subspan(
            std::size_t(f) * cells, cells);
        if (k0 == k1 || f <= keys.front() || f >= keys.back()) {
            const int src = f <= keys.front() ? keys.front()
                            : f >= keys.back() ? keys.back() : k0;
            auto s = baked.frame(src);
            std::copy(s.begin(), s.end(), out.begin());
            continue;
        }
        const double t = double(f - k0) / double(k1 - k0);
        const auto a = baked.frame(k0), b = baked.frame(k1);
        const std::size_t cols = baked.attributes.size();
        for (std::size_t i = 0; i < cells; ++i) {
            if (fx10::isDiscreteAttr10(baked.attributes[i % cols])) {
                out[i] = a[i];
            } else if (!finite(a[i]) && !finite(b[i])) out[i] = kNaN;
            else if (!finite(a[i])) out[i] = b[i];
            else if (!finite(b[i])) out[i] = a[i];
            else out[i] = a[i] + t * (b[i] - a[i]);
        }
    }
    return rebuild(baked, std::move(frames));
}
EncodedBake11 encodeDelta(const fx9::BakedShow9& baked, int bits) {
    EncodedBake11 enc;
    if (!usable(baked) || bits < 1 || bits > 16) return enc;
    enc.fixtureCount = baked.fixtureCount;
    enc.attributes = baked.attributes;
    enc.fps = baked.fps;
    enc.frameCount = baked.frameCount;
    enc.bits = bits;
    const double levels = double((1 << bits) - 1);
    const std::size_t cells = baked.cells();
    enc.codes.resize(baked.frames.size());
    auto codeOf = [&](double v) -> std::int32_t {
        return finite(v)
                   ? std::int32_t(std::llround(clamp01(v) * levels))
                   : kNaNCode11;
    };
    for (std::size_t i = 0; i < cells; ++i) {
        std::int32_t prev = kNaNCode11;
        for (int f = 0; f < baked.frameCount; ++f) {
            const std::size_t idx = std::size_t(f) * cells + i;
            const std::int32_t code = codeOf(baked.frames[idx]);
            if (f == 0 || code == kNaNCode11 || prev == kNaNCode11)
                enc.codes[idx] = code;  // absolute (or NaN marker)
            else
                enc.codes[idx] = code - prev;  // delta
            prev = code;
        }
    }
    return enc;
}
fx9::BakedShow9 decodeDelta(const EncodedBake11& enc) {
    if (enc.fixtureCount <= 0 || enc.attributes.empty() || enc.fps <= 0 ||
        enc.bits < 1 || enc.bits > 16 || enc.frameCount < 0)
        return {};
    const std::size_t cells =
        std::size_t(enc.fixtureCount) * enc.attributes.size();
    if (enc.codes.size() != std::size_t(enc.frameCount) * cells) return {};
    const double levels = double((1 << enc.bits) - 1);
    std::vector<double> frames(enc.codes.size(), kNaN);
    for (std::size_t i = 0; i < cells; ++i) {
        std::int32_t prev = kNaNCode11;
        for (int f = 0; f < enc.frameCount; ++f) {
            const std::size_t idx = std::size_t(f) * cells + i;
            const std::int32_t stored = enc.codes[idx];
            std::int32_t code;
            if (f == 0 || stored == kNaNCode11 || prev == kNaNCode11)
                code = stored;
            else
                code = prev + stored;
            frames[idx] = code == kNaNCode11
                              ? kNaN
                              : std::clamp(double(code) / levels, 0.0, 1.0);
            prev = code;
        }
    }
    return fx9::makeBake(enc.fixtureCount, enc.attributes, enc.fps,
                         std::move(frames));
}
std::size_t EncodedBake11::encodedSizeBytes() const {
    std::size_t bytes = 32;  // header estimate
    for (std::int32_t c : codes) {
        // Zigzag varint; the NaN sentinel is one reserved tag byte.
        if (c == kNaNCode11) { bytes += 1; continue; }
        std::uint64_t z = c >= 0 ? std::uint64_t(c) * 2
                                 : std::uint64_t(-(std::int64_t(c))) * 2 - 1;
        do { ++bytes; z >>= 7; } while (z);
    }
    return bytes;
}

// -------------------------------------------------------------- text / AI
std::string blendConfigToText(const BlendConfig11& cfg) {
    std::ostringstream o;
    o << "lumen-fx11-blend 1\n";
    o << "mode " << blendModeName(cfg.mode) << "\n";
    o << "mix " << fmt17(cfg.mix) << "\n";
    o << "curve " << fadeCurveName(cfg.curve) << "\n";
    o << "clamp " << (cfg.clamp01 ? 1 : 0) << "\n";
    for (const auto& [a, m] : cfg.perAttribute)
        o << "attr " << a << ' ' << blendModeName(m) << "\n";
    return o.str();
}
bool blendConfigFromText(std::string_view text, BlendConfig11& out,
                         std::string* error) {
    auto fail = [&](const std::string& msg) {
        if (error) *error = msg;
        return false;
    };
    BlendConfig11 cfg;
    bool header = false;
    for (const auto& line : linesOf(text)) {
        bool ok = true;
        auto toks = tokens(line, ok);
        if (!ok) return fail("unterminated quote");
        if (toks.empty()) continue;
        if (!header) {
            if (toks.size() != 2 || toks[0] != "lumen-fx11-blend" ||
                toks[1] != "1")
                return fail("bad blend header");
            header = true;
            continue;
        }
        if (toks[0] == "mode" && toks.size() == 2) {
            if (!blendModeFromName(toks[1], cfg.mode))
                return fail("unknown blend mode: " + toks[1]);
        } else if (toks[0] == "mix" && toks.size() == 2) {
            if (!parseNum(toks[1], cfg.mix)) return fail("bad mix");
        } else if (toks[0] == "curve" && toks.size() == 2) {
            if (!fadeCurveFromName(toks[1], cfg.curve))
                return fail("unknown fade curve: " + toks[1]);
        } else if (toks[0] == "clamp" && toks.size() == 2) {
            long long v;
            if (!parseInt(toks[1], v) || (v != 0 && v != 1))
                return fail("bad clamp flag");
            cfg.clamp01 = v == 1;
        } else if (toks[0] == "attr" && toks.size() == 3) {
            long long id;
            BlendMode11 m;
            if (!parseInt(toks[1], id) || id < 0 || id > 65535)
                return fail("bad attribute id");
            if (!blendModeFromName(toks[2], m))
                return fail("unknown blend mode: " + toks[2]);
            cfg.perAttribute.push_back(
                {static_cast<AttributeId>(id), m});
        } else return fail("unknown blend line: " + toks[0]);
    }
    if (!header) return fail("missing blend header");
    if (fx2::hasErrors(validateBlendConfig(cfg)))
        return fail("invalid blend config");
    out = cfg;
    return true;
}
std::string markersToText(std::span<const Marker11> markers) {
    std::ostringstream o;
    o << "lumen-fx11-markers 1\n";
    for (const auto& m : markers)
        o << "marker " << fmt17(m.timeSec) << ' ' << m.frame << ' '
          << markerKindName(m.kind) << ' ' << fmt17(m.strength) << ' '
          << quote(m.label) << "\n";
    return o.str();
}
bool markersFromText(std::string_view text, std::vector<Marker11>& out,
                     std::string* error) {
    auto fail = [&](const std::string& msg) {
        if (error) *error = msg;
        return false;
    };
    std::vector<Marker11> markers;
    bool header = false;
    for (const auto& line : linesOf(text)) {
        bool ok = true;
        auto toks = tokens(line, ok);
        if (!ok) return fail("unterminated quote");
        if (toks.empty()) continue;
        if (!header) {
            if (toks.size() != 2 || toks[0] != "lumen-fx11-markers" ||
                toks[1] != "1")
                return fail("bad markers header");
            header = true;
            continue;
        }
        if (toks[0] != "marker" || toks.size() < 5 || toks.size() > 6)
            return fail("bad marker line");
        Marker11 m;
        long long frame;
        if (!parseNum(toks[1], m.timeSec) || m.timeSec < 0)
            return fail("bad marker time");
        if (!parseInt(toks[2], frame) || frame < 0 || frame > 100000000)
            return fail("bad marker frame");
        m.frame = int(frame);
        if (!markerKindFromName(toks[3], m.kind))
            return fail("unknown marker kind: " + toks[3]);
        if (!parseNum(toks[4], m.strength)) return fail("bad marker strength");
        if (toks.size() == 6) m.label = toks[5];
        markers.push_back(m);
        if (markers.size() > kMaxMarkers) return fail("too many markers");
    }
    if (!header) return fail("missing markers header");
    out = std::move(markers);
    return true;
}
std::string warpToText(std::span<const TimeWarpPoint11> points) {
    std::ostringstream o;
    o << "lumen-fx11-warp 1\n";
    for (const auto& p : points)
        o << "point " << fmt17(p.inSec) << ' ' << fmt17(p.outSec) << "\n";
    return o.str();
}
bool warpFromText(std::string_view text, std::vector<TimeWarpPoint11>& out,
                  std::string* error) {
    auto fail = [&](const std::string& msg) {
        if (error) *error = msg;
        return false;
    };
    std::vector<TimeWarpPoint11> points;
    bool header = false;
    for (const auto& line : linesOf(text)) {
        bool ok = true;
        auto toks = tokens(line, ok);
        if (!ok) return fail("unterminated quote");
        if (toks.empty()) continue;
        if (!header) {
            if (toks.size() != 2 || toks[0] != "lumen-fx11-warp" ||
                toks[1] != "1")
                return fail("bad warp header");
            header = true;
            continue;
        }
        if (toks[0] != "point" || toks.size() != 3)
            return fail("bad warp line");
        TimeWarpPoint11 p;
        if (!parseNum(toks[1], p.inSec) || !parseNum(toks[2], p.outSec))
            return fail("bad warp point");
        points.push_back(p);
    }
    if (!header) return fail("missing warp header");
    if (fx2::hasErrors(validateWarp(points)))
        return fail("invalid time warp");
    out = std::move(points);
    return true;
}
BlendSuggestion11 suggestBlend(std::string_view intent, double bpm,
                               double energy, const fx2::TeachLog* teach) {
    BlendSuggestion11 s;
    auto pick = [&](const char* name, double conf, const char* why) {
        if (!blendPresetByName(name, s.config)) s.config = BlendConfig11{};
        s.presetName = name;
        s.confidence = conf;
        s.rationale = why;
    };
    if (containsCi(intent, "strobe") || containsCi(intent, "flash") ||
        containsCi(intent, "blinder") || containsCi(intent, "drop"))
        pick("HTP Stack", 0.8,
             "impact layers should win by highest value, not replace");
    else if (containsCi(intent, "gentle") || containsCi(intent, "theatre") ||
             containsCi(intent, "theater") || containsCi(intent, "subtle") ||
             containsCi(intent, "broadcast"))
        pick("Gentle Average", 0.75,
             "averaging keeps transitions calm and broadcast-safe");
    else if (containsCi(intent, "colour") || containsCi(intent, "color") ||
             containsCi(intent, "wash") || containsCi(intent, "tint"))
        pick("Colour Overlay", 0.7,
             "overlay tints colour while dimmer stays HTP");
    else if (containsCi(intent, "mask") || containsCi(intent, "gobo") ||
             containsCi(intent, "texture"))
        pick("Multiply Mask", 0.7,
             "multiply carves a mask out of the base look");
    else if (containsCi(intent, "glow") || containsCi(intent, "beam") ||
             containsCi(intent, "haze"))
        pick("Screen Glow", 0.7,
             "screen brightens without clipping as hard as add");
    else if (energy > 0.75 || bpm > 140)
        pick("Additive Wash", 0.65,
             "high energy: additive layering builds intensity fast");
    else
        pick("HTP Stack", 0.55, "default console-safe stacking");
    if (teach) s.confidence = clamp01(s.confidence + teach->bias());
    return s;
}
std::string explainBlend(const BlendConfig11& cfg) {
    std::ostringstream o;
    o << "Blend mode " << blendModeName(cfg.mode) << " at mix "
      << fmt(cfg.mix) << ", " << fadeCurveName(cfg.curve) << " fade curve, "
      << (cfg.clamp01 ? "clamped to [0,1]" : "unclamped") << '.';
    if (!cfg.perAttribute.empty()) {
        o << " Overrides:";
        for (const auto& [a, m] : cfg.perAttribute)
            o << ' ' << fx2::attributeName(a) << '=' << blendModeName(m)
              << ';';
    }
    return o.str();
}
std::string explainDynamics(const Dynamics11& d) {
    return "Dynamics: " + d.summary() + ".";
}
std::string explainSegments(std::span<const Segment11> segments) {
    std::ostringstream o;
    o << segments.size() << " segment(s):";
    for (const auto& s : segments)
        o << ' ' << segmentKindName(s.kind) << " [" << fmt(s.startSec)
          << "s-" << fmt(s.endSec) << "s, mean " << fmt(s.meanDimmer)
          << "];";
    return o.str();
}
std::string explainPalette(std::span<const PaletteEntry11> palette) {
    std::ostringstream o;
    o << palette.size() << " palette colour(s):";
    for (const auto& e : palette)
        o << " rgb(" << fmt(e.r) << ',' << fmt(e.g) << ',' << fmt(e.b)
          << ") " << fmt(e.weight * 100) << "%;";
    return o.str();
}

} // namespace lumen::fx11

// LUMEN fx12 implementation — see include/lumen/fx12/fx12.hpp.
#include "lumen/fx12/fx12.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <limits>
#include <numeric>
#include <sstream>

namespace lumen::fx12 {
namespace {
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kPi = 3.14159265358979323846;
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
bool bakeUsable(const fx9::BakedShow9& b) noexcept {
    return b.fixtureCount > 0 && !b.attributes.empty() && b.frameCount >= 0 &&
           b.frames.size() ==
               static_cast<std::size_t>(b.frameCount) * b.cells();
}
fx9::BakedShow9 rebuild(const fx9::BakedShow9& b, std::vector<double> frames) {
    return fx9::makeBake(b.fixtureCount, b.attributes, b.fps,
                         std::move(frames));
}
void addIssue(std::vector<Issue>& v, bool err, std::string msg) {
    v.push_back({err, std::move(msg)});
}
bool hasErr(const std::vector<Issue>& v) {
    for (const auto& i : v)
        if (i.error) return true;
    return false;
}
// splitmix64: deterministic across platforms, no <random> variance.
struct Rng12 {
    std::uint64_t s;
    explicit Rng12(std::uint64_t seed) : s(seed) {}
    std::uint64_t next() noexcept {
        std::uint64_t z = (s += 0x9e3779b97f4a7c15ull);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        return z ^ (z >> 31);
    }
    double uniform() noexcept {  // [0,1)
        return static_cast<double>(next() >> 11) * (1.0 / 9007199254740992.0);
    }
    double bipolar() noexcept { return uniform() * 2.0 - 1.0; }
};
// Line tokens; '#' starts a comment, double quotes group (with \" \\).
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
                } else {
                    tok += line[i++];
                }
            }
            if (!closed) { ok = false; return out; }
        } else {
            while (i < line.size() &&
                   !std::isspace((unsigned char)line[i]) && line[i] != '#')
                tok += line[i++];
        }
        out.push_back(std::move(tok));
    }
    return out;
}
bool parseDouble(const std::string& s, double& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    out = std::strtod(s.c_str(), &end);
    return end && *end == '\0' && finite(out);
}
bool parseInt(const std::string& s, long long& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    out = std::strtoll(s.c_str(), &end, 10);
    return end && *end == '\0';
}
bool parseBool(const std::string& s, bool& out) {
    const std::string l = lower(s);
    if (l == "1" || l == "true" || l == "yes" || l == "on") { out = true; return true; }
    if (l == "0" || l == "false" || l == "no" || l == "off") { out = false; return true; }
    return false;
}
template <typename F>
bool parseLines(std::string_view text, std::string_view header, F&& fn,
                std::string* error) {
    std::istringstream in{std::string(text)};
    std::string line;
    bool sawHeader = false;
    int lineNo = 0;
    auto fail = [&](const std::string& msg) {
        if (error) *error = "line " + std::to_string(lineNo) + ": " + msg;
        return false;
    };
    while (std::getline(in, line)) {
        ++lineNo;
        bool ok = true;
        auto tok = tokens(line, ok);
        if (!ok) return fail("unterminated quote");
        if (tok.empty()) continue;
        if (!sawHeader) {
            if (tok.empty() || tok[0] != header || tok.size() > 2 ||
                (tok.size() == 2 && tok[1] != "1"))
                return fail("expected header '" + std::string(header) + " 1'");
            sawHeader = true;
            continue;
        }
        std::string msg;
        if (!fn(tok, msg)) return fail(msg);
    }
    if (!sawHeader) {
        if (error) *error = "missing header '" + std::string(header) + "'";
        return false;
    }
    return true;
}
double medianOf(std::span<double> v) noexcept {  // sorts in place
    if (v.empty()) return kNaN;
    const std::size_t mid = v.size() / 2;
    std::nth_element(v.begin(), v.begin() + static_cast<long>(mid), v.end());
    double m = v[mid];
    if (v.size() % 2 == 0) {
        const double lo = *std::max_element(v.begin(),
                                            v.begin() + static_cast<long>(mid));
        m = 0.5 * (m + lo);
    }
    return m;
}
} // namespace

// ---------------------------------------------------------- temporal filters
std::string_view filterKindName(FilterKind12 k) noexcept {
    switch (k) {
        case FilterKind12::None: return "none";
        case FilterKind12::MovingAverage: return "moving-average";
        case FilterKind12::Ema: return "ema";
        case FilterKind12::Median: return "median";
        case FilterKind12::OnePoleLow: return "one-pole-low";
        case FilterKind12::OnePoleHigh: return "one-pole-high";
        case FilterKind12::BiquadLow: return "biquad-low";
        case FilterKind12::BiquadHigh: return "biquad-high";
        case FilterKind12::BiquadNotch: return "biquad-notch";
        case FilterKind12::AttackRelease: return "attack-release";
        case FilterKind12::SlewLimit: return "slew-limit";
    }
    return "none";
}
bool filterKindFromName(std::string_view name, FilterKind12& out) noexcept {
    const std::string n = lower(name);
    for (int i = 0; i <= static_cast<int>(FilterKind12::SlewLimit); ++i) {
        const auto k = static_cast<FilterKind12>(i);
        if (n == filterKindName(k)) { out = k; return true; }
    }
    if (n == "ma" || n == "average") { out = FilterKind12::MovingAverage; return true; }
    if (n == "lowpass") { out = FilterKind12::BiquadLow; return true; }
    if (n == "highpass") { out = FilterKind12::BiquadHigh; return true; }
    if (n == "notch") { out = FilterKind12::BiquadNotch; return true; }
    if (n == "envelope") { out = FilterKind12::AttackRelease; return true; }
    if (n == "slew") { out = FilterKind12::SlewLimit; return true; }
    return false;
}
double alphaForCutoff12(double cutoffHz, double fps) noexcept {
    if (!finite(cutoffHz) || !finite(fps) || fps <= 0 || cutoffHz <= 0)
        return 0;
    if (cutoffHz >= fps / 2) return 1;
    return std::clamp(1.0 - std::exp(-2.0 * kPi * cutoffHz / fps), 0.0, 1.0);
}
std::vector<Issue> validateFilterConfig(const FilterConfig12& cfg) {
    std::vector<Issue> v;
    if (!finite(cfg.fps) || cfg.fps <= 0 || cfg.fps > 1000)
        addIssue(v, true, "filter fps must be in (0,1000]");
    if (cfg.window < 1 || cfg.window > kMaxFilterWindow)
        addIssue(v, true, "filter window must be in [1,1024]");
    if (!finite(cfg.alpha) || cfg.alpha < 0 || cfg.alpha > 1)
        addIssue(v, true, "ema alpha must be in [0,1]");
    if (!finite(cfg.cutoffHz) || cfg.cutoffHz < 0)
        addIssue(v, true, "cutoff must be >= 0 Hz");
    if (finite(cfg.fps) && cfg.cutoffHz > cfg.fps / 2)
        addIssue(v, false, "cutoff above Nyquist is clamped");
    if (!finite(cfg.q) || cfg.q <= 0 || cfg.q > 100)
        addIssue(v, true, "biquad Q must be in (0,100]");
    if (!finite(cfg.attackSec) || cfg.attackSec < 0 ||
        !finite(cfg.releaseSec) || cfg.releaseSec < 0)
        addIssue(v, true, "attack/release must be >= 0 s");
    if (!finite(cfg.maxRisePerSec) || cfg.maxRisePerSec < 0 ||
        !finite(cfg.maxFallPerSec) || cfg.maxFallPerSec < 0)
        addIssue(v, true, "slew limits must be >= 0 /s");
    for (std::size_t i = 0; i < cfg.attributes.size(); ++i)
        for (std::size_t j = i + 1; j < cfg.attributes.size(); ++j)
            if (cfg.attributes[i] == cfg.attributes[j])
                addIssue(v, true, "duplicate attribute in filter list");
    return v;
}
double filterLatencyFrames(const FilterConfig12& cfg) noexcept {
    switch (cfg.kind) {
        case FilterKind12::None: return 0;
        case FilterKind12::MovingAverage:
        case FilterKind12::Median:
            return std::max(0, cfg.window - 1) / 2.0;
        case FilterKind12::Ema:
            return cfg.alpha > 0 ? (1.0 - cfg.alpha) / cfg.alpha : 0;
        case FilterKind12::OnePoleLow:
        case FilterKind12::OnePoleHigh: {
            const double a = alphaForCutoff12(cfg.cutoffHz, cfg.fps);
            return a > 0 ? (1.0 - a) / a : 0;
        }
        case FilterKind12::BiquadLow:
        case FilterKind12::BiquadHigh:
        case FilterKind12::BiquadNotch:
            return cfg.cutoffHz > 0 && cfg.fps > 0
                       ? cfg.fps / (2.0 * kPi * cfg.cutoffHz)
                       : 0;
        case FilterKind12::AttackRelease:
        case FilterKind12::SlewLimit:
            return 0;  // level-dependent, no fixed delay
    }
    return 0;
}

FilterResult12 cookFilter(int fixtureCount,
                          std::span<const AttributeId> attributes,
                          const FilterConfig12& cfg) {
    FilterResult12 r;
    r.issues = validateFilterConfig(cfg);
    if (fixtureCount <= 0)
        addIssue(r.issues, true, "fixture count must be > 0");
    if (attributes.empty())
        addIssue(r.issues, true, "no attributes to filter");
    if (hasErr(r.issues)) return r;
    StreamingFilter12& f = r.filter;
    f.cfg_ = cfg;
    f.attrs_.assign(attributes.begin(), attributes.end());
    f.fixtures_ = fixtureCount;
    f.active_.assign(attributes.size(), 1);
    for (std::size_t c = 0; c < attributes.size(); ++c) {
        const bool listed = cfg.attributes.empty() ||
            std::find(cfg.attributes.begin(), cfg.attributes.end(),
                      attributes[c]) != cfg.attributes.end();
        const bool discrete = fx10::isDiscreteAttr10(attributes[c]);
        f.active_[c] = (listed && (!discrete || cfg.includeDiscrete) &&
                        cfg.kind != FilterKind12::None)
                           ? 1 : 0;
    }
    const std::size_t cells =
        static_cast<std::size_t>(fixtureCount) * attributes.size();
    f.s0_.assign(cells, 0); f.s1_.assign(cells, 0);
    f.s2_.assign(cells, 0); f.s3_.assign(cells, 0);
    f.primed_.assign(cells, 0);
    if (cfg.kind == FilterKind12::MovingAverage ||
        cfg.kind == FilterKind12::Median) {
        f.ring_.assign(cells * static_cast<std::size_t>(cfg.window), 0);
        f.ringPos_.assign(cells, 0);
        f.ringCount_.assign(cells, 0);
        f.scratch_.assign(static_cast<std::size_t>(cfg.window), 0);
    }
    const double fps = cfg.fps;
    f.alpha_ = cfg.kind == FilterKind12::Ema
                   ? cfg.alpha
                   : alphaForCutoff12(cfg.cutoffHz, fps);
    auto tauAlpha = [&](double tau) {
        return tau <= 0 ? 1.0
                        : std::clamp(1.0 - std::exp(-1.0 / (tau * fps)),
                                     0.0, 1.0);
    };
    f.alphaAtk_ = tauAlpha(cfg.attackSec);
    f.alphaRel_ = tauAlpha(cfg.releaseSec);
    // RBJ biquad coefficients.
    const double fc = std::clamp(cfg.cutoffHz, 1e-6, fps / 2 * 0.999);
    const double w = 2.0 * kPi * fc / fps;
    const double cw = std::cos(w), sw = std::sin(w);
    const double aq = sw / (2.0 * cfg.q);
    double b0 = 1, b1 = 0, b2 = 0;
    switch (cfg.kind) {
        case FilterKind12::BiquadLow:
            b0 = (1 - cw) / 2; b1 = 1 - cw; b2 = (1 - cw) / 2; break;
        case FilterKind12::BiquadHigh:
            b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = (1 + cw) / 2; break;
        case FilterKind12::BiquadNotch:
            b0 = 1; b1 = -2 * cw; b2 = 1; break;
        default: break;
    }
    const double a0 = 1 + aq;
    f.b0_ = b0 / a0; f.b1_ = b1 / a0; f.b2_ = b2 / a0;
    f.a1_ = (-2 * cw) / a0; f.a2_ = (1 - aq) / a0;
    r.ok = true;
    return r;
}

void StreamingFilter12::reset() noexcept {
    std::fill(primed_.begin(), primed_.end(), 0);
    std::fill(ringCount_.begin(), ringCount_.end(), 0);
    std::fill(ringPos_.begin(), ringPos_.end(), 0);
    frames_ = 0;
}

void StreamingFilter12::processFrame(std::span<const double> in,
                                     std::span<double> out) noexcept {
    const std::size_t cols = attrs_.size();
    const std::size_t cells =
        static_cast<std::size_t>(std::max(0, fixtures_)) * cols;
    const std::size_t n = std::min({cells, in.size(), out.size()});
    const int window = cfg_.window;
    for (std::size_t i = 0; i < n; ++i) {
        const double x = in[i];
        if (!active_[i % cols] || !finite(x)) { out[i] = x; continue; }
        double y = x;
        if (!primed_[i]) {
            // Prime: steady-state for this input, no ramp from zero.
            primed_[i] = 1;
            s0_[i] = s1_[i] = x;
            // Steady state: high-pass kinds settle at 0, everything else
            // (including notch, whose DC gain is 1) settles at x.
            const bool highKind = cfg_.kind == FilterKind12::OnePoleHigh ||
                                  cfg_.kind == FilterKind12::BiquadHigh;
            s2_[i] = s3_[i] = highKind ? 0.0 : x;
            if (!ring_.empty()) {
                ring_[i * static_cast<std::size_t>(window)] = x;
                ringPos_[i] = 1 % window;
                ringCount_[i] = 1;
            }
            const double y0 = highKind ? 0.0 : x;
            out[i] = cfg_.clamp01 ? clamp01(y0) : y0;
            continue;
        }
        switch (cfg_.kind) {
            case FilterKind12::None: y = x; break;
            case FilterKind12::Ema:
            case FilterKind12::OnePoleLow:
                y = s0_[i] + alpha_ * (x - s0_[i]);
                s0_[i] = y;
                break;
            case FilterKind12::OnePoleHigh: {
                // y = a*(yPrev + x - xPrev), a = 1-alpha(cutoff)
                const double a = 1.0 - alpha_;
                y = a * (s2_[i] + x - s0_[i]);
                s0_[i] = x; s2_[i] = y;
                break;
            }
            case FilterKind12::AttackRelease: {
                const double a = x > s0_[i] ? alphaAtk_ : alphaRel_;
                y = s0_[i] + a * (x - s0_[i]);
                s0_[i] = y;
                break;
            }
            case FilterKind12::SlewLimit: {
                const double dt = cfg_.fps > 0 ? 1.0 / cfg_.fps : 0;
                y = std::clamp(x, s0_[i] - cfg_.maxFallPerSec * dt,
                               s0_[i] + cfg_.maxRisePerSec * dt);
                s0_[i] = y;
                break;
            }
            case FilterKind12::BiquadLow:
            case FilterKind12::BiquadHigh:
            case FilterKind12::BiquadNotch:
                y = b0_ * x + b1_ * s0_[i] + b2_ * s1_[i] -
                    a1_ * s2_[i] - a2_ * s3_[i];
                s1_[i] = s0_[i]; s0_[i] = x;
                s3_[i] = s2_[i]; s2_[i] = y;
                break;
            case FilterKind12::MovingAverage:
            case FilterKind12::Median: {
                double* ring = &ring_[i * static_cast<std::size_t>(window)];
                ring[ringPos_[i]] = x;
                ringPos_[i] = (ringPos_[i] + 1) % window;
                if (ringCount_[i] < window) ++ringCount_[i];
                const int cnt = ringCount_[i];
                if (cfg_.kind == FilterKind12::MovingAverage) {
                    double sum = 0;
                    for (int k = 0; k < cnt; ++k) sum += ring[k];
                    y = sum / cnt;
                } else {
                    for (int k = 0; k < cnt; ++k) scratch_[k] = ring[k];
                    y = medianOf(std::span<double>(scratch_.data(),
                                                   static_cast<std::size_t>(cnt)));
                }
                break;
            }
        }
        out[i] = cfg_.clamp01 ? clamp01(y) : y;
    }
    ++frames_;
}

fx9::BakedShow9 filterBake(const fx9::BakedShow9& baked,
                           const FilterConfig12& cfg, bool zeroPhase) {
    if (!bakeUsable(baked) || baked.frameCount == 0) return {};
    FilterConfig12 c = cfg;
    if (baked.fps > 0) c.fps = baked.fps;
    auto cooked = cookFilter(baked.fixtureCount, baked.attributes, c);
    if (!cooked.ok) return {};
    const std::size_t cells = baked.cells();
    std::vector<double> frames = baked.frames;
    auto runPass = [&](std::vector<double>& fr, bool reverse) {
        cooked.filter.reset();
        std::vector<double> in(cells), out(cells);
        for (int k = 0; k < baked.frameCount; ++k) {
            const int f = reverse ? baked.frameCount - 1 - k : k;
            std::copy_n(fr.begin() + static_cast<long>(f * cells),
                        static_cast<long>(cells), in.begin());
            cooked.filter.processFrame(in, out);
            std::copy_n(out.begin(), static_cast<long>(cells),
                        fr.begin() + static_cast<long>(f * cells));
        }
    };
    runPass(frames, false);
    if (zeroPhase) runPass(frames, true);
    return rebuild(baked, std::move(frames));
}

std::vector<std::pair<std::string, FilterConfig12>> factoryFilterPresets() {
    std::vector<std::pair<std::string, FilterConfig12>> v;
    auto add = [&](const char* name, FilterConfig12 c) {
        v.emplace_back(name, std::move(c));
    };
    FilterConfig12 c;
    c.kind = FilterKind12::BiquadLow; c.cutoffHz = 1.5;
    add("Theatre Smooth", c);
    c = {}; c.kind = FilterKind12::Ema; c.alpha = 0.5;
    add("Gentle EMA", c);
    c = {}; c.kind = FilterKind12::Median; c.window = 5;
    add("Despike Median", c);
    c = {}; c.kind = FilterKind12::AttackRelease;
    c.attackSec = 0.005; c.releaseSec = 0.35;
    add("Punchy Envelope", c);
    c = {}; c.kind = FilterKind12::SlewLimit;
    c.maxRisePerSec = 2.0; c.maxFallPerSec = 2.0;
    add("Motor Safe Slew", c);
    c = {}; c.kind = FilterKind12::BiquadNotch; c.cutoffHz = 2.0; c.q = 8;
    add("Beat Notch 120", c);
    c = {}; c.kind = FilterKind12::MovingAverage; c.window = 9;
    add("Broadcast Average", c);
    c = {}; c.kind = FilterKind12::OnePoleHigh; c.cutoffHz = 0.5;
    c.clamp01 = false;
    add("Movement Only", c);
    return v;
}
bool filterPresetByName(std::string_view name, FilterConfig12& out) {
    for (auto& [n, c] : factoryFilterPresets())
        if (lower(n) == lower(name)) { out = c; return true; }
    return false;
}

// ------------------------------------------------------- dynamics processing
std::string_view dynamicsKindName(DynamicsKind12 k) noexcept {
    switch (k) {
        case DynamicsKind12::Gate: return "gate";
        case DynamicsKind12::Expander: return "expander";
        case DynamicsKind12::Compressor: return "compressor";
        case DynamicsKind12::Limiter: return "limiter";
    }
    return "compressor";
}
bool dynamicsKindFromName(std::string_view name, DynamicsKind12& out) noexcept {
    const std::string n = lower(name);
    for (int i = 0; i <= static_cast<int>(DynamicsKind12::Limiter); ++i) {
        const auto k = static_cast<DynamicsKind12>(i);
        if (n == dynamicsKindName(k)) { out = k; return true; }
    }
    if (n == "comp") { out = DynamicsKind12::Compressor; return true; }
    if (n == "limit") { out = DynamicsKind12::Limiter; return true; }
    return false;
}
std::vector<Issue> validateDynamicsConfig(const DynamicsConfig12& cfg) {
    std::vector<Issue> v;
    if (!finite(cfg.threshold) || cfg.threshold < 0 || cfg.threshold > 1)
        addIssue(v, true, "threshold must be in [0,1]");
    if (!finite(cfg.ratio) || cfg.ratio < 1)
        addIssue(v, true, "ratio must be >= 1");
    if (!finite(cfg.knee) || cfg.knee < 0 || cfg.knee > 1)
        addIssue(v, true, "knee must be in [0,1]");
    if (!finite(cfg.attackSec) || cfg.attackSec < 0 ||
        !finite(cfg.releaseSec) || cfg.releaseSec < 0)
        addIssue(v, true, "attack/release must be >= 0 s");
    if (!finite(cfg.makeup) || cfg.makeup < 0)
        addIssue(v, true, "makeup gain must be >= 0");
    if (!finite(cfg.ceiling) || cfg.ceiling < 0 || cfg.ceiling > 1)
        addIssue(v, true, "ceiling must be in [0,1]");
    if (!finite(cfg.floorGain) || cfg.floorGain < 0 || cfg.floorGain > 1)
        addIssue(v, true, "floor gain must be in [0,1]");
    return v;
}
double dynamicsCurve12(const DynamicsConfig12& cfg, double level) noexcept {
    if (!finite(level)) return level;
    const double x = std::max(0.0, level);
    const double t = std::clamp(cfg.threshold, 0.0, 1.0);
    const double ratio = std::max(1.0, cfg.ratio);
    const double knee = std::max(0.0, cfg.knee);
    // Blend factor s in [0,1]: how far into the processed region.
    auto aboveBlend = [&](double v) {
        if (knee <= 0) return v > t ? 1.0 : 0.0;
        const double u = std::clamp((v - (t - knee / 2)) / knee, 0.0, 1.0);
        return u * u * (3 - 2 * u);
    };
    switch (cfg.kind) {
        case DynamicsKind12::Compressor: {
            const double comp = t + (x - t) / ratio;
            return x + aboveBlend(x) * (comp - x);
        }
        case DynamicsKind12::Limiter: {
            const double ceil = std::clamp(cfg.ceiling, 0.0, 1.0);
            const double lim = t + (x - t) / std::max(ratio, 20.0);
            return std::min(x + aboveBlend(x) * (lim - x), ceil);
        }
        case DynamicsKind12::Expander: {
            // Below threshold slope steepens: out = t - (t-x)*ratio,
            // floored at floorGain*x.
            if (x >= t) return x;
            const double s = aboveBlend(x);  // 1 near t, 0 far below
            const double expanded = std::max(cfg.floorGain * x,
                                             t - (t - x) * ratio);
            return expanded + s * (x - expanded);
        }
        case DynamicsKind12::Gate: {
            if (x >= t) return x;
            const double s = aboveBlend(x);
            const double gated = cfg.floorGain * x;
            return gated + s * (x - gated);
        }
    }
    return x;
}
DynamicsResult12 processDynamics(const fx9::BakedShow9& baked,
                                 const DynamicsConfig12& cfg) {
    DynamicsResult12 r;
    r.issues = validateDynamicsConfig(cfg);
    if (!bakeUsable(baked)) addIssue(r.issues, true, "empty bake");
    const int col = bakeUsable(baked) ? baked.attrColumn(cfg.attribute) : -1;
    if (bakeUsable(baked) && col < 0)
        addIssue(r.issues, true, "attribute not present in bake");
    if (hasErr(r.issues)) return r;
    const int fixtures = baked.fixtureCount;
    const std::size_t cols = baked.attributes.size();
    const double fps = baked.fps > 0 ? baked.fps : 30.0;
    auto tauAlpha = [&](double tau) {
        return tau <= 0 ? 1.0 : 1.0 - std::exp(-1.0 / (tau * fps));
    };
    const double aAtk = tauAlpha(cfg.attackSec);
    const double aRel = tauAlpha(cfg.releaseSec);
    std::vector<double> frames = baked.frames;
    std::vector<double> gainState(static_cast<std::size_t>(fixtures), 1.0);
    std::vector<char> primed(static_cast<std::size_t>(fixtures), 0);
    double grSum = 0;
    long long grFrames = 0;
    for (int f = 0; f < baked.frameCount; ++f) {
        // Detector levels.
        std::vector<double> level(static_cast<std::size_t>(fixtures), kNaN);
        double frameMax = kNaN;
        for (int fx = 0; fx < fixtures; ++fx) {
            const double v = baked.at(f, fx, col);
            level[static_cast<std::size_t>(fx)] = v;
            if (finite(v)) {
                r.peakBefore = std::max(r.peakBefore, v);
                if (!finite(frameMax) || v > frameMax) frameMax = v;
            }
        }
        double frameMinGain = 1.0;
        for (int fx = 0; fx < fixtures; ++fx) {
            const double v = level[static_cast<std::size_t>(fx)];
            if (!finite(v)) continue;
            const double det = cfg.linkFixtures ? frameMax : v;
            double target = 1.0;
            if (finite(det) && det > 1e-12)
                target = dynamicsCurve12(cfg, det) / det;
            else if (finite(det))
                target = dynamicsCurve12(cfg, 0.0) > 0 ? 1.0
                         : (cfg.kind == DynamicsKind12::Gate ||
                                    cfg.kind == DynamicsKind12::Expander
                                ? cfg.floorGain : 1.0);
            double& g = gainState[static_cast<std::size_t>(fx)];
            if (!primed[static_cast<std::size_t>(fx)]) {
                g = target;
                primed[static_cast<std::size_t>(fx)] = 1;
            } else {
                const double a = target < g ? aAtk : aRel;
                g += a * (target - g);
            }
            frameMinGain = std::min(frameMinGain, g);
            double out = v * g * cfg.makeup;
            if (cfg.kind == DynamicsKind12::Limiter)
                out = std::min(out, cfg.ceiling);
            out = clamp01(out);
            double& cell = frames[(static_cast<std::size_t>(f) * fixtures + fx) *
                                      cols + static_cast<std::size_t>(col)];
            if (out != cell) ++r.cellsChanged;
            cell = out;
            r.peakAfter = std::max(r.peakAfter, out);
        }
        if (frameMinGain < 0.999999) {
            const double gr = -20.0 * std::log10(std::max(frameMinGain, 1e-9));
            r.maxGainReductionDb = std::max(r.maxGainReductionDb, gr);
            grSum += gr;
            ++grFrames;
        }
    }
    r.meanGainReductionDb = grFrames ? grSum / static_cast<double>(grFrames) : 0;
    r.baked = rebuild(baked, std::move(frames));
    r.ok = true;
    return r;
}
std::vector<std::pair<std::string, DynamicsConfig12>>
factoryDynamicsPresets() {
    std::vector<std::pair<std::string, DynamicsConfig12>> v;
    DynamicsConfig12 c;
    c.kind = DynamicsKind12::Compressor; c.threshold = 0.65; c.ratio = 3;
    c.makeup = 1.15;
    v.emplace_back("Gentle Glue", c);
    c = {}; c.kind = DynamicsKind12::Limiter; c.threshold = 0.85;
    c.ceiling = 0.92; c.ratio = 20;
    v.emplace_back("Broadcast Ceiling", c);
    c = {}; c.kind = DynamicsKind12::Gate; c.threshold = 0.08;
    c.floorGain = 0; c.releaseSec = 0.05;
    v.emplace_back("Blackout Gate", c);
    c = {}; c.kind = DynamicsKind12::Expander; c.threshold = 0.3;
    c.ratio = 2; c.floorGain = 0.1;
    v.emplace_back("Contrast Expander", c);
    c = {}; c.kind = DynamicsKind12::Compressor; c.threshold = 0.5;
    c.ratio = 6; c.attackSec = 0.002; c.releaseSec = 0.12; c.makeup = 1.3;
    v.emplace_back("Club Punch", c);
    c = {}; c.kind = DynamicsKind12::Limiter; c.threshold = 0.7;
    c.ceiling = 0.8; c.ratio = 20; c.linkFixtures = false;
    v.emplace_back("Per-Fixture Cap", c);
    return v;
}
bool dynamicsPresetByName(std::string_view name, DynamicsConfig12& out) {
    for (auto& [n, c] : factoryDynamicsPresets())
        if (lower(n) == lower(name)) { out = c; return true; }
    return false;
}

NormaliseResult12 normaliseBake(const fx9::BakedShow9& baked,
                                AttributeId attribute, double target,
                                NormaliseMode12 mode) {
    NormaliseResult12 r;
    if (!bakeUsable(baked)) return r;
    r.baked = baked;
    const int col = baked.attrColumn(attribute);
    if (col < 0 || !finite(target)) return r;
    double peak = 0, sumSq = 0;
    long long n = 0;
    for (int f = 0; f < baked.frameCount; ++f)
        for (int fx = 0; fx < baked.fixtureCount; ++fx) {
            const double v = baked.at(f, fx, col);
            if (!finite(v)) continue;
            peak = std::max(peak, std::abs(v));
            sumSq += v * v;
            ++n;
        }
    r.levelBefore = mode == NormaliseMode12::Peak
                        ? peak
                        : (n ? std::sqrt(sumSq / static_cast<double>(n)) : 0);
    if (r.levelBefore <= 1e-12) return r;
    r.gainApplied = target / r.levelBefore;
    std::vector<double> frames = baked.frames;
    const std::size_t cols = baked.attributes.size();
    for (int f = 0; f < baked.frameCount; ++f)
        for (int fx = 0; fx < baked.fixtureCount; ++fx) {
            double& cell = frames[(static_cast<std::size_t>(f) *
                                       baked.fixtureCount + fx) * cols +
                                  static_cast<std::size_t>(col)];
            if (finite(cell)) cell *= r.gainApplied;
        }
    r.baked = rebuild(baked, std::move(frames));
    return r;
}
fx9::BakedShow9 gainOffsetBake(
    const fx9::BakedShow9& baked,
    std::span<const std::pair<AttributeId, std::pair<double, double>>> maps,
    bool clamp) {
    if (!bakeUsable(baked)) return {};
    std::vector<double> frames = baked.frames;
    const std::size_t cols = baked.attributes.size();
    for (const auto& [a, go] : maps) {
        const int col = baked.attrColumn(a);
        if (col < 0 || !finite(go.first) || !finite(go.second)) continue;
        for (int f = 0; f < baked.frameCount; ++f)
            for (int fx = 0; fx < baked.fixtureCount; ++fx) {
                double& cell = frames[(static_cast<std::size_t>(f) *
                                           baked.fixtureCount + fx) * cols +
                                      static_cast<std::size_t>(col)];
                if (finite(cell)) {
                    cell = cell * go.first + go.second;
                    if (clamp) cell = clamp01(cell);
                }
            }
    }
    return rebuild(baked, std::move(frames));
}
namespace {
// Per-cell temporal transform: fn(values over frames, driven mask) edits
// the driven entries of `series` in place.
template <typename F>
fx9::BakedShow9 perCell(const fx9::BakedShow9& baked, F&& fn) {
    if (!bakeUsable(baked)) return {};
    std::vector<double> frames = baked.frames;
    const std::size_t cols = baked.attributes.size();
    const int fixtures = baked.fixtureCount;
    std::vector<double> series(static_cast<std::size_t>(baked.frameCount));
    for (int fx = 0; fx < fixtures; ++fx)
        for (std::size_t c = 0; c < cols; ++c) {
            for (int f = 0; f < baked.frameCount; ++f)
                series[static_cast<std::size_t>(f)] =
                    frames[(static_cast<std::size_t>(f) * fixtures + fx) *
                               cols + c];
            fn(series, baked.attributes[c]);
            for (int f = 0; f < baked.frameCount; ++f)
                frames[(static_cast<std::size_t>(f) * fixtures + fx) * cols +
                       c] = series[static_cast<std::size_t>(f)];
        }
    return rebuild(baked, std::move(frames));
}
} // namespace
fx9::BakedShow9 removeDcBake(const fx9::BakedShow9& baked) {
    return perCell(baked, [](std::vector<double>& s, AttributeId) {
        double sum = 0;
        long long n = 0;
        for (double v : s) if (finite(v)) { sum += v; ++n; }
        if (!n) return;
        const double mean = sum / static_cast<double>(n);
        for (double& v : s) if (finite(v)) v -= mean;
    });
}
fx9::BakedShow9 detrendBake(const fx9::BakedShow9& baked) {
    return perCell(baked, [](std::vector<double>& s, AttributeId) {
        double sx = 0, sy = 0, sxx = 0, sxy = 0;
        long long n = 0;
        for (std::size_t i = 0; i < s.size(); ++i) {
            if (!finite(s[i])) continue;
            const double x = static_cast<double>(i);
            sx += x; sy += s[i]; sxx += x * x; sxy += x * s[i]; ++n;
        }
        if (n < 2) {
            if (n == 1)
                for (double& v : s) if (finite(v)) v = 0;
            return;
        }
        const double dn = static_cast<double>(n);
        const double denom = dn * sxx - sx * sx;
        const double slope = denom != 0 ? (dn * sxy - sx * sy) / denom : 0;
        const double intercept = (sy - slope * sx) / dn;
        for (std::size_t i = 0; i < s.size(); ++i)
            if (finite(s[i]))
                s[i] -= intercept + slope * static_cast<double>(i);
    });
}

// ------------------------------------------------------------------- cleanup
std::string_view gapFillName(GapFill12 m) noexcept {
    switch (m) {
        case GapFill12::Hold: return "hold";
        case GapFill12::Linear: return "linear";
        case GapFill12::Cubic: return "cubic";
        case GapFill12::Zero: return "zero";
    }
    return "linear";
}
bool gapFillFromName(std::string_view name, GapFill12& out) noexcept {
    const std::string n = lower(name);
    for (int i = 0; i <= static_cast<int>(GapFill12::Zero); ++i) {
        const auto m = static_cast<GapFill12>(i);
        if (n == gapFillName(m)) { out = m; return true; }
    }
    return false;
}
CleanupResult12 fillGaps(const fx9::BakedShow9& baked,
                         const GapFillConfig12& cfg) {
    CleanupResult12 r;
    if (!bakeUsable(baked)) return r;
    r.totalCells = static_cast<long long>(baked.frames.size());
    std::vector<double> frames = baked.frames;
    const std::size_t cols = baked.attributes.size();
    const int fixtures = baked.fixtureCount;
    const int n = baked.frameCount;
    std::vector<double> s(static_cast<std::size_t>(n));
    for (int fx = 0; fx < fixtures; ++fx)
        for (std::size_t c = 0; c < cols; ++c) {
            for (int f = 0; f < n; ++f)
                s[static_cast<std::size_t>(f)] =
                    frames[(static_cast<std::size_t>(f) * fixtures + fx) *
                               cols + c];
            int f = 0;
            while (f < n) {
                if (finite(s[static_cast<std::size_t>(f)])) { ++f; continue; }
                const int start = f;
                while (f < n && !finite(s[static_cast<std::size_t>(f)])) ++f;
                const int end = f;  // [start,end) is NaN
                const int len = end - start;
                const bool hasPrev = start > 0;
                const bool hasNext = end < n;
                const bool edge = !hasPrev || !hasNext;
                if ((!hasPrev && !hasNext) ||
                    (cfg.maxGapFrames > 0 && len > cfg.maxGapFrames) ||
                    (edge && !cfg.fillEdges)) {
                    ++r.gapsSkipped;
                    continue;
                }
                ++r.gapsFilled;
                const double prev = hasPrev ? s[start - 1] : s[end];
                const double next = hasNext ? s[end] : s[start - 1];
                // Cubic tangents from the driven samples beyond the gap.
                double prev2 = prev, next2 = next;
                if (hasPrev) {
                    for (int k = start - 2; k >= 0; --k)
                        if (finite(s[static_cast<std::size_t>(k)])) {
                            prev2 = s[static_cast<std::size_t>(k)];
                            break;
                        }
                }
                if (hasNext) {
                    for (int k = end + 1; k < n; ++k)
                        if (finite(s[static_cast<std::size_t>(k)])) {
                            next2 = s[static_cast<std::size_t>(k)];
                            break;
                        }
                }
                for (int k = start; k < end; ++k) {
                    const double u = static_cast<double>(k - start + 1) /
                                     static_cast<double>(len + 1);
                    double v = prev;
                    switch (cfg.mode) {
                        case GapFill12::Hold: v = prev; break;
                        case GapFill12::Zero: v = 0; break;
                        case GapFill12::Linear:
                            v = edge ? (hasPrev ? prev : next)
                                     : prev + u * (next - prev);
                            break;
                        case GapFill12::Cubic: {
                            if (edge) { v = hasPrev ? prev : next; break; }
                            // Catmull-Rom in u with tangents scaled by gap.
                            const double m0 = (next - prev2) / 2;
                            const double m1 = (next2 - prev) / 2;
                            const double u2 = u * u, u3 = u2 * u;
                            v = (2 * u3 - 3 * u2 + 1) * prev +
                                (u3 - 2 * u2 + u) * m0 +
                                (-2 * u3 + 3 * u2) * next +
                                (u3 - u2) * m1;
                            v = clamp01(v);
                            break;
                        }
                    }
                    s[static_cast<std::size_t>(k)] = v;
                    ++r.cellsChanged;
                }
            }
            for (int fr = 0; fr < n; ++fr)
                frames[(static_cast<std::size_t>(fr) * fixtures + fx) * cols +
                       c] = s[static_cast<std::size_t>(fr)];
        }
    r.baked = rebuild(baked, std::move(frames));
    return r;
}
CleanupResult12 despikeBake(const fx9::BakedShow9& baked, int window,
                            double threshold) {
    CleanupResult12 r;
    if (!bakeUsable(baked)) return r;
    r.totalCells = static_cast<long long>(baked.frames.size());
    if (window < 3) window = 3;
    if (window % 2 == 0) ++window;
    const int half = window / 2;
    std::vector<double> frames = baked.frames;
    const std::size_t cols = baked.attributes.size();
    const int fixtures = baked.fixtureCount;
    const int n = baked.frameCount;
    std::vector<double> s(static_cast<std::size_t>(n)), buf;
    buf.reserve(static_cast<std::size_t>(window));
    for (int fx = 0; fx < fixtures; ++fx)
        for (std::size_t c = 0; c < cols; ++c) {
            if (fx10::isDiscreteAttr10(baked.attributes[c])) continue;
            for (int f = 0; f < n; ++f)
                s[static_cast<std::size_t>(f)] =
                    baked.frames[(static_cast<std::size_t>(f) * fixtures + fx) *
                                     cols + c];
            for (int f = 0; f < n; ++f) {
                const double v = s[static_cast<std::size_t>(f)];
                if (!finite(v)) continue;
                buf.clear();
                for (int k = std::max(0, f - half);
                     k <= std::min(n - 1, f + half); ++k)
                    if (finite(s[static_cast<std::size_t>(k)]))
                        buf.push_back(s[static_cast<std::size_t>(k)]);
                if (buf.size() < 3) continue;
                const double med = medianOf(buf);
                if (std::abs(v - med) > threshold) {
                    frames[(static_cast<std::size_t>(f) * fixtures + fx) *
                               cols + c] = med;
                    ++r.cellsChanged;
                    r.maxChange = std::max(r.maxChange, std::abs(v - med));
                }
            }
        }
    r.baked = rebuild(baked, std::move(frames));
    return r;
}
std::vector<StuckCell12> findStuckCells(const fx9::BakedShow9& baked,
                                        int minFrames, int maxResults) {
    std::vector<StuckCell12> out;
    if (!bakeUsable(baked) || minFrames < 1) return out;
    const std::size_t cols = baked.attributes.size();
    for (int fx = 0; fx < baked.fixtureCount; ++fx)
        for (std::size_t c = 0; c < cols; ++c) {
            int runStart = 0, runLen = 0;
            double runVal = kNaN;
            auto flush = [&]() {
                if (runLen >= minFrames &&
                    static_cast<int>(out.size()) < maxResults)
                    out.push_back({fx, baked.attributes[c], runStart, runLen,
                                   runVal});
            };
            for (int f = 0; f < baked.frameCount; ++f) {
                const double v = baked.at(f, fx, static_cast<int>(c));
                if (finite(v) && runLen > 0 && v == runVal) {
                    ++runLen;
                } else {
                    flush();
                    runStart = f;
                    runLen = finite(v) ? 1 : 0;
                    runVal = v;
                }
            }
            flush();
        }
    std::sort(out.begin(), out.end(),
              [](const StuckCell12& a, const StuckCell12& b) {
                  if (a.lengthFrames != b.lengthFrames)
                      return a.lengthFrames > b.lengthFrames;
                  if (a.fixture != b.fixture) return a.fixture < b.fixture;
                  return a.startFrame < b.startFrame;
              });
    return out;
}

// ------------------------------------------------------------------ spectral
std::vector<double> meanAttrSeries(const fx9::BakedShow9& baked,
                                   AttributeId attribute) {
    std::vector<double> out;
    if (!bakeUsable(baked)) return out;
    const int col = baked.attrColumn(attribute);
    if (col < 0) return out;
    out.assign(static_cast<std::size_t>(baked.frameCount), kNaN);
    for (int f = 0; f < baked.frameCount; ++f) {
        double sum = 0;
        int n = 0;
        for (int fx = 0; fx < baked.fixtureCount; ++fx) {
            const double v = baked.at(f, fx, col);
            if (finite(v)) { sum += v; ++n; }
        }
        if (n) out[static_cast<std::size_t>(f)] = sum / n;
    }
    return out;
}
namespace {
// Mean of driven samples; NaN -> mean substitution helper.
double seriesMean(std::span<const double> s, long long& driven) {
    double sum = 0;
    driven = 0;
    for (double v : s) if (finite(v)) { sum += v; ++driven; }
    return driven ? sum / static_cast<double>(driven) : 0;
}
} // namespace
double Spectrum12::bandFraction(double loHz, double hiHz) const noexcept {
    if (totalEnergy <= 0 || frames <= 0) return 0;
    double e = 0;
    for (std::size_t b = 1; b < magnitudes.size(); ++b) {
        const double hz = binHz(static_cast<int>(b));
        if (hz >= loHz && hz < hiHz) e += magnitudes[b] * magnitudes[b];
    }
    return e / totalEnergy;
}
Spectrum12 analyseSpectrum(std::span<const double> series, double fps) {
    Spectrum12 sp;
    sp.fps = fps > 0 ? fps : 30.0;
    sp.frames = static_cast<int>(series.size());
    const int n = sp.frames;
    if (n == 0) return sp;
    long long driven = 0;
    const double mean = seriesMean(series, driven);
    sp.dc = mean;
    std::vector<double> x(static_cast<std::size_t>(n));
    double windowSum = 0;
    for (int i = 0; i < n; ++i) {
        const double w = n > 1
            ? 0.5 * (1 - std::cos(2 * kPi * i / (n - 1))) : 1.0;
        windowSum += w;
        const double v = finite(series[static_cast<std::size_t>(i)])
                             ? series[static_cast<std::size_t>(i)] - mean : 0;
        x[static_cast<std::size_t>(i)] = v * w;
    }
    const int bins = n / 2 + 1;
    sp.magnitudes.assign(static_cast<std::size_t>(bins), 0);
    // Amplitude scale: sine amplitude A at bin centre -> |X| = A*sum(w)/2.
    const double scale = windowSum > 0 ? 2.0 / windowSum : 0;
    double centroidNum = 0, centroidDen = 0;
    for (int b = 0; b < bins; ++b) {
        double re = 0, im = 0;
        const double step = -2 * kPi * b / n;
        // Rotating phasor avoids a trig call per sample.
        double pr = 1, pi = 0;
        const double sr = std::cos(step), si = std::sin(step);
        for (int i = 0; i < n; ++i) {
            const double v = x[static_cast<std::size_t>(i)];
            re += v * pr;
            im += v * pi;
            const double nr = pr * sr - pi * si;
            pi = pr * si + pi * sr;
            pr = nr;
        }
        double mag = std::sqrt(re * re + im * im) * scale;
        if (b == 0) mag *= 0.5;  // DC has no mirror image
        sp.magnitudes[static_cast<std::size_t>(b)] = mag;
        if (b > 0) {
            sp.totalEnergy += mag * mag;
            centroidNum += sp.binHz(b) * mag;
            centroidDen += mag;
            if (mag > sp.dominantAmp) {
                sp.dominantAmp = mag;
                sp.dominantHz = sp.binHz(b);
            }
        }
    }
    sp.centroidHz = centroidDen > 0 ? centroidNum / centroidDen : 0;
    return sp;
}
Spectrum12 analyseBakeSpectrum(const fx9::BakedShow9& baked,
                               AttributeId attribute) {
    return analyseSpectrum(meanAttrSeries(baked, attribute),
                           baked.fps > 0 ? baked.fps : 30.0);
}
ToneProbe12 probeTone(std::span<const double> series, double fps,
                      double hz) noexcept {
    ToneProbe12 t;
    const int n = static_cast<int>(series.size());
    if (n == 0 || fps <= 0 || !finite(hz)) return t;
    long long driven = 0;
    const double mean = seriesMean(series, driven);
    if (!driven) return t;
    double re = 0, im = 0;
    const double step = -2 * kPi * hz / fps;
    double pr = 1, pi = 0;
    const double sr = std::cos(step), si = std::sin(step);
    for (int i = 0; i < n; ++i) {
        const double v = finite(series[static_cast<std::size_t>(i)])
                             ? series[static_cast<std::size_t>(i)] - mean : 0;
        re += v * pr;
        im += v * pi;
        const double nr = pr * sr - pi * si;
        pi = pr * si + pi * sr;
        pr = nr;
    }
    // x = A cos(wt+phi) -> DFT sum = (A n /2) e^{i phi}
    t.amplitude = 2.0 * std::sqrt(re * re + im * im) / n;
    t.phaseRad = std::atan2(im, re);
    return t;
}
TempoEstimate12 estimateTempo(std::span<const double> series, double fps,
                              double minBpm, double maxBpm) {
    TempoEstimate12 t;
    const int n = static_cast<int>(series.size());
    if (n < 8 || fps <= 0 || minBpm <= 0 || maxBpm <= minBpm) return t;
    long long driven = 0;
    const double mean = seriesMean(series, driven);
    if (driven < 8) return t;
    std::vector<double> x(static_cast<std::size_t>(n));
    double energy = 0;
    for (int i = 0; i < n; ++i) {
        x[static_cast<std::size_t>(i)] =
            finite(series[static_cast<std::size_t>(i)])
                ? series[static_cast<std::size_t>(i)] - mean : 0;
        energy += x[static_cast<std::size_t>(i)] * x[static_cast<std::size_t>(i)];
    }
    if (energy <= 1e-18) return t;
    const int minLag = std::max(1, static_cast<int>(std::floor(fps * 60 / maxBpm)));
    const int maxLag = std::min(n - 1,
                                static_cast<int>(std::ceil(fps * 60 / minBpm)));
    if (maxLag <= minLag) return t;
    std::vector<double> corr(static_cast<std::size_t>(maxLag + 2), -2);
    auto autocorr = [&](int lag) {
        double s = 0;
        for (int i = 0; i + lag < n; ++i)
            s += x[static_cast<std::size_t>(i)] *
                 x[static_cast<std::size_t>(i + lag)];
        // Normalise by overlap so long lags are not penalised for length.
        return s / static_cast<double>(n - lag) /
               (energy / static_cast<double>(n));
    };
    int bestLag = -1;
    double best = -2;
    for (int lag = minLag; lag <= maxLag; ++lag) {
        corr[static_cast<std::size_t>(lag)] = autocorr(lag);
        if (corr[static_cast<std::size_t>(lag)] > best) {
            best = corr[static_cast<std::size_t>(lag)];
            bestLag = lag;
        }
    }
    if (bestLag < 0 || best <= 0.05) return t;
    // Octave/multiple guard: autocorrelation also peaks at multiples
    // of the true period (and, for symmetric waveforms, at half of it).
    // Prefer the SMALLEST local peak that explains >= 90% as much as
    // the global winner — the fundamental period, not its multiple.
    for (int lag = minLag; lag < bestLag; ++lag) {
        const double c = corr[static_cast<std::size_t>(lag)];
        if (c < 0.9 * best) continue;
        const double cm = lag > minLag
                              ? corr[static_cast<std::size_t>(lag - 1)] : -2;
        const double cp = corr[static_cast<std::size_t>(lag + 1)];
        if (c >= cm && c >= cp) {
            bestLag = lag;
            best = c;
            break;
        }
    }
    // Parabolic refinement around the peak.
    double refined = bestLag;
    if (bestLag > minLag && bestLag < maxLag) {
        const double ym = corr[static_cast<std::size_t>(bestLag - 1)];
        const double y0 = corr[static_cast<std::size_t>(bestLag)];
        const double yp = corr[static_cast<std::size_t>(bestLag + 1)];
        const double denom = ym - 2 * y0 + yp;
        if (denom != 0) {
            const double shift = 0.5 * (ym - yp) / denom;
            if (std::abs(shift) <= 1) refined = bestLag + shift;
        }
    }
    t.periodSec = refined / fps;
    t.bpm = t.periodSec > 0 ? 60.0 / t.periodSec : 0;
    t.confidence = std::clamp(best, 0.0, 1.0);
    // Beat phase: strongest sample position modulo the (integer) period.
    std::vector<double> phaseSum(static_cast<std::size_t>(bestLag), 0);
    for (int i = 0; i < n; ++i)
        phaseSum[static_cast<std::size_t>(i % bestLag)] +=
            x[static_cast<std::size_t>(i)];
    int bestPhase = 0;
    for (int i = 1; i < bestLag; ++i)
        if (phaseSum[static_cast<std::size_t>(i)] >
            phaseSum[static_cast<std::size_t>(bestPhase)])
            bestPhase = i;
    t.beatPhaseSec = bestPhase / fps;
    return t;
}
TempoEstimate12 estimateBakeTempo(const fx9::BakedShow9& baked,
                                  AttributeId attribute, double minBpm,
                                  double maxBpm) {
    return estimateTempo(meanAttrSeries(baked, attribute),
                         baked.fps > 0 ? baked.fps : 30.0, minBpm, maxBpm);
}
ResynthResult12 resynthesizeBake(const fx9::BakedShow9& baked,
                                 int harmonics) {
    ResynthResult12 r;
    if (!bakeUsable(baked)) addIssue(r.issues, true, "empty bake");
    if (harmonics < 0) addIssue(r.issues, true, "harmonics must be >= 0");
    if (bakeUsable(baked) && baked.frameCount > kMaxResynthFrames)
        addIssue(r.issues, true, "bake too long for harmonic resynthesis");
    if (hasErr(r.issues)) return r;
    const int n = baked.frameCount;
    const std::size_t cols = baked.attributes.size();
    const int fixtures = baked.fixtureCount;
    std::vector<double> frames = baked.frames;
    double errSum = 0;
    long long errCells = 0;
    std::vector<double> s(static_cast<std::size_t>(n));
    // Trig table for the full DFT.
    std::vector<double> cosT(static_cast<std::size_t>(std::max(1, n))),
        sinT(static_cast<std::size_t>(std::max(1, n)));
    for (int i = 0; i < n; ++i) {
        cosT[static_cast<std::size_t>(i)] = std::cos(2 * kPi * i / n);
        sinT[static_cast<std::size_t>(i)] = std::sin(2 * kPi * i / n);
    }
    for (int fx = 0; fx < fixtures; ++fx)
        for (std::size_t c = 0; c < cols; ++c) {
            if (fx10::isDiscreteAttr10(baked.attributes[c]) || n == 0)
                continue;
            long long driven = 0;
            double sum = 0;
            for (int f = 0; f < n; ++f) {
                s[static_cast<std::size_t>(f)] = baked.at(
                    f, fx, static_cast<int>(c));
                if (finite(s[static_cast<std::size_t>(f)])) {
                    sum += s[static_cast<std::size_t>(f)];
                    ++driven;
                }
            }
            if (!driven) continue;
            const double mean = sum / static_cast<double>(driven);
            std::vector<double> x(static_cast<std::size_t>(n));
            for (int f = 0; f < n; ++f)
                x[static_cast<std::size_t>(f)] =
                    finite(s[static_cast<std::size_t>(f)])
                        ? s[static_cast<std::size_t>(f)] - mean : 0;
            struct Bin { int k; double re, im, mag; };
            std::vector<Bin> bins;
            for (int k = 1; k <= n / 2; ++k) {
                double re = 0, im = 0;
                for (int i = 0; i < n; ++i) {
                    const int idx = (k * i) % n;
                    re += x[static_cast<std::size_t>(i)] *
                          cosT[static_cast<std::size_t>(idx)];
                    im -= x[static_cast<std::size_t>(i)] *
                          sinT[static_cast<std::size_t>(idx)];
                }
                bins.push_back({k, re, im, re * re + im * im});
            }
            std::sort(bins.begin(), bins.end(),
                      [](const Bin& a, const Bin& b) {
                          if (a.mag != b.mag) return a.mag > b.mag;
                          return a.k < b.k;
                      });
            const int keep = std::min(harmonics,
                                      static_cast<int>(bins.size()));
            r.harmonicsUsed = std::max(r.harmonicsUsed, keep);
            for (int f = 0; f < n; ++f) {
                if (!finite(s[static_cast<std::size_t>(f)])) continue;
                double v = mean;
                for (int h = 0; h < keep; ++h) {
                    const Bin& b = bins[static_cast<std::size_t>(h)];
                    const int idx = (b.k * f) % n;
                    // Inverse DFT term; Nyquist bin has no mirror.
                    const double wgt = (n % 2 == 0 && b.k == n / 2)
                                           ? 1.0 / n : 2.0 / n;
                    v += wgt * (b.re * cosT[static_cast<std::size_t>(idx)] -
                                b.im * sinT[static_cast<std::size_t>(idx)]);
                }
                double& cell = frames[(static_cast<std::size_t>(f) * fixtures +
                                       fx) * cols + c];
                const double err = std::abs(v - cell);
                r.maxError = std::max(r.maxError, err);
                errSum += err;
                ++errCells;
                cell = v;
            }
        }
    r.meanError = errCells ? errSum / static_cast<double>(errCells) : 0;
    r.baked = rebuild(baked, std::move(frames));
    r.ok = true;
    return r;
}

// ------------------------------------------------------- alignment/similarity
LagResult12 findLag(std::span<const double> a, std::span<const double> b,
                    int maxLagFrames) {
    LagResult12 r;
    const int na = static_cast<int>(a.size());
    const int nb = static_cast<int>(b.size());
    if (na < 2 || nb < 2 || maxLagFrames < 0) return r;
    long long da = 0, db = 0;
    const double ma = seriesMean(a, da), mb = seriesMean(b, db);
    if (!da || !db) return r;
    auto va = [&](int i) {
        return finite(a[static_cast<std::size_t>(i)])
                   ? a[static_cast<std::size_t>(i)] - ma : 0;
    };
    auto vb = [&](int i) {
        return finite(b[static_cast<std::size_t>(i)])
                   ? b[static_cast<std::size_t>(i)] - mb : 0;
    };
    double best = -2;
    int bestLag = 0;
    for (int lag = -maxLagFrames; lag <= maxLagFrames; ++lag) {
        // b index = a index + lag (positive lag: b happens later).
        const int lo = std::max(0, -lag);
        const int hi = std::min(na, nb - lag);
        if (hi - lo < 2) continue;
        double sab = 0, saa = 0, sbb = 0;
        for (int i = lo; i < hi; ++i) {
            const double x = va(i), y = vb(i + lag);
            sab += x * y; saa += x * x; sbb += y * y;
        }
        if (saa <= 1e-18 || sbb <= 1e-18) continue;
        const double corr = sab / std::sqrt(saa * sbb);
        // Deterministic tie-break: higher corr, then smaller |lag|.
        if (corr > best + 1e-12 ||
            (std::abs(corr - best) <= 1e-12 &&
             std::abs(lag) < std::abs(bestLag))) {
            best = corr;
            bestLag = lag;
        }
    }
    if (best <= -1.5) return r;
    r.lagFrames = bestLag;
    r.correlation = std::clamp(best, -1.0, 1.0);
    r.found = true;
    return r;
}
fx9::BakedShow9 shiftBake12(const fx9::BakedShow9& baked, int lagFrames) {
    if (!bakeUsable(baked)) return {};
    const std::size_t cells = baked.cells();
    std::vector<double> frames(baked.frames.size(), kNaN);
    for (int f = 0; f < baked.frameCount; ++f) {
        const int dst = f + lagFrames;
        if (dst < 0 || dst >= baked.frameCount) continue;
        std::copy_n(baked.frames.begin() + static_cast<long>(f * cells),
                    static_cast<long>(cells),
                    frames.begin() + static_cast<long>(dst * cells));
    }
    return rebuild(baked, std::move(frames));
}
AlignResult12 alignBakes(const fx9::BakedShow9& a, const fx9::BakedShow9& b,
                         AttributeId attribute, int maxLagFrames) {
    AlignResult12 r;
    if (!bakeUsable(a) || !bakeUsable(b))
        addIssue(r.issues, true, "empty bake");
    auto sa = meanAttrSeries(a, attribute);
    auto sb = meanAttrSeries(b, attribute);
    if (sa.empty() || sb.empty())
        addIssue(r.issues, true, "attribute not present in both bakes");
    if (hasErr(r.issues)) return r;
    r.lag = findLag(sa, sb, maxLagFrames);
    if (!r.lag.found) {
        addIssue(r.issues, true, "no correlation peak found");
        return r;
    }
    r.aligned = shiftBake12(b, -r.lag.lagFrames);
    r.ok = true;
    return r;
}
DtwResult12 dtwSeries(std::span<const double> a, std::span<const double> b,
                      int bandFrames) {
    DtwResult12 r;
    const int na = static_cast<int>(a.size());
    const int nb = static_cast<int>(b.size());
    if (na == 0 || nb == 0) return r;
    if (static_cast<long long>(na) * nb > kMaxDtwCells) return r;
    const int band = bandFrames < 0 ? std::max(na, nb) : bandFrames;
    // The endpoint must be reachable inside the band.
    if (std::abs(na - nb) > band) return r;
    long long da = 0, db = 0;
    const double ma = seriesMean(a, da), mb = seriesMean(b, db);
    auto va = [&](int i) {
        return finite(a[static_cast<std::size_t>(i)])
                   ? a[static_cast<std::size_t>(i)] - ma : 0;
    };
    auto vb = [&](int j) {
        return finite(b[static_cast<std::size_t>(j)])
                   ? b[static_cast<std::size_t>(j)] - mb : 0;
    };
    const double inf = std::numeric_limits<double>::infinity();
    std::vector<double> cost(static_cast<std::size_t>(na) * nb, inf);
    std::vector<char> from(static_cast<std::size_t>(na) * nb, -1);
    auto idx = [&](int i, int j) {
        return static_cast<std::size_t>(i) * nb + j;
    };
    for (int i = 0; i < na; ++i) {
        const int jlo = std::max(0, i - band);
        const int jhi = std::min(nb - 1, i + band);
        for (int j = jlo; j <= jhi; ++j) {
            const double c = std::abs(va(i) - vb(j));
            if (i == 0 && j == 0) { cost[idx(i, j)] = c; continue; }
            double best = inf;
            char bf = -1;
            // Predecessors in fixed order for deterministic paths:
            // diagonal, up (i-1,j), left (i,j-1).
            const int pi[3] = {i - 1, i - 1, i};
            const int pj[3] = {j - 1, j, j - 1};
            for (int k = 0; k < 3; ++k) {
                if (pi[k] < 0 || pj[k] < 0) continue;
                const double pc = cost[idx(pi[k], pj[k])];
                if (pc < best) { best = pc; bf = static_cast<char>(k); }
            }
            if (bf >= 0) {
                cost[idx(i, j)] = best + c;
                from[idx(i, j)] = bf;
            }
        }
    }
    const double total = cost[idx(na - 1, nb - 1)];
    if (!finite(total)) return r;
    std::vector<std::pair<int, int>> path;
    int i = na - 1, j = nb - 1;
    while (true) {
        path.emplace_back(i, j);
        if (i == 0 && j == 0) break;
        const char bf = from[idx(i, j)];
        if (bf == 0) { --i; --j; }
        else if (bf == 1) { --i; }
        else if (bf == 2) { --j; }
        else return r;  // broken path: refuse rather than guess
    }
    std::reverse(path.begin(), path.end());
    r.path = std::move(path);
    r.distance = total / static_cast<double>(r.path.size());
    r.similarity = 1.0 / (1.0 + r.distance);
    r.ok = true;
    return r;
}

// ---------------------------------------------------------- envelope/texture
std::vector<double> extractEnvelope(const fx9::BakedShow9& baked,
                                    AttributeId attribute, double attackSec,
                                    double releaseSec, bool usePeak) {
    std::vector<double> env;
    if (!bakeUsable(baked)) return env;
    const int col = baked.attrColumn(attribute);
    if (col < 0) return env;
    const double fps = baked.fps > 0 ? baked.fps : 30.0;
    auto tauAlpha = [&](double tau) {
        return tau <= 0 ? 1.0 : 1.0 - std::exp(-1.0 / (tau * fps));
    };
    const double aAtk = tauAlpha(attackSec), aRel = tauAlpha(releaseSec);
    env.assign(static_cast<std::size_t>(baked.frameCount), 0);
    double state = 0;
    bool primed = false;
    for (int f = 0; f < baked.frameCount; ++f) {
        double level = kNaN;
        double sum = 0;
        int n = 0;
        for (int fx = 0; fx < baked.fixtureCount; ++fx) {
            const double v = baked.at(f, fx, col);
            if (!finite(v)) continue;
            sum += v; ++n;
            if (!finite(level) || v > level) level = v;
        }
        if (n && !usePeak) level = sum / n;
        if (finite(level)) {
            if (!primed) { state = level; primed = true; }
            else {
                const double a = level > state ? aAtk : aRel;
                state += a * (level - state);
            }
        }
        env[static_cast<std::size_t>(f)] = primed ? state : 0;
    }
    return env;
}
std::string_view envelopeModeName(EnvelopeMode12 m) noexcept {
    switch (m) {
        case EnvelopeMode12::Multiply: return "multiply";
        case EnvelopeMode12::Duck: return "duck";
        case EnvelopeMode12::Additive: return "additive";
    }
    return "multiply";
}
bool envelopeModeFromName(std::string_view name, EnvelopeMode12& out) noexcept {
    const std::string n = lower(name);
    for (int i = 0; i <= static_cast<int>(EnvelopeMode12::Additive); ++i) {
        const auto m = static_cast<EnvelopeMode12>(i);
        if (n == envelopeModeName(m)) { out = m; return true; }
    }
    return false;
}
fx9::BakedShow9 applyEnvelope(const fx9::BakedShow9& baked,
                              std::span<const double> envelope,
                              AttributeId attribute, EnvelopeMode12 mode,
                              double depth) {
    if (!bakeUsable(baked) || envelope.empty()) return {};
    const int col = baked.attrColumn(attribute);
    if (col < 0) return {};
    const double d = finite(depth) ? std::clamp(depth, 0.0, 1.0) : 0;
    std::vector<double> frames = baked.frames;
    const std::size_t cols = baked.attributes.size();
    for (int f = 0; f < baked.frameCount; ++f) {
        const double e = envelope[static_cast<std::size_t>(
            std::min(f, static_cast<int>(envelope.size()) - 1))];
        if (!finite(e)) continue;
        for (int fx = 0; fx < baked.fixtureCount; ++fx) {
            double& cell = frames[(static_cast<std::size_t>(f) *
                                       baked.fixtureCount + fx) * cols +
                                  static_cast<std::size_t>(col)];
            if (!finite(cell)) continue;
            switch (mode) {
                case EnvelopeMode12::Multiply:
                    cell *= (1 - d) + d * clamp01(e); break;
                case EnvelopeMode12::Duck:
                    cell *= 1 - d * clamp01(e); break;
                case EnvelopeMode12::Additive:
                    cell += d * (clamp01(e) - 0.5); break;
            }
            cell = clamp01(cell);
        }
    }
    return rebuild(baked, std::move(frames));
}
fx9::BakedShow9 sidechainDuck(const fx9::BakedShow9& target,
                              const fx9::BakedShow9& source, double threshold,
                              double depth, AttributeId attribute) {
    if (!bakeUsable(target) || !bakeUsable(source)) return {};
    auto env = extractEnvelope(source, attribute);
    if (env.empty()) return {};
    const double t = clamp01(threshold);
    std::vector<double> shaped(env.size());
    for (std::size_t i = 0; i < env.size(); ++i) {
        const double u = t >= 1 ? 0
                                : std::clamp((env[i] - t) / (1 - t), 0.0, 1.0);
        shaped[i] = u * u * (3 - 2 * u);
    }
    return applyEnvelope(target, shaped, attribute, EnvelopeMode12::Duck,
                         depth);
}
fx9::BakedShow9 humanizeBake(const fx9::BakedShow9& baked,
                             const HumanizeConfig12& cfg) {
    if (!bakeUsable(baked)) return {};
    const std::size_t cols = baked.attributes.size();
    const int fixtures = baked.fixtureCount;
    const int n = baked.frameCount;
    std::vector<double> frames(baked.frames.size(), kNaN);
    Rng12 rng(cfg.seed);
    const double jitter = finite(cfg.gainJitter)
                              ? std::clamp(cfg.gainJitter, 0.0, 1.0) : 0;
    const double noise = finite(cfg.noiseAmount)
                             ? std::clamp(cfg.noiseAmount, 0.0, 1.0) : 0;
    const int maxShift = std::max(0, cfg.maxShiftFrames);
    for (int fx = 0; fx < fixtures; ++fx) {
        const double gain = 1.0 + jitter * rng.bipolar();
        const int shift = maxShift == 0
            ? 0
            : static_cast<int>(rng.next() %
                               static_cast<std::uint64_t>(2 * maxShift + 1)) -
                  maxShift;
        for (int f = 0; f < n; ++f) {
            const int src = std::clamp(f - shift, 0, std::max(0, n - 1));
            for (std::size_t c = 0; c < cols; ++c) {
                const double v = baked.at(src, fx, static_cast<int>(c));
                double& cell = frames[(static_cast<std::size_t>(f) * fixtures +
                                       fx) * cols + c];
                if (!finite(v)) { cell = kNaN; continue; }
                if (fx10::isDiscreteAttr10(baked.attributes[c])) {
                    cell = v;
                } else {
                    cell = clamp01(v * gain + noise * rng.bipolar());
                }
            }
        }
    }
    return rebuild(baked, std::move(frames));
}
fx9::BakedShow9 ditherQuantizeBake(const fx9::BakedShow9& baked, int bits,
                                   std::uint64_t seed) {
    if (!bakeUsable(baked)) return {};
    bits = std::clamp(bits, 1, 16);
    const double levels = static_cast<double>((1 << bits) - 1);
    const double lsb = 1.0 / levels;
    Rng12 rng(seed);
    std::vector<double> frames = baked.frames;
    const std::size_t cols = baked.attributes.size();
    for (std::size_t i = 0; i < frames.size(); ++i) {
        double& cell = frames[i];
        if (!finite(cell)) continue;
        const bool discrete =
            fx10::isDiscreteAttr10(baked.attributes[i % cols]);
        double v = clamp01(cell);
        if (!discrete) v += (rng.uniform() + rng.uniform() - 1.0) * lsb;
        cell = clamp01(std::round(clamp01(v) * levels) / levels);
    }
    return rebuild(baked, std::move(frames));
}
std::string_view downmixModeName(DownmixMode12 m) noexcept {
    switch (m) {
        case DownmixMode12::Average: return "average";
        case DownmixMode12::Max: return "max";
        case DownmixMode12::Min: return "min";
        case DownmixMode12::Median: return "median";
    }
    return "average";
}
bool downmixModeFromName(std::string_view name, DownmixMode12& out) noexcept {
    const std::string n = lower(name);
    for (int i = 0; i <= static_cast<int>(DownmixMode12::Median); ++i) {
        const auto m = static_cast<DownmixMode12>(i);
        if (n == downmixModeName(m)) { out = m; return true; }
    }
    return false;
}
fx9::BakedShow9 downmixFixtures(const fx9::BakedShow9& baked, int blockSize,
                                DownmixMode12 mode) {
    if (!bakeUsable(baked) || blockSize < 1) return {};
    const std::size_t cols = baked.attributes.size();
    const int outFx = (baked.fixtureCount + blockSize - 1) / blockSize;
    std::vector<double> frames(
        static_cast<std::size_t>(baked.frameCount) * outFx * cols, kNaN);
    std::vector<double> buf;
    buf.reserve(static_cast<std::size_t>(blockSize));
    for (int f = 0; f < baked.frameCount; ++f)
        for (int o = 0; o < outFx; ++o)
            for (std::size_t c = 0; c < cols; ++c) {
                buf.clear();
                const int lo = o * blockSize;
                const int hi = std::min(baked.fixtureCount, lo + blockSize);
                for (int fx = lo; fx < hi; ++fx) {
                    const double v = baked.at(f, fx, static_cast<int>(c));
                    if (finite(v)) buf.push_back(v);
                }
                if (buf.empty()) continue;
                double v = buf[0];
                if (!fx10::isDiscreteAttr10(baked.attributes[c])) {
                    switch (mode) {
                        case DownmixMode12::Average:
                            v = std::accumulate(buf.begin(), buf.end(), 0.0) /
                                static_cast<double>(buf.size());
                            break;
                        case DownmixMode12::Max:
                            v = *std::max_element(buf.begin(), buf.end());
                            break;
                        case DownmixMode12::Min:
                            v = *std::min_element(buf.begin(), buf.end());
                            break;
                        case DownmixMode12::Median:
                            v = medianOf(buf);
                            break;
                    }
                }
                frames[(static_cast<std::size_t>(f) * outFx + o) * cols + c] =
                    v;
            }
    return fx9::makeBake(outFx, baked.attributes, baked.fps,
                         std::move(frames));
}
fx9::BakedShow9 upmixFixtures(const fx9::BakedShow9& baked,
                              int targetFixtures) {
    if (!bakeUsable(baked) || targetFixtures < 1) return {};
    const std::size_t cols = baked.attributes.size();
    const int srcFx = baked.fixtureCount;
    std::vector<double> frames(
        static_cast<std::size_t>(baked.frameCount) * targetFixtures * cols,
        kNaN);
    for (int f = 0; f < baked.frameCount; ++f)
        for (int o = 0; o < targetFixtures; ++o) {
            const double pos = targetFixtures == 1 || srcFx == 1
                ? 0
                : static_cast<double>(o) * (srcFx - 1) / (targetFixtures - 1);
            const int lo = static_cast<int>(std::floor(pos));
            const int hi = std::min(srcFx - 1, lo + 1);
            const double u = pos - lo;
            for (std::size_t c = 0; c < cols; ++c) {
                const double a = baked.at(f, lo, static_cast<int>(c));
                const double b = baked.at(f, hi, static_cast<int>(c));
                double v = kNaN;
                if (fx10::isDiscreteAttr10(baked.attributes[c])) {
                    v = u < 0.5 ? a : b;
                    if (!finite(v)) v = finite(a) ? a : b;
                } else if (finite(a) && finite(b)) {
                    v = a + u * (b - a);
                } else {
                    v = finite(a) ? a : b;
                }
                frames[(static_cast<std::size_t>(f) * targetFixtures + o) *
                           cols + c] = v;
            }
        }
    return fx9::makeBake(targetFixtures, baked.attributes, baked.fps,
                         std::move(frames));
}

// -------------------------------------------------------------- text / AI
std::string filterConfigToText(const FilterConfig12& cfg) {
    std::ostringstream o;
    o << "lumen-fx12-filter 1\n";
    o << "kind " << filterKindName(cfg.kind) << "\n";
    o << "fps " << fmt17(cfg.fps) << "\n";
    o << "window " << cfg.window << "\n";
    o << "alpha " << fmt17(cfg.alpha) << "\n";
    o << "cutoff-hz " << fmt17(cfg.cutoffHz) << "\n";
    o << "q " << fmt17(cfg.q) << "\n";
    o << "attack-sec " << fmt17(cfg.attackSec) << "\n";
    o << "release-sec " << fmt17(cfg.releaseSec) << "\n";
    o << "max-rise " << fmt17(cfg.maxRisePerSec) << "\n";
    o << "max-fall " << fmt17(cfg.maxFallPerSec) << "\n";
    o << "clamp01 " << (cfg.clamp01 ? 1 : 0) << "\n";
    o << "include-discrete " << (cfg.includeDiscrete ? 1 : 0) << "\n";
    for (AttributeId a : cfg.attributes) o << "attribute " << a << "\n";
    return o.str();
}
bool filterConfigFromText(std::string_view text, FilterConfig12& out,
                          std::string* error) {
    FilterConfig12 cfg;
    bool ok = parseLines(text, "lumen-fx12-filter",
        [&](const std::vector<std::string>& tok, std::string& msg) {
            if (tok.size() != 2) { msg = "expected 'key value'"; return false; }
            double d; long long iv; bool bv;
            if (tok[0] == "kind")
                return filterKindFromName(tok[1], cfg.kind) ||
                       (msg = "unknown filter kind", false);
            if (tok[0] == "fps" && parseDouble(tok[1], d)) cfg.fps = d;
            else if (tok[0] == "window" && parseInt(tok[1], iv))
                cfg.window = static_cast<int>(iv);
            else if (tok[0] == "alpha" && parseDouble(tok[1], d)) cfg.alpha = d;
            else if (tok[0] == "cutoff-hz" && parseDouble(tok[1], d))
                cfg.cutoffHz = d;
            else if (tok[0] == "q" && parseDouble(tok[1], d)) cfg.q = d;
            else if (tok[0] == "attack-sec" && parseDouble(tok[1], d))
                cfg.attackSec = d;
            else if (tok[0] == "release-sec" && parseDouble(tok[1], d))
                cfg.releaseSec = d;
            else if (tok[0] == "max-rise" && parseDouble(tok[1], d))
                cfg.maxRisePerSec = d;
            else if (tok[0] == "max-fall" && parseDouble(tok[1], d))
                cfg.maxFallPerSec = d;
            else if (tok[0] == "clamp01" && parseBool(tok[1], bv))
                cfg.clamp01 = bv;
            else if (tok[0] == "include-discrete" && parseBool(tok[1], bv))
                cfg.includeDiscrete = bv;
            else if (tok[0] == "attribute" && parseInt(tok[1], iv))
                cfg.attributes.push_back(static_cast<AttributeId>(iv));
            else { msg = "unknown or invalid key '" + tok[0] + "'"; return false; }
            return true;
        }, error);
    if (!ok) return false;
    auto issues = validateFilterConfig(cfg);
    if (hasErr(issues)) {
        if (error) *error = issues.front().message;
        return false;
    }
    out = cfg;
    return true;
}
std::string dynamicsConfigToText(const DynamicsConfig12& cfg) {
    std::ostringstream o;
    o << "lumen-fx12-dynamics 1\n";
    o << "kind " << dynamicsKindName(cfg.kind) << "\n";
    o << "attribute " << cfg.attribute << "\n";
    o << "threshold " << fmt17(cfg.threshold) << "\n";
    o << "ratio " << fmt17(cfg.ratio) << "\n";
    o << "knee " << fmt17(cfg.knee) << "\n";
    o << "attack-sec " << fmt17(cfg.attackSec) << "\n";
    o << "release-sec " << fmt17(cfg.releaseSec) << "\n";
    o << "makeup " << fmt17(cfg.makeup) << "\n";
    o << "ceiling " << fmt17(cfg.ceiling) << "\n";
    o << "floor-gain " << fmt17(cfg.floorGain) << "\n";
    o << "link-fixtures " << (cfg.linkFixtures ? 1 : 0) << "\n";
    return o.str();
}
bool dynamicsConfigFromText(std::string_view text, DynamicsConfig12& out,
                            std::string* error) {
    DynamicsConfig12 cfg;
    bool ok = parseLines(text, "lumen-fx12-dynamics",
        [&](const std::vector<std::string>& tok, std::string& msg) {
            if (tok.size() != 2) { msg = "expected 'key value'"; return false; }
            double d; long long iv; bool bv;
            if (tok[0] == "kind")
                return dynamicsKindFromName(tok[1], cfg.kind) ||
                       (msg = "unknown dynamics kind", false);
            if (tok[0] == "attribute" && parseInt(tok[1], iv))
                cfg.attribute = static_cast<AttributeId>(iv);
            else if (tok[0] == "threshold" && parseDouble(tok[1], d))
                cfg.threshold = d;
            else if (tok[0] == "ratio" && parseDouble(tok[1], d)) cfg.ratio = d;
            else if (tok[0] == "knee" && parseDouble(tok[1], d)) cfg.knee = d;
            else if (tok[0] == "attack-sec" && parseDouble(tok[1], d))
                cfg.attackSec = d;
            else if (tok[0] == "release-sec" && parseDouble(tok[1], d))
                cfg.releaseSec = d;
            else if (tok[0] == "makeup" && parseDouble(tok[1], d))
                cfg.makeup = d;
            else if (tok[0] == "ceiling" && parseDouble(tok[1], d))
                cfg.ceiling = d;
            else if (tok[0] == "floor-gain" && parseDouble(tok[1], d))
                cfg.floorGain = d;
            else if (tok[0] == "link-fixtures" && parseBool(tok[1], bv))
                cfg.linkFixtures = bv;
            else { msg = "unknown or invalid key '" + tok[0] + "'"; return false; }
            return true;
        }, error);
    if (!ok) return false;
    auto issues = validateDynamicsConfig(cfg);
    if (hasErr(issues)) {
        if (error) *error = issues.front().message;
        return false;
    }
    out = cfg;
    return true;
}
std::string humanizeConfigToText(const HumanizeConfig12& cfg) {
    std::ostringstream o;
    o << "lumen-fx12-humanize 1\n";
    o << "seed " << cfg.seed << "\n";
    o << "gain-jitter " << fmt17(cfg.gainJitter) << "\n";
    o << "max-shift-frames " << cfg.maxShiftFrames << "\n";
    o << "noise-amount " << fmt17(cfg.noiseAmount) << "\n";
    return o.str();
}
bool humanizeConfigFromText(std::string_view text, HumanizeConfig12& out,
                            std::string* error) {
    HumanizeConfig12 cfg;
    bool ok = parseLines(text, "lumen-fx12-humanize",
        [&](const std::vector<std::string>& tok, std::string& msg) {
            if (tok.size() != 2) { msg = "expected 'key value'"; return false; }
            double d; long long iv;
            if (tok[0] == "seed" && parseInt(tok[1], iv) && iv >= 0)
                cfg.seed = static_cast<std::uint64_t>(iv);
            else if (tok[0] == "gain-jitter" && parseDouble(tok[1], d))
                cfg.gainJitter = d;
            else if (tok[0] == "max-shift-frames" && parseInt(tok[1], iv))
                cfg.maxShiftFrames = static_cast<int>(iv);
            else if (tok[0] == "noise-amount" && parseDouble(tok[1], d))
                cfg.noiseAmount = d;
            else { msg = "unknown or invalid key '" + tok[0] + "'"; return false; }
            return true;
        }, error);
    if (!ok) return false;
    out = cfg;
    return true;
}

FilterSuggestion12 suggestFilter(std::string_view intent, double bpm,
                                 double energy, const fx2::TeachLog* teach) {
    FilterSuggestion12 s;
    auto pick = [&](const char* preset, double conf, std::string why) {
        (void)filterPresetByName(preset, s.config);
        s.presetName = preset;
        s.confidence = conf;
        s.rationale = std::move(why);
    };
    if (containsCi(intent, "spike") || containsCi(intent, "glitch") ||
        containsCi(intent, "noise") || containsCi(intent, "clean"))
        pick("Despike Median", 0.85,
             "median filtering removes isolated spikes without blurring "
             "real moves");
    else if (containsCi(intent, "motor") || containsCi(intent, "pan") ||
             containsCi(intent, "tilt") || containsCi(intent, "safe") ||
             containsCi(intent, "slew"))
        pick("Motor Safe Slew", 0.85,
             "a slew cap bounds how fast any channel can move");
    else if (containsCi(intent, "punch") || containsCi(intent, "drop") ||
             containsCi(intent, "strobe") || energy > 0.8)
        pick("Punchy Envelope", 0.8,
             "fast attack keeps hits, slow release smooths the fall");
    else if (containsCi(intent, "theatre") || containsCi(intent, "theater") ||
             containsCi(intent, "gentle") || containsCi(intent, "slow") ||
             containsCi(intent, "smooth"))
        pick("Theatre Smooth", 0.85,
             "a low biquad cutoff gives slow, theatrical fades");
    else if (containsCi(intent, "broadcast") || containsCi(intent, "camera") ||
             containsCi(intent, "tv"))
        pick("Broadcast Average", 0.8,
             "a moving average steadies levels for camera");
    else if (containsCi(intent, "beat") || containsCi(intent, "tempo") ||
             containsCi(intent, "pulse")) {
        pick("Beat Notch 120", 0.75,
             "a notch at the beat frequency removes tempo pulsing");
        if (bpm > 0) s.config.cutoffHz = bpm / 60.0;
    } else if (containsCi(intent, "movement") ||
               containsCi(intent, "motion only"))
        pick("Movement Only", 0.75,
             "a high-pass keeps only the changing part of each channel");
    else
        pick("Gentle EMA", 0.55,
             "a light exponential smoothing is a safe default");
    if (teach) s.confidence = clamp01(s.confidence + teach->bias());
    return s;
}
DynamicsSuggestion12 suggestDynamics(std::string_view intent, double bpm,
                                     double energy,
                                     const fx2::TeachLog* teach) {
    (void)bpm;
    DynamicsSuggestion12 s;
    auto pick = [&](const char* preset, double conf, std::string why) {
        (void)dynamicsPresetByName(preset, s.config);
        s.presetName = preset;
        s.confidence = conf;
        s.rationale = std::move(why);
    };
    if (containsCi(intent, "broadcast") || containsCi(intent, "camera") ||
        containsCi(intent, "ceiling") || containsCi(intent, "never exceed") ||
        containsCi(intent, "cap"))
        pick("Broadcast Ceiling", 0.85,
             "a limiter guarantees the level ceiling for camera");
    else if (containsCi(intent, "blackout") || containsCi(intent, "gate") ||
             containsCi(intent, "silence") || containsCi(intent, "dark"))
        pick("Blackout Gate", 0.85,
             "a gate forces true blackout below the threshold");
    else if (containsCi(intent, "contrast") || containsCi(intent, "expand") ||
             containsCi(intent, "dynamic"))
        pick("Contrast Expander", 0.8,
             "expansion pushes quiet looks darker for more contrast");
    else if (containsCi(intent, "club") || containsCi(intent, "punch") ||
             containsCi(intent, "drop") || energy > 0.8)
        pick("Club Punch", 0.8,
             "firm compression plus makeup raises average energy");
    else if (containsCi(intent, "per fixture") ||
             containsCi(intent, "each fixture"))
        pick("Per-Fixture Cap", 0.8,
             "unlinked limiting caps each fixture on its own");
    else
        pick("Gentle Glue", 0.55,
             "gentle compression evens out peaks without flattening");
    if (teach) s.confidence = clamp01(s.confidence + teach->bias());
    return s;
}
std::string explainFilter(const FilterConfig12& cfg) {
    std::ostringstream o;
    o << "Filter: " << filterKindName(cfg.kind);
    switch (cfg.kind) {
        case FilterKind12::MovingAverage:
        case FilterKind12::Median:
            o << " over " << cfg.window << " frames"; break;
        case FilterKind12::Ema:
            o << " alpha " << fmt(cfg.alpha); break;
        case FilterKind12::OnePoleLow:
        case FilterKind12::OnePoleHigh:
            o << " cutoff " << fmt(cfg.cutoffHz) << " Hz"; break;
        case FilterKind12::BiquadLow:
        case FilterKind12::BiquadHigh:
        case FilterKind12::BiquadNotch:
            o << " at " << fmt(cfg.cutoffHz) << " Hz, Q " << fmt(cfg.q);
            break;
        case FilterKind12::AttackRelease:
            o << " attack " << fmt(cfg.attackSec) << " s, release "
              << fmt(cfg.releaseSec) << " s";
            break;
        case FilterKind12::SlewLimit:
            o << " rise " << fmt(cfg.maxRisePerSec) << "/s, fall "
              << fmt(cfg.maxFallPerSec) << "/s";
            break;
        case FilterKind12::None: break;
    }
    o << " at " << fmt(cfg.fps) << " fps; latency ~"
      << fmt(filterLatencyFrames(cfg)) << " frames; "
      << (cfg.attributes.empty()
              ? "all attributes"
              : std::to_string(cfg.attributes.size()) + " attributes")
      << (cfg.includeDiscrete ? " including discrete" : ", discrete bypassed")
      << (cfg.clamp01 ? ", clamped to [0,1]" : ", unclamped") << ".";
    return o.str();
}
std::string explainDynamics12(const DynamicsConfig12& cfg) {
    std::ostringstream o;
    o << "Dynamics: " << dynamicsKindName(cfg.kind) << " on attribute "
      << cfg.attribute << ", threshold " << fmt(cfg.threshold)
      << ", ratio " << fmt(cfg.ratio) << ":1, knee " << fmt(cfg.knee)
      << ", attack " << fmt(cfg.attackSec) << " s, release "
      << fmt(cfg.releaseSec) << " s, makeup x" << fmt(cfg.makeup);
    if (cfg.kind == DynamicsKind12::Limiter)
        o << ", ceiling " << fmt(cfg.ceiling);
    if (cfg.kind == DynamicsKind12::Gate ||
        cfg.kind == DynamicsKind12::Expander)
        o << ", floor gain " << fmt(cfg.floorGain);
    o << (cfg.linkFixtures ? ", fixtures linked" : ", per-fixture") << ".";
    return o.str();
}
std::string explainSpectrum(const Spectrum12& s) {
    std::ostringstream o;
    o << "Spectrum over " << s.frames << " frames at " << fmt(s.fps)
      << " fps: DC " << fmt(s.dc) << ", dominant " << fmt(s.dominantHz)
      << " Hz (amp " << fmt(s.dominantAmp) << "), centroid "
      << fmt(s.centroidHz) << " Hz, energy below 0.5 Hz "
      << fmt(100 * s.bandFraction(0, 0.5)) << "%, 0.5-2 Hz "
      << fmt(100 * s.bandFraction(0.5, 2)) << "%, above 2 Hz "
      << fmt(100 * s.bandFraction(2, 1e9)) << "%.";
    return o.str();
}
std::string explainTempo(const TempoEstimate12& t) {
    if (t.bpm <= 0) return "No periodic tempo found in the series.";
    std::ostringstream o;
    o << "Tempo ~" << fmt(t.bpm) << " BPM (period " << fmt(t.periodSec)
      << " s, confidence " << fmt(t.confidence) << ", first beat at "
      << fmt(t.beatPhaseSec) << " s).";
    return o.str();
}

} // namespace lumen::fx12

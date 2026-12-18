// LUMEN fx20 — counterexample-guided synthesis (depth 20). See header.
#include "lumen/fx20/fx20.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <sstream>

namespace lumen::fx20 {
namespace {

const double kNaN = std::numeric_limits<double>::quiet_NaN();
const double kInf = std::numeric_limits<double>::infinity();
constexpr double kPi = 3.14159265358979323846;

bool finite(double v) { return std::isfinite(v); }
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
double wrap01(double p) {
    double w = p - std::floor(p);
    return w >= 1.0 ? 0.0 : w;
}

struct Rng20 {
    std::uint64_t s;
    explicit Rng20(std::uint64_t seed) : s(seed ? seed : 0x9e3779b97f4a7c15ULL) {}
    std::uint64_t next() {
        s += 0x9e3779b97f4a7c15ULL;
        std::uint64_t z = s;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return z ^ (z >> 31);
    }
    double unit() { return (next() >> 11) * (1.0 / 9007199254740992.0); }
};

std::string fmt(double v) {
    char buf[64];
    if (std::isnan(v)) return "nan";
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}
std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower((unsigned char)c));
    return out;
}
bool contains(const std::string& hay, std::string_view needle) {
    return hay.find(needle) != std::string::npos;
}

const Hole20& holeAt(const Layer20& l, int p) {
    switch (p) {
        case 0: return l.amp; case 1: return l.offset; case 2: return l.cycles;
        case 3: return l.phase; case 4: return l.spatial; default: return l.width;
    }
}
Hole20& holeAt(Layer20& l, int p) {
    switch (p) {
        case 0: return l.amp; case 1: return l.offset; case 2: return l.cycles;
        case 3: return l.phase; case 4: return l.spatial; default: return l.width;
    }
}
const char* kParamNames[kParamsPerLayer20] = {"amp", "offset", "cycles",
                                               "phase", "spatial", "width"};

std::string attrText(AttributeId a) {
    switch (a) {
        case attr::Dimmer: return "dimmer"; case attr::Pan: return "pan";
        case attr::Tilt: return "tilt"; case attr::Red: return "red";
        case attr::Green: return "green"; case attr::Blue: return "blue";
        case attr::White: return "white"; case attr::Amber: return "amber";
        case attr::Uv: return "uv"; case attr::Zoom: return "zoom";
        case attr::Focus: return "focus"; case attr::Iris: return "iris";
        case attr::Frost: return "frost"; case attr::Strobe: return "strobe";
        case attr::Gobo: return "gobo"; case attr::ColorWheel: return "colorwheel";
        case attr::Cto: return "cto";
        default: return "custom" + std::to_string(a);
    }
}
bool attrFromText(std::string_view name, AttributeId& out) {
    static const std::pair<std::string_view, AttributeId> kMap[] = {
        {"dimmer", attr::Dimmer}, {"pan", attr::Pan}, {"tilt", attr::Tilt},
        {"red", attr::Red}, {"green", attr::Green}, {"blue", attr::Blue},
        {"white", attr::White}, {"amber", attr::Amber}, {"uv", attr::Uv},
        {"zoom", attr::Zoom}, {"focus", attr::Focus}, {"iris", attr::Iris},
        {"frost", attr::Frost}, {"strobe", attr::Strobe}, {"gobo", attr::Gobo},
        {"colorwheel", attr::ColorWheel}, {"cto", attr::Cto}};
    for (auto& [n, id] : kMap)
        if (name == n) { out = id; return true; }
    if (name.rfind("custom", 0) == 0 && name.size() > 6) {
        char* end = nullptr;
        long v = std::strtol(std::string(name.substr(6)).c_str(), &end, 10);
        if (end && *end == '\0' && v >= 0 && v < 100000) {
            out = static_cast<AttributeId>(v);
            return true;
        }
    }
    return false;
}

bool shapeMatches(const Sketch20& s, const fx9::BakedShow9& b) {
    return b.fixtureCount == s.fixtureCount && b.frameCount == s.frames &&
           b.attributes == s.attributes &&
           b.frames.size() == static_cast<std::size_t>(s.frames) *
                                  static_cast<std::size_t>(s.fixtureCount) *
                                  s.attributes.size();
}

}  // namespace

// ------------------------------------------------------------------- names
std::string_view waveName(Wave20 w) noexcept {
    switch (w) {
        case Wave20::Const: return "const"; case Wave20::Sine: return "sine";
        case Wave20::Triangle: return "triangle"; case Wave20::SawUp: return "sawup";
        case Wave20::SawDown: return "sawdown"; case Wave20::Square: return "square";
        case Wave20::Pulse: return "pulse"; case Wave20::Chase: return "chase";
        case Wave20::Noise: return "noise";
    }
    return "sine";
}
bool waveFromName(std::string_view name, Wave20& out) noexcept {
    for (Wave20 w : {Wave20::Const, Wave20::Sine, Wave20::Triangle, Wave20::SawUp,
                     Wave20::SawDown, Wave20::Square, Wave20::Pulse, Wave20::Chase,
                     Wave20::Noise})
        if (waveName(w) == name) { out = w; return true; }
    return false;
}
std::string_view selectName(Select20 s) noexcept {
    switch (s) {
        case Select20::All: return "all"; case Select20::Even: return "even";
        case Select20::Odd: return "odd"; case Select20::Mod: return "mod";
        case Select20::Range: return "range";
        case Select20::FirstHalf: return "firsthalf";
        case Select20::SecondHalf: return "secondhalf";
    }
    return "all";
}
bool selectFromName(std::string_view name, Select20& out) noexcept {
    for (Select20 s : {Select20::All, Select20::Even, Select20::Odd, Select20::Mod,
                       Select20::Range, Select20::FirstHalf, Select20::SecondHalf})
        if (selectName(s) == name) { out = s; return true; }
    return false;
}
std::string_view blendName(Blend20 b) noexcept {
    switch (b) {
        case Blend20::Replace: return "replace"; case Blend20::Add: return "add";
        case Blend20::Max: return "max"; case Blend20::Min: return "min";
        case Blend20::Multiply: return "multiply";
    }
    return "replace";
}
bool blendFromName(std::string_view name, Blend20& out) noexcept {
    for (Blend20 b : {Blend20::Replace, Blend20::Add, Blend20::Max, Blend20::Min,
                      Blend20::Multiply})
        if (blendName(b) == name) { out = b; return true; }
    return false;
}

Hole20 hole(double value, double lo, double hi, bool locked) {
    return Hole20{value, lo, hi, locked};
}

bool layerSelects(const Layer20& l, int fixture, int fixtureCount) noexcept {
    if (fixture < 0 || fixture >= fixtureCount) return false;
    switch (l.select) {
        case Select20::All: return true;
        case Select20::Even: return fixture % 2 == 0;
        case Select20::Odd: return fixture % 2 == 1;
        case Select20::Mod:
            return l.modK >= 1 && fixture % l.modK == ((l.modR % l.modK) + l.modK) % l.modK;
        case Select20::Range: {
            int hi = l.rangeHi < 0 ? fixtureCount - 1 : l.rangeHi;
            return fixture >= l.rangeLo && fixture <= hi;
        }
        case Select20::FirstHalf: return fixture < (fixtureCount + 1) / 2;
        case Select20::SecondHalf: return fixture >= (fixtureCount + 1) / 2;
    }
    return false;
}

double waveValue(Wave20 w, double phaseCycles, double width, std::uint64_t seed,
                 int frame, int fixture) noexcept {
    const double p = wrap01(phaseCycles);
    const double wd = std::clamp(width, 0.001, 1.0);
    switch (w) {
        case Wave20::Const: return 1.0;
        case Wave20::Sine: return 0.5 - 0.5 * std::cos(2.0 * kPi * p);
        case Wave20::Triangle: return p < 0.5 ? 2.0 * p : 2.0 - 2.0 * p;
        case Wave20::SawUp: return p;
        case Wave20::SawDown: return 1.0 - p;
        case Wave20::Square: return p < wd ? 1.0 : 0.0;
        case Wave20::Pulse: {
            double d = std::min(p, 1.0 - p);
            double sigma = wd * 0.5;
            return std::exp(-(d * d) / (sigma * sigma));
        }
        case Wave20::Chase: {
            double d = std::min(p, 1.0 - p);
            return std::max(0.0, 1.0 - d / wd);
        }
        case Wave20::Noise: {
            Rng20 rng(seed ^ (static_cast<std::uint64_t>(frame + 1) * 0xbf58476d1ce4e5b9ULL) ^
                      (static_cast<std::uint64_t>(fixture + 1) * 0x94d049bb133111ebULL));
            return rng.unit();
        }
    }
    return 0.0;
}

std::vector<Issue> validateSketch(const Sketch20& s) {
    std::vector<Issue> issues;
    auto err = [&](const std::string& m) { issues.push_back(Issue{true, m}); };
    if (s.fixtureCount < 1 || s.fixtureCount > kMaxFixtures20)
        err("fixtureCount out of range");
    if (s.frames < 1 || s.frames > kMaxFrames20) err("frames out of range");
    if (!finite(s.fps) || s.fps <= 0) err("fps must be positive");
    if (s.attributes.empty()) err("attributes must not be empty");
    {
        std::set<AttributeId> seen;
        for (AttributeId a : s.attributes)
            if (!seen.insert(a).second) err("duplicate attribute " + attrText(a));
    }
    if (s.driveBase && !finite(s.baseValue)) err("baseValue must be finite");
    if (static_cast<int>(s.layers.size()) > kMaxLayers20) err("too many layers");
    for (std::size_t i = 0; i < s.layers.size(); ++i) {
        const Layer20& l = s.layers[i];
        std::string at = "layer " + std::to_string(i) + ": ";
        if (std::find(s.attributes.begin(), s.attributes.end(), l.attr) ==
            s.attributes.end())
            err(at + "attribute " + attrText(l.attr) + " not in sketch attributes");
        if (l.modK < 1 || l.modK > 1024) err(at + "modK out of range");
        if (l.rangeLo < 0 || (l.rangeHi >= 0 && l.rangeHi < l.rangeLo))
            err(at + "range invalid");
        for (int p = 0; p < kParamsPerLayer20; ++p) {
            const Hole20& h = holeAt(l, p);
            if (!finite(h.value) || !finite(h.lo) || !finite(h.hi))
                err(at + kParamNames[p] + " hole must be finite");
            else if (h.lo > h.hi)
                err(at + kParamNames[p] + " hole lo > hi");
            else if (h.value < h.lo - 1e-12 || h.value > h.hi + 1e-12)
                err(at + kParamNames[p] + " hole value outside bounds");
        }
    }
    return issues;
}

int holeCount(const Sketch20& s) noexcept {
    return static_cast<int>(s.layers.size()) * kParamsPerLayer20;
}
std::vector<double> sketchParams(const Sketch20& s) {
    std::vector<double> out;
    out.reserve(static_cast<std::size_t>(holeCount(s)));
    for (const Layer20& l : s.layers)
        for (int p = 0; p < kParamsPerLayer20; ++p) out.push_back(holeAt(l, p).value);
    return out;
}
std::string paramName(const Sketch20& s, int index) {
    if (index < 0 || index >= holeCount(s)) return "?";
    int layer = index / kParamsPerLayer20;
    int p = index % kParamsPerLayer20;
    return "L" + std::to_string(layer) + "." + attrText(s.layers[layer].attr) +
           "." + kParamNames[p];
}
std::vector<double> clampParams(const Sketch20& s, std::vector<double> params) {
    if (static_cast<int>(params.size()) != holeCount(s)) return params;
    for (std::size_t i = 0; i < s.layers.size(); ++i)
        for (int p = 0; p < kParamsPerLayer20; ++p) {
            const Hole20& h = holeAt(s.layers[i], p);
            double& v = params[i * kParamsPerLayer20 + p];
            v = finite(v) ? std::clamp(v, h.lo, h.hi) : h.value;
        }
    return params;
}
Sketch20 withParams(Sketch20 s, const std::vector<double>& params) {
    if (static_cast<int>(params.size()) != holeCount(s)) return s;
    std::vector<double> clamped = clampParams(s, params);
    for (std::size_t i = 0; i < s.layers.size(); ++i)
        for (int p = 0; p < kParamsPerLayer20; ++p)
            holeAt(s.layers[i], p).value = clamped[i * kParamsPerLayer20 + p];
    return s;
}

BakeResult20 renderSketch(const Sketch20& s, const std::vector<double>& params) {
    BakeResult20 r;
    r.issues = validateSketch(s);
    if (fx2::hasErrors(r.issues)) return r;
    if (static_cast<int>(params.size()) != holeCount(s)) {
        r.issues.push_back(Issue{true, "params size != hole count"});
        return r;
    }
    const int cols = static_cast<int>(s.attributes.size());
    std::vector<double> cells(
        static_cast<std::size_t>(s.frames) * s.fixtureCount * cols, kNaN);
    auto cell = [&](int fr, int fx, int col) -> double& {
        return cells[(static_cast<std::size_t>(fr) * s.fixtureCount + fx) * cols + col];
    };
    if (s.driveBase)
        std::fill(cells.begin(), cells.end(), clamp01(s.baseValue));
    std::vector<double> clamped = clampParams(s, params);
    for (std::size_t li = 0; li < s.layers.size(); ++li) {
        const Layer20& l = s.layers[li];
        int col = -1;
        for (int c = 0; c < cols; ++c)
            if (s.attributes[c] == l.attr) col = c;
        if (col < 0) continue;  // validateSketch already errors
        const double* pv = &clamped[li * kParamsPerLayer20];
        const double amp = pv[0], offset = pv[1], cycles = pv[2], phase = pv[3],
                     spatial = pv[4], width = pv[5];
        for (int fx = 0; fx < s.fixtureCount; ++fx) {
            if (!layerSelects(l, fx, s.fixtureCount)) continue;
            for (int fr = 0; fr < s.frames; ++fr) {
                double ph = cycles * (static_cast<double>(fr) / s.frames) +
                            spatial * fx + phase;
                double v = offset + amp * waveValue(l.wave, ph, width, l.seed, fr, fx);
                double& cur = cell(fr, fx, col);
                switch (l.blend) {
                    case Blend20::Replace: cur = v; break;
                    case Blend20::Add: cur = std::isnan(cur) ? v : cur + v; break;
                    case Blend20::Max: cur = std::isnan(cur) ? v : std::max(cur, v); break;
                    case Blend20::Min: cur = std::isnan(cur) ? v : std::min(cur, v); break;
                    case Blend20::Multiply: cur = std::isnan(cur) ? v : cur * v; break;
                }
            }
        }
    }
    for (double& c : cells)
        if (finite(c)) c = clamp01(c);
    r.baked = fx9::makeBake(s.fixtureCount, s.attributes, s.fps, std::move(cells));
    r.ok = true;
    return r;
}
BakeResult20 renderSketch(const Sketch20& s) {
    return renderSketch(s, sketchParams(s));
}

// ----------------------------------------------------------------- scoring
Score20 scoreAgainst(const fx9::BakedShow9& candidate,
                     const fx9::BakedShow9& target,
                     const std::vector<double>& frameWeights) {
    Score20 sc;
    if (candidate.fixtureCount != target.fixtureCount ||
        candidate.frameCount != target.frameCount ||
        candidate.attributes != target.attributes ||
        candidate.frames.size() != target.frames.size())
        return sc;
    if (!frameWeights.empty() &&
        static_cast<int>(frameWeights.size()) != target.frameCount)
        return sc;
    const int cols = static_cast<int>(target.attributes.size());
    sc.perFrameRmse.assign(static_cast<std::size_t>(target.frameCount), kNaN);
    std::map<AttributeId, std::pair<double, double>> perAttr;  // wse, w
    double wse = 0, wsum = 0, absSum = 0;
    for (int fr = 0; fr < target.frameCount; ++fr) {
        double fw = frameWeights.empty() ? 1.0 : std::max(0.0, frameWeights[fr]);
        double fse = 0;
        long long fn = 0;
        for (int fx = 0; fx < target.fixtureCount; ++fx)
            for (int c = 0; c < cols; ++c) {
                std::size_t idx =
                    (static_cast<std::size_t>(fr) * target.fixtureCount + fx) * cols + c;
                double t = target.frames[idx];
                if (std::isnan(t)) continue;
                double v = candidate.frames[idx];
                double err;
                if (std::isnan(v)) {
                    err = 1.0;
                    ++sc.undrivenMisses;
                } else {
                    err = v - t;
                }
                ++sc.cells;
                ++fn;
                fse += err * err;
                wse += fw * err * err;
                wsum += fw;
                absSum += std::abs(err);
                sc.maxAbs = std::max(sc.maxAbs, std::abs(err));
                auto& pa = perAttr[target.attributes[c]];
                pa.first += fw * err * err;
                pa.second += fw;
            }
        if (fn > 0) sc.perFrameRmse[fr] = std::sqrt(fse / fn);
    }
    sc.ok = true;
    sc.rmse = wsum > 0 ? std::sqrt(wse / wsum) : 0.0;
    sc.mae = sc.cells > 0 ? absSum / sc.cells : 0.0;
    for (auto& [a, pa] : perAttr)
        sc.perAttrRmse.push_back({a, pa.second > 0 ? std::sqrt(pa.first / pa.second) : 0.0});
    return sc;
}

// --------------------------------------------------------------- objective
namespace {

Objective20 objectiveFromBake(const Sketch20& s, const std::vector<double>& params,
                              const fx9::BakedShow9& baked,
                              const std::vector<Example20>& examples,
                              const fx19::PropertySet19& properties,
                              const Layout13& layout, const SynthConfig20& cfg,
                              const std::vector<double>& frameWeights) {
    Objective20 o;
    o.ok = true;
    if (!examples.empty()) {
        double wsum = 0, acc = 0;
        for (const Example20& ex : examples) {
            Score20 sc = scoreAgainst(baked, ex.target, frameWeights);
            if (!sc.ok) { o.ok = false; o.total = 1e18; return o; }
            double w = std::max(0.0, ex.weight);
            acc += w * sc.rmse;
            wsum += w;
        }
        o.exampleRmse = wsum > 0 ? acc / wsum : 0.0;
    }
    bool haveMargin = false;
    for (const fx19::NamedProperty19& prop : properties.properties) {
        fx19::CheckResult19 cr = fx19::checkFormula(baked, layout, prop.formula);
        if (!cr.ok || cr.verdict.truth == fx19::Truth19::Unknown) {
            ++o.unknowns;
            o.propertyPenalty += cfg.propertyWeight * 0.25;
        } else if (cr.verdict.truth == fx19::Truth19::False) {
            ++o.violations;
            double m = finite(cr.verdict.margin) ? cr.verdict.margin : -2.0;
            o.propertyPenalty += cfg.propertyWeight * (0.25 + std::min(2.0, -m));
        }
        if (cr.ok && finite(cr.verdict.margin)) {
            o.worstMargin = haveMargin ? std::min(o.worstMargin, cr.verdict.margin)
                                       : cr.verdict.margin;
            haveMargin = true;
        }
    }
    const int cols = static_cast<int>(baked.attributes.size());
    int dimCol = baked.attrColumn(attr::Dimmer);
    if (dimCol >= 0) {
        double sum = 0;
        long long n = 0;
        for (int fr = 0; fr < baked.frameCount; ++fr)
            for (int fx = 0; fx < baked.fixtureCount; ++fx) {
                double v = baked.at(fr, fx, dimCol);
                if (finite(v)) { sum += v; ++n; }
            }
        o.energy = n > 0 ? sum / n : 0.0;
    }
    {
        double sum = 0;
        long long n = 0;
        for (int fr = 1; fr < baked.frameCount; ++fr)
            for (int fx = 0; fx < baked.fixtureCount; ++fx)
                for (int c = 0; c < cols; ++c) {
                    double a = baked.at(fr - 1, fx, c), b = baked.at(fr, fx, c);
                    if (finite(a) && finite(b)) { sum += std::abs(b - a); ++n; }
                }
        o.slew = n > 0 ? sum / n : 0.0;
    }
    if (!s.layers.empty()) {
        double sum = 0;
        for (std::size_t i = 0; i < s.layers.size(); ++i)
            sum += std::abs(params[i * kParamsPerLayer20]);
        o.sparsity = sum / s.layers.size();
    }
    o.total = o.exampleRmse + o.propertyPenalty + cfg.energyWeight * o.energy +
              cfg.slewWeight * o.slew + cfg.sparsityWeight * o.sparsity;
    return o;
}

struct Optimizer {
    Sketch20 sketch;  // wave choices mutable during discrete search
    const std::vector<Example20>* examples;
    const fx19::PropertySet19* properties;
    const Layout13* layout;
    SynthConfig20 cfg;
    std::vector<double> frameWeights;
    int evaluations = 0;
    int budget = 0;  // absolute cap on `evaluations`

    Objective20 eval(const std::vector<double>& params) {
        ++evaluations;
        BakeResult20 r = renderSketch(sketch, params);
        if (!r.ok) {
            Objective20 o;
            o.total = 1e18;
            return o;
        }
        return objectiveFromBake(sketch, clampParams(sketch, params), r.baked,
                                 *examples, *properties, *layout, cfg, frameWeights);
    }

    // Nelder-Mead simplex in normalised hole coordinates (handles the
    // coupled cycles/phase/spatial directions coordinate descent stalls
    // on), then a greedy coordinate polish. Only improving results are
    // kept, so the result is never worse than the start.
    std::pair<std::vector<double>, Objective20> patternSearch(
        std::vector<double> params, int evalCap) {
        params = clampParams(sketch, params);
        {
            std::vector<int> freeIdx;
            for (std::size_t i = 0; i < sketch.layers.size(); ++i)
                for (int pp = 0; pp < kParamsPerLayer20; ++pp) {
                    const Hole20& h = holeAt(sketch.layers[i], pp);
                    if (!h.locked && h.hi > h.lo)
                        freeIdx.push_back(static_cast<int>(i) * kParamsPerLayer20 + pp);
                }
            const int dim = static_cast<int>(freeIdx.size());
            if (dim > 0 && evaluations < evalCap) {
                auto toParams = [&](const std::vector<double>& x) {
                    std::vector<double> out = params;
                    for (int d = 0; d < dim; ++d) {
                        int idx = freeIdx[static_cast<std::size_t>(d)];
                        const Hole20& h = holeAt(sketch.layers[idx / kParamsPerLayer20],
                                                 idx % kParamsPerLayer20);
                        out[static_cast<std::size_t>(idx)] =
                            h.lo + std::clamp(x[static_cast<std::size_t>(d)], 0.0, 1.0) *
                                       (h.hi - h.lo);
                    }
                    return out;
                };
                std::vector<double> x0(static_cast<std::size_t>(dim));
                for (int d = 0; d < dim; ++d) {
                    int idx = freeIdx[static_cast<std::size_t>(d)];
                    const Hole20& h = holeAt(sketch.layers[idx / kParamsPerLayer20],
                                             idx % kParamsPerLayer20);
                    x0[static_cast<std::size_t>(d)] =
                        (params[static_cast<std::size_t>(idx)] - h.lo) / (h.hi - h.lo);
                }
                struct Vertex { std::vector<double> x; double f; };
                std::vector<Vertex> simplex;
                simplex.push_back({x0, eval(toParams(x0)).total});
                for (int d = 0; d < dim && evaluations < evalCap; ++d) {
                    std::vector<double> x = x0;
                    double step = 0.15;
                    x[static_cast<std::size_t>(d)] +=
                        (x[static_cast<std::size_t>(d)] + step <= 1.0) ? step : -step;
                    simplex.push_back({x, eval(toParams(x)).total});
                }
                auto centroidOfBest = [&](int exclude) {
                    std::vector<double> c(static_cast<std::size_t>(dim), 0.0);
                    int n = 0;
                    for (int i = 0; i < static_cast<int>(simplex.size()); ++i) {
                        if (i == exclude) continue;
                        ++n;
                        for (int d = 0; d < dim; ++d)
                            c[static_cast<std::size_t>(d)] +=
                                simplex[static_cast<std::size_t>(i)].x[static_cast<std::size_t>(d)];
                    }
                    for (double& v : c) v /= std::max(1, n);
                    return c;
                };
                while (static_cast<int>(simplex.size()) == dim + 1 &&
                       evaluations < evalCap) {
                    std::sort(simplex.begin(), simplex.end(),
                              [](const Vertex& a, const Vertex& b) { return a.f < b.f; });
                    double diameter = 0;
                    for (int i = 1; i <= dim; ++i)
                        for (int d = 0; d < dim; ++d)
                            diameter = std::max(diameter, std::abs(
                                simplex[static_cast<std::size_t>(i)].x[static_cast<std::size_t>(d)] -
                                simplex[0].x[static_cast<std::size_t>(d)]));
                    if (diameter < 1e-4) break;
                    std::vector<double> cen = centroidOfBest(dim);
                    auto reflect = [&](double alpha) {
                        std::vector<double> x(static_cast<std::size_t>(dim));
                        for (int d = 0; d < dim; ++d)
                            x[static_cast<std::size_t>(d)] =
                                cen[static_cast<std::size_t>(d)] + alpha *
                                    (cen[static_cast<std::size_t>(d)] -
                                     simplex[static_cast<std::size_t>(dim)].x[static_cast<std::size_t>(d)]);
                        return x;
                    };
                    std::vector<double> xr = reflect(1.0);
                    double fr = eval(toParams(xr)).total;
                    if (fr < simplex[0].f) {
                        if (evaluations < evalCap) {
                            std::vector<double> xe = reflect(2.0);
                            double fe = eval(toParams(xe)).total;
                            simplex[static_cast<std::size_t>(dim)] =
                                fe < fr ? Vertex{xe, fe} : Vertex{xr, fr};
                        } else {
                            simplex[static_cast<std::size_t>(dim)] = {xr, fr};
                        }
                    } else if (fr < simplex[static_cast<std::size_t>(dim - 1)].f) {
                        simplex[static_cast<std::size_t>(dim)] = {xr, fr};
                    } else {
                        bool outside = fr < simplex[static_cast<std::size_t>(dim)].f;
                        std::vector<double> xc = reflect(outside ? 0.5 : -0.5);
                        if (evaluations >= evalCap) break;
                        double fc = eval(toParams(xc)).total;
                        if (fc < std::min(fr, simplex[static_cast<std::size_t>(dim)].f)) {
                            simplex[static_cast<std::size_t>(dim)] = {xc, fc};
                        } else {
                            // Shrink toward the best vertex.
                            for (int i = 1; i <= dim && evaluations < evalCap; ++i) {
                                for (int d = 0; d < dim; ++d)
                                    simplex[static_cast<std::size_t>(i)].x[static_cast<std::size_t>(d)] =
                                        simplex[0].x[static_cast<std::size_t>(d)] + 0.5 *
                                            (simplex[static_cast<std::size_t>(i)].x[static_cast<std::size_t>(d)] -
                                             simplex[0].x[static_cast<std::size_t>(d)]);
                                simplex[static_cast<std::size_t>(i)].f =
                                    eval(toParams(simplex[static_cast<std::size_t>(i)].x)).total;
                            }
                        }
                    }
                }
                std::sort(simplex.begin(), simplex.end(),
                          [](const Vertex& a, const Vertex& b) { return a.f < b.f; });
                if (!simplex.empty()) params = toParams(simplex[0].x);
            }
        }
        Objective20 best = eval(params);
        const int n = holeCount(sketch);
        std::vector<double> range(static_cast<std::size_t>(n), 0.0);
        std::vector<bool> locked(static_cast<std::size_t>(n), false);
        for (std::size_t i = 0; i < sketch.layers.size(); ++i)
            for (int p = 0; p < kParamsPerLayer20; ++p) {
                const Hole20& h = holeAt(sketch.layers[i], p);
                range[i * kParamsPerLayer20 + p] = h.hi - h.lo;
                locked[i * kParamsPerLayer20 + p] = h.locked || h.hi <= h.lo;
            }
        double fraction = 0.25;
        while (fraction >= 1e-4 && evaluations < evalCap) {
            bool improved = false;
            for (int i = 0; i < n && evaluations < evalCap; ++i) {
                if (locked[static_cast<std::size_t>(i)]) continue;
                double step = fraction * range[static_cast<std::size_t>(i)];
                if (step <= 0) continue;
                for (double dir : {1.0, -1.0}) {
                    if (evaluations >= evalCap) break;
                    std::vector<double> trial = params;
                    trial[static_cast<std::size_t>(i)] += dir * step;
                    trial = clampParams(sketch, trial);
                    if (trial[static_cast<std::size_t>(i)] ==
                        params[static_cast<std::size_t>(i)])
                        continue;
                    Objective20 o = eval(trial);
                    if (o.total < best.total - 1e-12) {
                        params = trial;
                        best = o;
                        improved = true;
                        break;  // move on; this coordinate will be revisited
                    }
                }
            }
            if (!improved) fraction *= 0.5;
        }
        return {params, best};
    }
};

std::vector<Wave20> waveChoices(const Layer20& l) {
    std::vector<Wave20> out{l.wave};
    for (Wave20 w : l.waveAlternatives)
        if (std::find(out.begin(), out.end(), w) == out.end()) out.push_back(w);
    return out;
}

}  // namespace

Objective20 evaluateObjective(const Sketch20& s, const std::vector<double>& params,
                              const std::vector<Example20>& examples,
                              const fx19::PropertySet19& properties,
                              const Layout13& layout, const SynthConfig20& cfg,
                              const std::vector<double>& frameWeights) {
    Objective20 o;
    o.total = 1e18;
    if (fx2::hasErrors(validateSketch(s))) return o;
    if (static_cast<int>(params.size()) != holeCount(s)) return o;
    BakeResult20 r = renderSketch(s, params);
    if (!r.ok) return o;
    return objectiveFromBake(s, clampParams(s, params), r.baked, examples,
                             properties, layout, cfg, frameWeights);
}

SynthResult20 synthesize(const Sketch20& sketch,
                         const std::vector<Example20>& examples,
                         const fx19::PropertySet19& properties,
                         const Layout13& layout, const SynthConfig20& cfg) {
    SynthResult20 res;
    res.sketch = sketch;
    res.issues = validateSketch(sketch);
    if (cfg.maxEvaluations < 1) res.issues.push_back(Issue{true, "maxEvaluations < 1"});
    if (cfg.restarts < 1) res.issues.push_back(Issue{true, "restarts < 1"});
    if (cfg.cegisIterations < 1) res.issues.push_back(Issue{true, "cegisIterations < 1"});
    if (!finite(cfg.propertyWeight) || cfg.propertyWeight < 0 ||
        !finite(cfg.energyWeight) || !finite(cfg.slewWeight) ||
        !finite(cfg.sparsityWeight) || !finite(cfg.targetRmse) || cfg.targetRmse < 0)
        res.issues.push_back(Issue{true, "synth config weights/target invalid"});
    for (const Example20& ex : examples)
        if (!shapeMatches(sketch, ex.target))
            res.issues.push_back(Issue{true, "example shape does not match sketch"});
    for (const fx19::NamedProperty19& p : properties.properties) {
        std::vector<Issue> vi = fx19::validateFormula(p.formula, sketch.fixtureCount);
        for (const Issue& i : vi)
            if (i.error) res.issues.push_back(Issue{true, "property '" + p.name + "': " + i.message});
    }
    if (fx2::hasErrors(res.issues)) {
        res.message = "invalid synthesis input";
        return res;
    }
    res.ok = true;

    Optimizer opt;
    opt.examples = &examples;
    opt.properties = &properties;
    opt.layout = &layout;
    opt.cfg = cfg;
    opt.frameWeights.assign(static_cast<std::size_t>(sketch.frames), 1.0);
    opt.budget = cfg.maxEvaluations;

    std::vector<double> bestParams = sketchParams(sketch);
    Sketch20 bestSketch = sketch;
    Objective20 bestObj;
    bestObj.total = kInf;
    std::set<int> allCounterexamples;
    const int rounds = properties.properties.empty() ? 1 : cfg.cegisIterations;

    for (int round = 0; round < rounds; ++round) {
        const int remaining = cfg.maxEvaluations - opt.evaluations;
        if (remaining <= 0) break;
        const int roundCap = opt.evaluations + std::max(1, remaining / (rounds - round));
        opt.sketch = bestSketch;

        // Discrete structure for this round.
        std::vector<std::vector<Wave20>> choices;
        long long combos = 1;
        for (const Layer20& l : sketch.layers) {
            choices.push_back(cfg.searchDiscrete ? waveChoices(l)
                                                 : std::vector<Wave20>{l.wave});
            combos *= static_cast<long long>(choices.back().size());
            if (combos > cfg.maxDiscreteCombos) break;
        }
        const bool enumerate = cfg.searchDiscrete && combos <= cfg.maxDiscreteCombos &&
                               combos > 1;

        auto runStarts = [&](int evalCap, const std::vector<double>& warm) {
            std::pair<std::vector<double>, Objective20> best{warm, Objective20{}};
            best.second.total = kInf;
            Rng20 rng(cfg.seed + 0x100000001b3ULL * static_cast<std::uint64_t>(round + 1) +
                      static_cast<std::uint64_t>(opt.evaluations));
            for (int start = 0; start < cfg.restarts; ++start) {
                if (opt.evaluations >= evalCap) break;
                int cap = opt.evaluations +
                          std::max(1, (evalCap - opt.evaluations) / (cfg.restarts - start));
                std::vector<double> init = warm;
                if (start == 1) {
                    init = sketchParams(sketch);
                } else if (start > 1) {
                    for (std::size_t i = 0; i < sketch.layers.size(); ++i)
                        for (int p = 0; p < kParamsPerLayer20; ++p) {
                            const Hole20& h = holeAt(sketch.layers[i], p);
                            if (!h.locked)
                                init[i * kParamsPerLayer20 + p] =
                                    h.lo + rng.unit() * (h.hi - h.lo);
                        }
                }
                auto got = opt.patternSearch(init, std::min(cap, evalCap));
                if (got.second.total < best.second.total) best = got;
            }
            return best;
        };

        if (enumerate) {
            std::vector<int> idx(sketch.layers.size(), 0);
            for (long long combo = 0; combo < combos; ++combo) {
                if (opt.evaluations >= roundCap) break;
                long long rem = combo;
                opt.sketch = bestSketch;
                for (std::size_t i = 0; i < sketch.layers.size(); ++i) {
                    std::size_t c = static_cast<std::size_t>(
                        rem % static_cast<long long>(choices[i].size()));
                    rem /= static_cast<long long>(choices[i].size());
                    opt.sketch.layers[i].wave = choices[i][c];
                }
                int cap = opt.evaluations +
                          std::max(1, static_cast<int>((roundCap - opt.evaluations) /
                                                       (combos - combo)));
                auto got = runStarts(cap, bestParams);
                if (got.second.total < bestObj.total) {
                    bestObj = got.second;
                    bestParams = got.first;
                    bestSketch = opt.sketch;
                }
            }
        } else {
            opt.sketch = bestSketch;
            auto got = runStarts(roundCap, bestParams);
            if (got.second.total < bestObj.total || round == 0) {
                bestObj = got.second;
                bestParams = got.first;
                bestSketch = opt.sketch;
            }
            // Greedy discrete swaps when enumeration is too large.
            if (cfg.searchDiscrete && combos > cfg.maxDiscreteCombos) {
                for (int pass = 0; pass < 2 && opt.evaluations < roundCap; ++pass) {
                    bool changed = false;
                    for (std::size_t i = 0; i < sketch.layers.size(); ++i) {
                        for (Wave20 w : waveChoices(sketch.layers[i])) {
                            if (w == bestSketch.layers[i].wave) continue;
                            if (opt.evaluations >= roundCap) break;
                            opt.sketch = bestSketch;
                            opt.sketch.layers[i].wave = w;
                            auto trial = opt.patternSearch(bestParams, roundCap);
                            if (trial.second.total < bestObj.total - 1e-12) {
                                bestObj = trial.second;
                                bestParams = trial.first;
                                bestSketch = opt.sketch;
                                changed = true;
                            }
                        }
                    }
                    if (!changed) break;
                }
            }
        }

        // Independent re-check of the round's best bake (never trust the
        // optimiser's own bookkeeping for the verdict).
        Sketch20 solved = withParams(bestSketch, bestParams);
        BakeResult20 rendered = renderSketch(solved);
        fx19::AuditReport19 audit =
            fx19::auditProperties(rendered.baked, layout, properties);
        CegisRound20 hist;
        hist.round = round;
        hist.evaluations = opt.evaluations;
        hist.violations = audit.failed;
        hist.unknowns = audit.unknown;
        hist.worstMargin = audit.worstMargin;
        if (!examples.empty())
            hist.exampleRmse = scoreAgainst(rendered.baked, examples[0].target).rmse;
        res.history.push_back(hist);

        const bool propsOk = audit.failed == 0 && audit.unknown == 0;
        const bool fitOk = examples.empty() || hist.exampleRmse <= cfg.targetRmse;
        if (propsOk && fitOk) break;
        if (round + 1 >= rounds) break;

        // CEGIS feedback: diagnose every violated property, up-weight the
        // counterexample frames (and neighbours) in the example fit, and
        // raise the property penalty for the next round.
        std::set<int> roundFrames;
        for (const fx19::NamedProperty19& prop : properties.properties) {
            fx19::CheckResult19 cr =
                fx19::checkFormula(rendered.baked, layout, prop.formula);
            if (cr.ok && cr.verdict.truth == fx19::Truth19::False) {
                fx19::Diagnosis19 d = fx19::diagnose(rendered.baked, layout, prop.formula);
                if (d.criticalFrame >= 0) roundFrames.insert(d.criticalFrame);
                std::vector<double> margins =
                    fx19::marginProfile(rendered.baked, layout, prop.formula);
                std::vector<std::pair<double, int>> worst;
                for (int fr = 0; fr < static_cast<int>(margins.size()); ++fr)
                    if (finite(margins[fr]) && margins[fr] < 0)
                        worst.push_back({margins[fr], fr});
                std::sort(worst.begin(), worst.end());
                for (std::size_t k = 0; k < worst.size() && k < 3; ++k)
                    roundFrames.insert(worst[k].second);
            }
        }
        res.history.back().counterexampleFrames.assign(roundFrames.begin(),
                                                       roundFrames.end());
        for (int fr : roundFrames) {
            allCounterexamples.insert(fr);
            for (int d = -1; d <= 1; ++d) {
                int f = fr + d;
                if (f >= 0 && f < sketch.frames)
                    opt.frameWeights[static_cast<std::size_t>(f)] =
                        std::min(1e6, opt.frameWeights[static_cast<std::size_t>(f)] *
                                          std::max(1.0, cfg.counterexampleBoost));
            }
        }
        opt.cfg.propertyWeight *= 2.0;
        // Objective values across rounds are not comparable (weights
        // changed); force the next round to re-baseline.
        bestObj.total = kInf;
    }

    res.sketch = withParams(bestSketch, bestParams);
    res.params = sketchParams(res.sketch);
    BakeResult20 rendered = renderSketch(res.sketch);
    res.baked = rendered.baked;
    res.audit = fx19::auditProperties(res.baked, layout, properties);
    res.objective = evaluateObjective(res.sketch, res.params, examples, properties,
                                      layout, cfg);
    if (!examples.empty()) res.score = scoreAgainst(res.baked, examples[0].target);
    res.counterexampleFrames.assign(allCounterexamples.begin(), allCounterexamples.end());
    res.evaluations = opt.evaluations;
    res.budgetExhausted = opt.evaluations >= cfg.maxEvaluations;
    const bool propsOk = res.audit.failed == 0 && res.audit.unknown == 0;
    const bool fitOk = examples.empty() || res.score.rmse <= cfg.targetRmse;
    res.success = propsOk && fitOk;
    if (res.success) {
        res.message = "synthesis proven: all properties true" +
                      std::string(examples.empty() ? "" : ", example RMSE within target");
    } else {
        std::ostringstream os;
        os << "synthesis did not reach the target:";
        if (!examples.empty() && !fitOk)
            os << " RMSE " << res.score.rmse << " > target " << cfg.targetRmse << ";";
        if (res.audit.failed > 0) os << " " << res.audit.failed << " propert"
                                     << (res.audit.failed == 1 ? "y" : "ies") << " violated;";
        if (res.audit.unknown > 0) os << " " << res.audit.unknown << " unknown;";
        if (res.budgetExhausted) os << " evaluation budget exhausted;";
        os << " best effort returned, not a pass";
        res.message = os.str();
    }
    return res;
}

// ------------------------------------------------------- sketch inference
namespace {

struct FitCandidate {
    Wave20 wave = Wave20::Const;
    double cycles = 0, phase = 0, spatial = 0, width = 0.5;
    double amp = 0, offset = 0, rmse = kInf;
};

// Fit value = offset + amp * wave(...) to `values` (frame x fixture,
// NaN = skip) by candidate grid + exact linear regression per candidate.
// Scoring uses a deterministic stride subsample capped at ~1024 cells;
// the winning candidate is re-regressed on every cell.
FitCandidate fitShape(const std::vector<double>& values, int frames, int fixtures) {
    struct Cell { int fr, fx; double y; };
    std::vector<Cell> cells;
    for (int fr = 0; fr < frames; ++fr)
        for (int fx = 0; fx < fixtures; ++fx) {
            double y = values[static_cast<std::size_t>(fr) * fixtures + fx];
            if (finite(y)) cells.push_back({fr, fx, y});
        }
    FitCandidate best;
    if (cells.empty()) return best;
    auto regress = [&](Wave20 w, double cycles, double phase, double spatial,
                       double width, const std::vector<Cell>& sample,
                       double& amp, double& offset) {
        double sw = 0, sy = 0, sww = 0, swy = 0, syy = 0;
        for (const Cell& c : sample) {
            double ph = cycles * (static_cast<double>(c.fr) / frames) +
                        spatial * c.fx + phase;
            double wv = waveValue(w, ph, width, 20, c.fr, c.fx);
            sw += wv; sy += c.y; sww += wv * wv; swy += wv * c.y; syy += c.y * c.y;
        }
        double n = static_cast<double>(sample.size());
        double varW = sww - sw * sw / n;
        if (varW < 1e-12) {
            amp = 0.0;
            offset = sy / n;
        } else {
            amp = (swy - sw * sy / n) / varW;
            offset = (sy - amp * sw) / n;
        }
        double sse = syy - 2 * offset * sy - 2 * amp * swy +
                     n * offset * offset + 2 * offset * amp * sw + amp * amp * sww;
        double rmse = std::sqrt(std::max(0.0, sse) / n);
        if (rmse < 1e-4) {
            // The sum-of-squares form suffers cancellation near an exact
            // fit; recompute directly so exact fits read ~0 (this is what
            // lets a constant column stay Const instead of losing to a
            // shape whose cancellation error happened to be smaller).
            double exact = 0;
            for (const Cell& c : sample) {
                double ph = cycles * (static_cast<double>(c.fr) / frames) +
                            spatial * c.fx + phase;
                double pred = offset + amp * waveValue(w, ph, width, 20, c.fr, c.fx);
                exact += (c.y - pred) * (c.y - pred);
            }
            rmse = std::sqrt(exact / n);
        }
        return rmse;
    };
    std::vector<Cell> sample;
    std::size_t stride = std::max<std::size_t>(1, cells.size() / 1024);
    for (std::size_t i = 0; i < cells.size(); i += stride) sample.push_back(cells[i]);

    // Constant candidate first: it wins ties against degenerate shapes.
    {
        double amp, offset;
        best.rmse = regress(Wave20::Const, 0, 0, 0, 0.5, sample, amp, offset);
        best.amp = 0.0;
        best.offset = offset;
        if (best.rmse < 1e-9) {  // exact constant: no shape can beat it
            double a2, o2;
            best.rmse = regress(Wave20::Const, 0, 0, 0, 0.5, cells, a2, o2);
            best.offset = o2;
            return best;
        }
    }
    const Wave20 waves[] = {Wave20::Sine, Wave20::Triangle, Wave20::SawUp,
                            Wave20::SawDown, Wave20::Square, Wave20::Pulse,
                            Wave20::Chase};
    const double cyclesGrid[] = {0.5, 1, 2, 3, 4, 6, 8, 12, 16, 24};
    std::vector<double> spatialGrid = {0.0, 0.5};
    if (fixtures > 1) {
        spatialGrid.push_back(1.0 / fixtures);
        spatialGrid.push_back(2.0 / fixtures);
        spatialGrid.push_back(-1.0 / fixtures);
    }
    for (Wave20 w : waves) {
        const double widths[] = {0.25, 0.5};
        int widthCount = (w == Wave20::Square || w == Wave20::Pulse ||
                          w == Wave20::Chase) ? 2 : 1;
        for (double cyc : cyclesGrid)
            for (double sp : spatialGrid)
                for (int wi = 0; wi < widthCount; ++wi)
                    for (int pi = 0; pi < 8; ++pi) {
                        double phase = pi / 8.0;
                        double amp, offset;
                        double rmse = regress(w, cyc, phase, sp, widths[wi],
                                              sample, amp, offset);
                        if (rmse < best.rmse - 1e-12) {
                            best = FitCandidate{w, cyc, phase, sp, widths[wi],
                                                amp, offset, rmse};
                        }
                    }
    }
    // Exact regression of the winner on all cells.
    double amp, offset;
    best.rmse = regress(best.wave, best.cycles, best.phase, best.spatial,
                        best.width, cells, amp, offset);
    if (best.wave == Wave20::Const) {
        best.amp = 0.0;
        best.offset = offset;
    } else {
        best.amp = amp;
        best.offset = offset;
    }
    return best;
}

Layer20 layerFromFit(AttributeId a, const FitCandidate& f, Blend20 blend) {
    Layer20 l;
    l.attr = a;
    l.wave = f.wave;
    l.blend = blend;
    l.amp = hole(f.amp, f.amp - 1.0, f.amp + 1.0);
    l.offset = hole(f.offset, f.offset - 0.75, f.offset + 0.75);
    l.cycles = hole(f.cycles, std::max(0.0, f.cycles - 2.0), f.cycles + 2.0,
                    f.wave == Wave20::Const);
    l.phase = hole(f.phase, 0.0, 1.0, f.wave == Wave20::Const);
    l.spatial = hole(f.spatial, -1.0, 1.0, f.wave == Wave20::Const);
    l.width = hole(f.width, 0.02, 0.98);
    if (f.wave == Wave20::Const) l.amp = hole(0.0, -0.1, 0.1, true);
    return l;
}

}  // namespace

InferResult20 inferSketch(const fx9::BakedShow9& target, const InferConfig20& cfg) {
    InferResult20 res;
    if (target.fixtureCount < 1 || target.frameCount < 1 || target.attributes.empty() ||
        target.frames.size() != static_cast<std::size_t>(target.frameCount) *
                                     target.fixtureCount * target.attributes.size()) {
        res.issues.push_back(Issue{true, "target bake shape invalid"});
        return res;
    }
    Sketch20 s;
    s.name = "Inferred";
    s.fixtureCount = target.fixtureCount;
    s.attributes = target.attributes;
    s.frames = target.frameCount;
    s.fps = target.fps > 0 ? target.fps : 30.0;
    const int cols = static_cast<int>(target.attributes.size());
    const int maxLayers = std::clamp(cfg.maxLayersPerAttr, 1, 8);

    for (int c = 0; c < cols; ++c) {
        std::vector<double> values(
            static_cast<std::size_t>(target.frameCount) * target.fixtureCount, kNaN);
        bool any = false;
        for (int fr = 0; fr < target.frameCount; ++fr)
            for (int fx = 0; fx < target.fixtureCount; ++fx) {
                double v = target.at(fr, fx, c);
                values[static_cast<std::size_t>(fr) * target.fixtureCount + fx] = v;
                if (finite(v)) any = true;
            }
        if (!any) continue;  // undriven column stays undriven
        FitCandidate fit = fitShape(values, target.frameCount, target.fixtureCount);
        s.layers.push_back(layerFromFit(target.attributes[c], fit, Blend20::Replace));
        // Greedy residual layers while they measurably help this column.
        for (int extra = 1; extra < maxLayers; ++extra) {
            BakeResult20 rendered = renderSketch(s);
            if (!rendered.ok) break;
            std::vector<double> residual(values.size(), kNaN);
            double se = 0;
            long long n = 0;
            for (int fr = 0; fr < target.frameCount; ++fr)
                for (int fx = 0; fx < target.fixtureCount; ++fx) {
                    double t = values[static_cast<std::size_t>(fr) * target.fixtureCount + fx];
                    if (!finite(t)) continue;
                    double v = rendered.baked.at(fr, fx, c);
                    double r = t - (finite(v) ? v : 0.0);
                    residual[static_cast<std::size_t>(fr) * target.fixtureCount + fx] = r;
                    se += r * r;
                    ++n;
                }
            double rmse = n > 0 ? std::sqrt(se / n) : 0.0;
            if (rmse <= cfg.stopRmse) break;
            FitCandidate rf = fitShape(residual, target.frameCount, target.fixtureCount);
            if (rf.rmse >= rmse - 1e-9) break;
            Sketch20 trial = s;
            trial.layers.push_back(
                layerFromFit(target.attributes[c], rf, Blend20::Add));
            BakeResult20 tr = renderSketch(trial);
            Score20 before = scoreAgainst(rendered.baked, target);
            Score20 after = scoreAgainst(tr.baked, target);
            if (!tr.ok || after.rmse >= before.rmse - 1e-12) break;
            s = trial;
        }
    }

    res.sketch = s;
    BakeResult20 rendered = renderSketch(s);
    res.baked = rendered.baked;
    res.score = scoreAgainst(res.baked, target);
    if (cfg.refine && !s.layers.empty() && res.score.rmse > cfg.stopRmse) {
        SynthConfig20 sc;
        sc.maxEvaluations = std::max(1, cfg.refineEvaluations);
        sc.restarts = 1;
        sc.seed = cfg.seed;
        sc.cegisIterations = 1;
        sc.targetRmse = cfg.stopRmse;
        SynthResult20 syn = synthesize(s, {Example20{target, 1.0}},
                                       fx19::PropertySet19{}, Layout13{}, sc);
        if (syn.ok && syn.score.rmse < res.score.rmse) {
            res.sketch = syn.sketch;
            res.baked = syn.baked;
            res.score = syn.score;
        }
    }
    res.perAttrRmse = res.score.perAttrRmse;
    res.ok = rendered.ok;
    return res;
}

// ------------------------------------------------------------- diagnostics
std::vector<HoleSensitivity20> analyzeHoles(
    const Sketch20& s, const std::vector<double>& params,
    const std::vector<Example20>& examples,
    const fx19::PropertySet19& properties, const Layout13& layout,
    const SynthConfig20& cfg) {
    std::vector<HoleSensitivity20> out;
    if (static_cast<int>(params.size()) != holeCount(s)) return out;
    std::vector<double> base = clampParams(s, params);
    for (std::size_t i = 0; i < s.layers.size(); ++i)
        for (int p = 0; p < kParamsPerLayer20; ++p) {
            int idx = static_cast<int>(i) * kParamsPerLayer20 + p;
            const Hole20& h = holeAt(s.layers[i], p);
            HoleSensitivity20 hs;
            hs.index = idx;
            hs.layer = static_cast<int>(i);
            hs.name = paramName(s, idx);
            hs.locked = h.locked;
            double range = h.hi - h.lo;
            double step = std::max(1e-6, 1e-4 * range);
            std::vector<double> plus = base, minus = base;
            plus[idx] = std::min(h.hi, base[idx] + step);
            minus[idx] = std::max(h.lo, base[idx] - step);
            double span = plus[idx] - minus[idx];
            if (span > 0) {
                double oPlus = evaluateObjective(s, plus, examples, properties,
                                                 layout, cfg).total;
                double oMinus = evaluateObjective(s, minus, examples, properties,
                                                  layout, cfg).total;
                hs.gradient = (oPlus - oMinus) / span;
            }
            hs.influence = std::abs(hs.gradient) * range;
            hs.dead = hs.influence < 1e-9;
            out.push_back(hs);
        }
    std::sort(out.begin(), out.end(), [](const HoleSensitivity20& a,
                                         const HoleSensitivity20& b) {
        return a.influence > b.influence;
    });
    return out;
}

Stationarity20 verifyLocalOptimum(const Sketch20& s,
                                  const std::vector<double>& params,
                                  const std::vector<Example20>& examples,
                                  const fx19::PropertySet19& properties,
                                  const Layout13& layout, const SynthConfig20& cfg,
                                  double epsFraction) {
    Stationarity20 st;
    if (static_cast<int>(params.size()) != holeCount(s) ||
        fx2::hasErrors(validateSketch(s)))
        return st;
    std::vector<double> base = clampParams(s, params);
    st.objective = evaluateObjective(s, base, examples, properties, layout, cfg).total;
    st.ok = true;
    st.bestImprovement = -kInf;
    for (std::size_t i = 0; i < s.layers.size(); ++i)
        for (int p = 0; p < kParamsPerLayer20; ++p) {
            const Hole20& h = holeAt(s.layers[i], p);
            if (h.locked || h.hi <= h.lo) continue;
            int idx = static_cast<int>(i) * kParamsPerLayer20 + p;
            double step = std::abs(epsFraction) * (h.hi - h.lo);
            for (double dir : {1.0, -1.0}) {
                std::vector<double> trial = base;
                trial[idx] = std::clamp(base[idx] + dir * step, h.lo, h.hi);
                if (trial[idx] == base[idx]) continue;
                double o = evaluateObjective(s, trial, examples, properties,
                                             layout, cfg).total;
                double gain = st.objective - o;
                if (gain > st.bestImprovement) {
                    st.bestImprovement = gain;
                    st.worstHole = idx;
                }
            }
        }
    if (st.bestImprovement == -kInf) st.bestImprovement = 0.0;
    st.stationary = st.bestImprovement <= 1e-12;
    if (st.stationary) st.worstHole = -1;
    return st;
}

// ------------------------------------------------------------------ Pareto
std::vector<ParetoPoint20> paretoSweep(const Sketch20& sketch,
                                       const std::vector<Example20>& examples,
                                       const fx19::PropertySet19& properties,
                                       const Layout13& layout,
                                       const SynthConfig20& cfg,
                                       const std::vector<double>& lambdas) {
    std::vector<ParetoPoint20> points;
    Sketch20 warm = sketch;
    for (double lambda : lambdas) {
        SynthConfig20 c = cfg;
        c.energyWeight = lambda;
        SynthResult20 r = synthesize(warm, examples, properties, layout, c);
        ParetoPoint20 pt;
        pt.lambda = lambda;
        pt.sketch = r.sketch;
        pt.exampleRmse = r.objective.exampleRmse;
        pt.energy = r.objective.energy;
        pt.violations = r.audit.failed;
        pt.success = r.success;
        points.push_back(pt);
        if (r.ok) warm = r.sketch;
    }
    for (std::size_t i = 0; i < points.size(); ++i)
        for (std::size_t j = 0; j < points.size(); ++j) {
            if (i == j) continue;
            const ParetoPoint20& a = points[j];
            const ParetoPoint20& b = points[i];
            bool le = a.exampleRmse <= b.exampleRmse + 1e-12 &&
                      a.energy <= b.energy + 1e-12 &&
                      a.violations <= b.violations;
            bool lt = a.exampleRmse < b.exampleRmse - 1e-12 ||
                      a.energy < b.energy - 1e-12 ||
                      a.violations < b.violations;
            if (le && lt) points[i].dominated = true;
        }
    return points;
}

// ------------------------------------------------------------ simplification
SimplifyResult20 simplifySketch(const Sketch20& s) {
    SimplifyResult20 res;
    res.sketch = s;
    // Canonicalise phase/spatial where the wrapped value stays in bounds.
    for (Layer20& l : res.sketch.layers) {
        for (Hole20* h : {&l.phase, &l.spatial}) {
            double wrapped = wrap01(h->value);
            if (wrapped != h->value && wrapped >= h->lo && wrapped <= h->hi) {
                h->value = wrapped;
                res.notes.push_back("wrapped phase/spatial into [0,1)");
            }
        }
    }
    // Merge Add layers with identical shape/selection (values add).
    bool merged = true;
    while (merged) {
        merged = false;
        auto& layers = res.sketch.layers;
        for (std::size_t i = 0; i < layers.size() && !merged; ++i)
            for (std::size_t j = i + 1; j < layers.size(); ++j) {
                const Layer20& a = layers[i];
                const Layer20& b = layers[j];
                if (a.blend != Blend20::Add || b.blend != Blend20::Add) continue;
                if (a.attr != b.attr || a.wave != b.wave || a.select != b.select ||
                    a.modK != b.modK || a.modR != b.modR || a.rangeLo != b.rangeLo ||
                    a.rangeHi != b.rangeHi || a.seed != b.seed)
                    continue;
                if (a.cycles.value != b.cycles.value || a.phase.value != b.phase.value ||
                    a.spatial.value != b.spatial.value || a.width.value != b.width.value)
                    continue;
                layers[i].amp.value += b.amp.value;
                layers[i].amp.lo = std::min(layers[i].amp.lo, layers[i].amp.value);
                layers[i].amp.hi = std::max(layers[i].amp.hi, layers[i].amp.value);
                layers[i].offset.value += b.offset.value;
                layers[i].offset.lo = std::min(layers[i].offset.lo, layers[i].offset.value);
                layers[i].offset.hi = std::max(layers[i].offset.hi, layers[i].offset.value);
                layers.erase(layers.begin() + static_cast<long>(j));
                ++res.mergedLayers;
                res.notes.push_back("merged duplicate Add layers on " + attrText(a.attr));
                merged = true;
                break;
            }
    }
    // Prune identity layers only where the cell is already driven, so
    // drivenness (NaN pattern) is preserved exactly.
    std::vector<Layer20> kept;
    for (const Layer20& l : res.sketch.layers) {
        bool identity = (l.blend == Blend20::Add && std::abs(l.amp.value) < 1e-12 &&
                         std::abs(l.offset.value) < 1e-12) ||
                        (l.blend == Blend20::Multiply && std::abs(l.amp.value) < 1e-12 &&
                         std::abs(l.offset.value - 1.0) < 1e-12);
        bool drivenBefore = res.sketch.driveBase;
        if (!drivenBefore)
            for (const Layer20& k : kept)
                if (k.attr == l.attr && k.select == Select20::All) drivenBefore = true;
        if (identity && drivenBefore) {
            ++res.removedLayers;
            res.notes.push_back("pruned identity layer on " + attrText(l.attr));
        } else {
            kept.push_back(l);
        }
    }
    res.sketch.layers = kept;
    return res;
}

// ---------------------------------------------------------------- text / AI
namespace {

std::string holeText(const Hole20& h) {
    return fmt(h.value) + "[" + fmt(h.lo) + "," + fmt(h.hi) + "]" +
           (h.locked ? "!" : "");
}
bool parseDouble(std::string_view tok, double& out) {
    if (tok == "nan") { out = kNaN; return true; }
    std::string s(tok);
    char* end = nullptr;
    out = std::strtod(s.c_str(), &end);
    return end && *end == '\0' && end != s.c_str();
}
bool parseHole(std::string_view tok, Hole20& out) {
    bool locked = false;
    if (!tok.empty() && tok.back() == '!') {
        locked = true;
        tok.remove_suffix(1);
    }
    std::size_t lb = tok.find('['), comma = tok.find(','), rb = tok.find(']');
    if (lb == std::string_view::npos || comma == std::string_view::npos ||
        rb != tok.size() - 1 || comma < lb)
        return false;
    double v, lo, hi;
    if (!parseDouble(tok.substr(0, lb), v) ||
        !parseDouble(tok.substr(lb + 1, comma - lb - 1), lo) ||
        !parseDouble(tok.substr(comma + 1, rb - comma - 1), hi))
        return false;
    out = Hole20{v, lo, hi, locked};
    return true;
}
std::vector<std::string> splitComma(std::string_view s) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start <= s.size()) {
        std::size_t pos = s.find(',', start);
        if (pos == std::string_view::npos) {
            out.push_back(std::string(s.substr(start)));
            break;
        }
        out.push_back(std::string(s.substr(start, pos - start)));
        start = pos + 1;
    }
    return out;
}
// Split a line on whitespace, keeping "quoted" spans together.
std::vector<std::string> tokenize(const std::string& line) {
    std::vector<std::string> out;
    std::string cur;
    bool quoted = false;
    for (char c : line) {
        if (c == '"') { quoted = !quoted; cur += c; }
        else if (!quoted && (c == ' ' || c == '\t')) {
            if (!cur.empty()) { out.push_back(cur); cur.clear(); }
        } else cur += c;
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}
std::string unquote(std::string s) {
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"')
        return s.substr(1, s.size() - 2);
    return s;
}

}  // namespace

std::string sketchToText(const Sketch20& s) {
    std::ostringstream os;
    os << "sketch20 name=\"" << s.name << "\" fixtures=" << s.fixtureCount
       << " frames=" << s.frames << " fps=" << fmt(s.fps)
       << " base=" << (s.driveBase ? fmt(s.baseValue) : "nan") << "\n";
    os << "attrs ";
    for (std::size_t i = 0; i < s.attributes.size(); ++i)
        os << (i ? "," : "") << attrText(s.attributes[i]);
    os << "\n";
    for (const Layer20& l : s.layers) {
        os << "layer " << attrText(l.attr) << ' ' << waveName(l.wave) << ' '
           << selectName(l.select) << ' ' << blendName(l.blend)
           << " amp=" << holeText(l.amp) << " offset=" << holeText(l.offset)
           << " cycles=" << holeText(l.cycles) << " phase=" << holeText(l.phase)
           << " spatial=" << holeText(l.spatial) << " width=" << holeText(l.width)
           << " seed=" << l.seed << " mod=" << l.modK << ',' << l.modR
           << " range=" << l.rangeLo << ',' << l.rangeHi;
        if (!l.waveAlternatives.empty()) {
            os << " alts=";
            for (std::size_t i = 0; i < l.waveAlternatives.size(); ++i)
                os << (i ? "," : "") << waveName(l.waveAlternatives[i]);
        }
        os << "\n";
    }
    return os.str();
}

bool sketchFromText(std::string_view text, Sketch20& out,
                    std::vector<Issue>* issues) {
    auto fail = [&](const std::string& m) {
        if (issues) issues->push_back(Issue{true, m});
        return false;
    };
    Sketch20 s;
    bool haveHeader = false, haveAttrs = false;
    std::istringstream in{std::string(text)};
    std::string line;
    while (std::getline(in, line)) {
        std::vector<std::string> tok = tokenize(line);
        if (tok.empty()) continue;
        if (tok[0] == "sketch20") {
            if (haveHeader) return fail("duplicate sketch20 header");
            haveHeader = true;
            for (std::size_t i = 1; i < tok.size(); ++i) {
                std::size_t eq = tok[i].find('=');
                if (eq == std::string::npos) return fail("bad header token " + tok[i]);
                std::string key = tok[i].substr(0, eq), val = tok[i].substr(eq + 1);
                double d;
                if (key == "name") s.name = unquote(val);
                else if (key == "fixtures") {
                    if (!parseDouble(val, d)) return fail("bad fixtures");
                    s.fixtureCount = static_cast<int>(d);
                } else if (key == "frames") {
                    if (!parseDouble(val, d)) return fail("bad frames");
                    s.frames = static_cast<int>(d);
                } else if (key == "fps") {
                    if (!parseDouble(val, s.fps)) return fail("bad fps");
                } else if (key == "base") {
                    if (!parseDouble(val, d)) return fail("bad base");
                    s.driveBase = finite(d);
                    s.baseValue = finite(d) ? d : 0.0;
                } else return fail("unknown header key " + key);
            }
        } else if (tok[0] == "attrs") {
            if (tok.size() != 2) return fail("attrs line needs one list");
            haveAttrs = true;
            s.attributes.clear();
            for (const std::string& name : splitComma(tok[1])) {
                AttributeId a;
                if (!attrFromText(name, a)) return fail("unknown attribute " + name);
                s.attributes.push_back(a);
            }
        } else if (tok[0] == "layer") {
            if (tok.size() < 5) return fail("layer line too short");
            Layer20 l;
            if (!attrFromText(tok[1], l.attr)) return fail("unknown layer attribute");
            if (!waveFromName(tok[2], l.wave)) return fail("unknown wave " + tok[2]);
            if (!selectFromName(tok[3], l.select)) return fail("unknown select " + tok[3]);
            if (!blendFromName(tok[4], l.blend)) return fail("unknown blend " + tok[4]);
            for (std::size_t i = 5; i < tok.size(); ++i) {
                std::size_t eq = tok[i].find('=');
                if (eq == std::string::npos) return fail("bad layer token " + tok[i]);
                std::string key = tok[i].substr(0, eq), val = tok[i].substr(eq + 1);
                bool ok = true;
                if (key == "amp") ok = parseHole(val, l.amp);
                else if (key == "offset") ok = parseHole(val, l.offset);
                else if (key == "cycles") ok = parseHole(val, l.cycles);
                else if (key == "phase") ok = parseHole(val, l.phase);
                else if (key == "spatial") ok = parseHole(val, l.spatial);
                else if (key == "width") ok = parseHole(val, l.width);
                else if (key == "seed") {
                    char* end = nullptr;
                    unsigned long long v = std::strtoull(val.c_str(), &end, 10);
                    ok = end && *end == '\0';
                    l.seed = v;
                } else if (key == "mod" || key == "range") {
                    std::vector<std::string> parts = splitComma(val);
                    double a, b;
                    ok = parts.size() == 2 && parseDouble(parts[0], a) &&
                         parseDouble(parts[1], b);
                    if (ok && key == "mod") { l.modK = (int)a; l.modR = (int)b; }
                    if (ok && key == "range") { l.rangeLo = (int)a; l.rangeHi = (int)b; }
                } else if (key == "alts") {
                    for (const std::string& name : splitComma(val)) {
                        Wave20 w;
                        if (!waveFromName(name, w)) return fail("unknown alt wave " + name);
                        l.waveAlternatives.push_back(w);
                    }
                } else return fail("unknown layer key " + key);
                if (!ok) return fail("bad layer value " + tok[i]);
            }
            s.layers.push_back(l);
        } else {
            return fail("unknown line kind " + tok[0]);
        }
    }
    if (!haveHeader || !haveAttrs) return fail("missing sketch20 header or attrs");
    std::vector<Issue> vi = validateSketch(s);
    if (fx2::hasErrors(vi)) {
        if (issues) issues->insert(issues->end(), vi.begin(), vi.end());
        return false;
    }
    out = s;  // atomic: only assigned on full success
    return true;
}

SketchSuggestion20 suggestSketch(std::string_view intent, int fixtureCount,
                                 const fx2::TeachLog* teach) {
    SketchSuggestion20 sug;
    std::string text = lower(intent);
    Sketch20 s;
    s.name = "Suggested";
    s.fixtureCount = std::clamp(fixtureCount, 1, kMaxFixtures20);
    s.frames = 300;
    s.fps = 30.0;
    auto dimmerLayer = [&](Wave20 w, double cycles, double spatial) {
        Layer20 l;
        l.attr = attr::Dimmer;
        l.wave = w;
        l.amp = hole(0.7, 0.0, 1.0);
        l.offset = hole(0.15, 0.0, 0.8);
        l.cycles = hole(cycles, 0.0, 32.0);
        l.spatial = hole(spatial, -1.0, 1.0);
        l.waveAlternatives = {Wave20::Triangle, Wave20::Pulse};
        return l;
    };
    double confidence = 0.45;
    std::string why = "default gentle sine wash";
    bool rainbow = contains(text, "rainbow") || contains(text, "arcobaleno") ||
                   contains(text, "colour") || contains(text, "color") ||
                   contains(text, "colore");
    if (contains(text, "blackout") || contains(text, "buio")) {
        Layer20 l;
        l.wave = Wave20::Const;
        l.amp = hole(0.0, 0.0, 0.1, true);
        l.offset = hole(0.0, 0.0, 0.05);
        s.layers = {l};
        s.attributes = {attr::Dimmer};
        confidence = 0.8;
        why = "blackout intent -> constant zero sketch";
    } else if (contains(text, "chase") || contains(text, "insegu") ||
               contains(text, "corsa") || contains(text, "wave across") ||
               contains(text, "onda")) {
        double sp = s.fixtureCount > 1 ? 2.0 / s.fixtureCount : 0.0;
        s.layers = {dimmerLayer(Wave20::Chase, 4.0, sp)};
        s.attributes = {attr::Dimmer};
        confidence = 0.75;
        why = "chase/wave intent -> travelling chase layer with spatial phase";
    } else if (contains(text, "strobe") || contains(text, "strobo")) {
        Layer20 l = dimmerLayer(Wave20::Square, 8.0, 0.0);
        l.width = hole(0.25, 0.02, 0.5);
        s.layers = {l};
        s.attributes = {attr::Dimmer, attr::Strobe};
        Layer20 st;
        st.attr = attr::Strobe;
        st.wave = Wave20::Const;
        st.amp = hole(0.0, 0.0, 0.2, true);
        st.offset = hole(0.08, 0.0, 0.2);  // ~2 Hz on the fx9 scale, capped hole
        s.layers.push_back(st);
        confidence = 0.7;
        why = "strobe intent -> square dimmer + capped strobe hole (verify with fx19)";
    } else if (rainbow) {
        s.attributes = {attr::Dimmer, attr::Red, attr::Green, attr::Blue};
        s.layers = {dimmerLayer(Wave20::Sine, 2.0, 0.0)};
        s.layers[0].amp = hole(0.2, 0.0, 0.6);
        s.layers[0].offset = hole(0.75, 0.3, 1.0);
        const AttributeId rgb[] = {attr::Red, attr::Green, attr::Blue};
        for (int i = 0; i < 3; ++i) {
            Layer20 l;
            l.attr = rgb[i];
            l.wave = Wave20::Sine;
            l.amp = hole(0.5, 0.0, 1.0);
            l.offset = hole(0.5, 0.0, 1.0);
            l.cycles = hole(2.0, 0.0, 32.0);
            l.phase = hole(i / 3.0, 0.0, 1.0);
            l.spatial = hole(s.fixtureCount > 1 ? 1.0 / s.fixtureCount : 0.0,
                             -1.0, 1.0);
            s.layers.push_back(l);
        }
        confidence = 0.75;
        why = "colour intent -> RGB sine layers 120 degrees apart over a wash";
    } else if (contains(text, "theatre") || contains(text, "teatro") ||
               contains(text, "calm") || contains(text, "calma") ||
               contains(text, "slow") || contains(text, "lento") ||
               contains(text, "ambient")) {
        s.layers = {dimmerLayer(Wave20::Sine, 1.0, 0.0)};
        s.attributes = {attr::Dimmer};
        confidence = 0.7;
        why = "calm/theatre intent -> one slow sine cycle";
    } else if (contains(text, "club") || contains(text, "fast") ||
               contains(text, "veloce") || contains(text, "energy") ||
               contains(text, "energia")) {
        double sp = s.fixtureCount > 1 ? 4.0 / s.fixtureCount : 0.0;
        s.layers = {dimmerLayer(Wave20::Pulse, 12.0, sp)};
        s.attributes = {attr::Dimmer};
        confidence = 0.7;
        why = "club/energy intent -> fast travelling pulses";
    } else {
        s.layers = {dimmerLayer(Wave20::Sine, 2.0, 0.0)};
        s.attributes = {attr::Dimmer};
    }
    if (teach) confidence += teach->bias();
    sug.sketch = s;
    sug.confidence = std::clamp(confidence, 0.05, 0.95);
    sug.rationale = why + "; candidate only — preview, then synthesise/verify";
    return sug;
}

std::string explainSynthesis(const SynthResult20& r) {
    std::ostringstream os;
    os << (r.success ? "Synthesis proven. " : "Synthesis NOT proven. ")
       << r.message << ". Evaluations " << r.evaluations << " over "
       << r.history.size() << " CEGIS round(s)";
    if (!r.counterexampleFrames.empty()) {
        os << "; counterexample frames fed back:";
        for (int fr : r.counterexampleFrames) os << ' ' << fr;
    }
    os << ". Audit: " << r.audit.passed << " passed, " << r.audit.failed
       << " failed, " << r.audit.unknown << " unknown";
    if (r.score.ok) os << "; example RMSE " << r.score.rmse;
    os << '.';
    return os.str();
}
std::string explainInference(const InferResult20& r) {
    std::ostringstream os;
    os << "Inferred sketch with " << r.sketch.layers.size() << " layer(s) for "
       << r.sketch.fixtureCount << " fixtures x " << r.sketch.frames
       << " frames; RMSE " << r.score.rmse << " over " << r.score.cells
       << " driven cells";
    for (auto& [a, rmse] : r.perAttrRmse)
        os << "; " << attrText(a) << ' ' << rmse;
    os << '.';
    return os.str();
}
std::string explainPareto(const std::vector<ParetoPoint20>& pts) {
    std::ostringstream os;
    os << "Pareto sweep: " << pts.size() << " point(s), frontier:";
    bool any = false;
    for (const ParetoPoint20& p : pts)
        if (!p.dominated) {
            any = true;
            os << " [lambda " << p.lambda << " rmse " << p.exampleRmse
               << " energy " << p.energy << " violations " << p.violations << ']';
        }
    if (!any) os << " none";
    os << '.';
    return os.str();
}

}  // namespace lumen::fx20

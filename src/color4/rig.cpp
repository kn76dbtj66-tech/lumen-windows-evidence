// LUMEN color4 — rig spatial assignment + cross-fixture matching.
#include "lumen/color4/rig.hpp"

#include "lumen/color/temperature.hpp"
#include "lumen/color3/fade.hpp"
#include "lumen/color4/picker.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::color4 {
namespace {
using color::clamp01;
using color::clampd;
constexpr double kPi = 3.14159265358979323846;
double sane(double v, double fb = 0.0) { return std::isfinite(v) ? v : fb; }
// Deterministic splitmix64 hash -> [0,1)
double hash01(std::uint64_t seed, std::size_t i, std::uint64_t salt) {
    std::uint64_t z = seed + 0x9e3779b97f4a7c15ULL * (i + 1) + salt * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    z ^= z >> 31;
    return static_cast<double>(z >> 11) / static_cast<double>(1ULL << 53);
}
Srgb paletteAt(const std::vector<Srgb>& palette, double t01) {
    if (palette.empty()) return {1, 1, 1};
    if (palette.size() == 1) return palette.front().clamped();
    return color3::gradientAt(palette, clamp01(sane(t01)),
                              color3::InterpSpace::OkLab);
}
} // namespace

const char* spatialPatternName(SpatialPattern p) {
    switch (p) {
        case SpatialPattern::Solid: return "solid";
        case SpatialPattern::LinearX: return "linear-x";
        case SpatialPattern::LinearY: return "linear-y";
        case SpatialPattern::LinearZ: return "linear-z";
        case SpatialPattern::LinearAngle: return "linear-angle";
        case SpatialPattern::Radial: return "radial";
        case SpatialPattern::Angular: return "angular";
        case SpatialPattern::MirrorX: return "mirror-x";
        case SpatialPattern::Alternating: return "alternating";
        case SpatialPattern::CheckerXZ: return "checker-xz";
    }
    return "solid";
}

std::vector<RigAssignment> assignRigColors(const std::vector<RigFixture>& fixtures,
                                           const RigAssignOptions& opts) {
    std::vector<RigAssignment> out;
    if (fixtures.empty()) return out;
    const std::vector<Srgb> palette = opts.palette.empty()
        ? std::vector<Srgb>{{1, 1, 1}} : opts.palette;
    double cx = sane(opts.centerX), cy = sane(opts.centerY), cz = sane(opts.centerZ);
    if (opts.autoCenter) {
        cx = cy = cz = 0;
        for (const auto& f : fixtures) { cx += sane(f.x); cy += sane(f.y); cz += sane(f.z); }
        const double n = static_cast<double>(fixtures.size());
        cx /= n; cy /= n; cz /= n;
    }
    // Axis projections for auto-ranging.
    auto project = [&](const RigFixture& f) {
        switch (opts.pattern) {
            case SpatialPattern::LinearY: return sane(f.y);
            case SpatialPattern::LinearZ: return sane(f.z);
            case SpatialPattern::LinearAngle: {
                const double a = sane(opts.angleDeg) * kPi / 180.0;
                return (sane(f.x) - cx) * std::cos(a) + (sane(f.y) - cy) * std::sin(a);
            }
            case SpatialPattern::Radial:
                return std::sqrt(std::pow(sane(f.x) - cx, 2) + std::pow(sane(f.y) - cy, 2) +
                                 std::pow(sane(f.z) - cz, 2));
            case SpatialPattern::MirrorX: return std::abs(sane(f.x) - cx);
            default: return sane(f.x);
        }
    };
    double lo = 1e100, hi = -1e100;
    for (const auto& f : fixtures) {
        const double v = project(f);
        lo = std::min(lo, v); hi = std::max(hi, v);
    }
    const double spread = sane(opts.spread) > 0 ? sane(opts.spread) : (hi - lo);
    for (std::size_t i = 0; i < fixtures.size(); ++i) {
        const RigFixture& f = fixtures[i];
        double t = 0.0;
        switch (opts.pattern) {
            case SpatialPattern::Solid: t = 0; break;
            case SpatialPattern::Alternating:
                t = palette.size() > 1
                        ? static_cast<double>(i % palette.size()) /
                              static_cast<double>(palette.size() - 1)
                        : 0.0;
                break;
            case SpatialPattern::CheckerXZ: {
                const long long gx = static_cast<long long>(std::floor(sane(f.x)));
                const long long gz = static_cast<long long>(std::floor(sane(f.z)));
                t = ((gx + gz) & 1LL) ? 1.0 : 0.0;
                break;
            }
            case SpatialPattern::Angular: {
                const double ang = std::atan2(sane(f.y) - cy, sane(f.x) - cx);
                t = color::normalizeHueDeg(ang * 180.0 / kPi) / 360.0;
                break;
            }
            case SpatialPattern::Radial:
            case SpatialPattern::MirrorX:
                t = spread > 1e-12 ? project(f) / spread : 0.0;
                break;
            default:
                t = spread > 1e-12 ? (project(f) - lo) / spread : 0.5;
                if (sane(opts.spread) > 0) t = 0.5 + (project(f) - (lo + hi) / 2.0) / spread;
                break;
        }
        t = clamp01(t);
        if (opts.reverse) t = 1.0 - t;
        double tp = t + sane(opts.phase);
        if (tp > 1.0) tp -= std::floor(tp); // wrap phase (t=1, phase=0 stays at end)
        Srgb c = paletteAt(palette, tp);
        if (opts.jitterHueDeg != 0 || opts.jitterLightness != 0) {
            color::Lch lch = color::labToLch(color::srgbToLab(c));
            lch.hDeg = color::normalizeHueDeg(
                lch.hDeg + (hash01(opts.seed, i, 1) * 2 - 1) * sane(opts.jitterHueDeg));
            lch.l = clampd(lch.l + (hash01(opts.seed, i, 2) * 2 - 1) *
                                       sane(opts.jitterLightness), 0, 100);
            c = color::labToSrgb(color::lchToLab(clampLchToSrgbGamut(lch)));
        }
        RigAssignment a;
        a.fixtureId = f.id;
        a.color = c.clamped();
        a.intensity = clamp01(sane(opts.intensity, 1.0)) *
                      clamp01(sane(f.maxIntensity, 1.0));
        a.t01 = t;
        out.push_back(a);
    }
    return out;
}

std::vector<RigAssignment> assignByRole(const std::vector<RigFixture>& fixtures,
                                        const std::map<std::string, Srgb>& roleColors,
                                        const Srgb& fallback, double intensity) {
    std::vector<RigAssignment> out;
    for (const RigFixture& f : fixtures) {
        const auto it = roleColors.find(f.role);
        RigAssignment a;
        a.fixtureId = f.id;
        a.color = (it != roleColors.end() ? it->second : fallback).clamped();
        a.intensity = clamp01(sane(intensity, 1.0)) * clamp01(sane(f.maxIntensity, 1.0));
        out.push_back(a);
    }
    return out;
}
std::vector<RigAssignment> assignTwoZone(const std::vector<RigFixture>& fixtures,
                                         double zThreshold, const Srgb& front,
                                         const Srgb& back, double intensity) {
    std::vector<RigAssignment> out;
    for (const RigFixture& f : fixtures) {
        RigAssignment a;
        a.fixtureId = f.id;
        const bool isFront = sane(f.z) <= sane(zThreshold);
        a.color = (isFront ? front : back).clamped();
        a.t01 = isFront ? 0.0 : 1.0;
        a.intensity = clamp01(sane(intensity, 1.0)) * clamp01(sane(f.maxIntensity, 1.0));
        out.push_back(a);
    }
    return out;
}

UniformityReport rigUniformity(const std::vector<Srgb>& colors) {
    UniformityReport r;
    if (colors.size() < 2) return r;
    color::Lab centroid{0, 0, 0};
    std::vector<color::Lab> labs;
    for (const Srgb& c : colors) {
        labs.push_back(color::srgbToLab(c.clamped()));
        centroid.l += labs.back().l; centroid.a += labs.back().a; centroid.b += labs.back().b;
    }
    const double n = static_cast<double>(labs.size());
    centroid = {centroid.l / n, centroid.a / n, centroid.b / n};
    double sum = 0;
    for (const color::Lab& l : labs) {
        const double d = color::deltaE2000(l, centroid);
        sum += d;
        r.maxDeltaE = std::max(r.maxDeltaE, d);
    }
    r.meanDeltaE = sum / n;
    r.score = clamp01(std::exp(-r.meanDeltaE / 5.0));
    return r;
}

namespace {
struct Solved {
    std::vector<FixtureMatchResult> fixtures;
    double meanDE = 0, maxDE = 0, power = 0;
    bool anyRescaled = false;
};
Solved solveAll(const std::vector<FixtureMatchInput>& inputs, const Xyz& target) {
    Solved s;
    double sum = 0;
    for (const FixtureMatchInput& in : inputs) {
        FixtureMatchResult fr;
        fr.id = in.id;
        const color::MixResult mix = color::solveMix(in.emitters, target);
        fr.drives = mix.drives;
        fr.achieved = mix.achieved;
        fr.deltaE = mix.deltaE;
        fr.powerWatts = mix.powerWatts;
        fr.rescaled = mix.rescaled;
        s.anyRescaled = s.anyRescaled || mix.rescaled;
        s.maxDE = std::max(s.maxDE, mix.deltaE);
        s.power += mix.powerWatts;
        sum += mix.deltaE;
        s.fixtures.push_back(fr);
    }
    s.meanDE = inputs.empty() ? 0 : sum / static_cast<double>(inputs.size());
    return s;
}
RigMatchReport matchImpl(const std::vector<FixtureMatchInput>& inputs, const Srgb& requested,
                         const Xyz& requestedXyz, double intensity, double tolerance) {
    RigMatchReport rep;
    rep.requested = requested.clamped();
    rep.common = rep.requested;
    if (inputs.empty()) { rep.note = "no fixtures"; return rep; }
    for (const auto& in : inputs)
        if (in.emitters.emitters.empty()) { rep.note = "fixture without emitters: " + in.id; return rep; }
    intensity = clamp01(sane(intensity, 1.0));
    tolerance = std::abs(sane(tolerance, 2.0));
    // Candidate targets: scale chroma (toward D65 grey at same L*) and
    // intensity. Prefer highest (intensity, then chroma) within tolerance;
    // otherwise the candidate with lowest max deltaE.
    const color::Lch baseLch = color::labToLch(color::xyzToLab(requestedXyz));
    struct Cand { double chromaScale, intScale; Xyz xyz; Solved solved; };
    std::vector<Cand> cands;
    for (double cs : {1.0, 0.9, 0.8, 0.7, 0.6, 0.5, 0.4, 0.3, 0.2, 0.1, 0.0}) {
        for (double is : {1.0, 0.85, 0.7, 0.55, 0.4, 0.25}) {
            Xyz xyz;
            if (cs >= 0.999) xyz = requestedXyz;
            else xyz = color::labToXyz(color::lchToLab({baseLch.l, baseLch.c * cs, baseLch.hDeg}));
            xyz = xyz * (intensity * is);
            cands.push_back({cs, is, xyz, solveAll(inputs, xyz)});
        }
    }
    const Cand* chosen = nullptr;
    for (const Cand& c : cands) { // ordered best-first by construction loops? cs outer
        if (c.solved.maxDE <= tolerance && !c.solved.anyRescaled) { chosen = &c; break; }
    }
    if (!chosen) {
        // Re-rank: among in-tolerance prefer max intensity*chroma product.
        double bestScore = -1;
        for (const Cand& c : cands) {
            if (c.solved.maxDE > tolerance) continue;
            const double score = c.intScale * 2.0 + c.chromaScale;
            if (score > bestScore) { bestScore = score; chosen = &c; }
        }
    }
    if (!chosen) {
        chosen = &*std::min_element(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) {
            return a.solved.maxDE < b.solved.maxDE;
        });
    }
    rep.chromaScale = chosen->chromaScale;
    rep.intensity = intensity * chosen->intScale;
    rep.target = chosen->xyz;
    // Common colour preview at full scale (undo intensity for display).
    rep.common = rep.intensity > 1e-9
        ? color::xyzToSrgb(chosen->xyz * (1.0 / std::max(rep.intensity, 1e-9)))
        : rep.requested;
    if (chosen->chromaScale >= 0.999 && chosen->intScale >= 0.999) rep.common = rep.requested;
    rep.fixtures = chosen->solved.fixtures;
    rep.meanDeltaE = chosen->solved.meanDE;
    rep.maxDeltaE = chosen->solved.maxDE;
    rep.totalPowerWatts = chosen->solved.power;
    rep.withinTolerance = rep.maxDeltaE <= tolerance;
    std::vector<Srgb> achievedColors;
    for (const auto& f : rep.fixtures) achievedColors.push_back(color::xyzToSrgb(f.achieved));
    rep.uniformityScore = rigUniformity(achievedColors).score;
    if (rep.withinTolerance && chosen->chromaScale >= 0.999 && chosen->intScale >= 0.999)
        rep.note = "all fixtures reach the requested colour";
    else if (rep.withinTolerance)
        rep.note = "common colour desaturated/dimmed so every fixture can reach it";
    else
        rep.note = "no common colour within tolerance; closest match reported";
    return rep;
}
} // namespace

RigMatchReport matchColorAcrossRig(const std::vector<FixtureMatchInput>& inputs,
                                   const Srgb& target, double intensity,
                                   double toleranceDeltaE) {
    return matchImpl(inputs, target, color::srgbToXyz(target.clamped()), intensity,
                     toleranceDeltaE);
}
RigMatchReport matchWhiteAcrossRig(const std::vector<FixtureMatchInput>& inputs,
                                   double kelvin, double duv, double intensity,
                                   double toleranceDeltaE) {
    const Xy xy = kelvinDuvToXy(kelvin, duv);
    const Xyz xyz = color::XyY{xy.x, xy.y, 1.0}.toXyz();
    return matchImpl(inputs, color::xyzToSrgb(xyz), xyz, intensity, toleranceDeltaE);
}
std::vector<double> equalizeIntensityScales(const std::vector<Xyz>& achieved) {
    std::vector<double> out(achieved.size(), 1.0);
    double minY = 1e100;
    for (const Xyz& x : achieved) if (x.y > 1e-12) minY = std::min(minY, x.y);
    if (minY >= 1e99) return out;
    for (std::size_t i = 0; i < achieved.size(); ++i)
        if (achieved[i].y > 1e-12) out[i] = clamp01(minY / achieved[i].y);
    return out;
}

} // namespace lumen::color4

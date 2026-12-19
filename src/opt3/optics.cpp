// LUMEN opt3 optical chain — see header. Documented approximations.
#include "lumen/opt3/optics.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::opt3 {
using modules::clamp01;
using modules::clampd;
using modules::deg2rad;
using modules::kPi;
using modules::lerp;
using modules::rad2deg;

namespace {
Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
void basis(Vec3 axis, Vec3& u, Vec3& v) {
    Vec3 a = axis.normalized();
    Vec3 ref = std::abs(a.y) < 0.9 ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
    u = cross(ref, a).normalized();
    v = cross(a, u).normalized();
}
double smoothstep(double e0, double e1, double x) {
    double t = clamp01((x - e0) / std::max(e1 - e0, 1e-9));
    return t * t * (3.0 - 2.0 * t);
}
// Deterministic hash noise 0..1 on integer lattice (breakup/leaves).
double hash2(int x, int y, std::uint32_t seed) {
    std::uint32_t h = seed * 2654435761u ^
                      static_cast<std::uint32_t>(x) * 374761393u ^
                      static_cast<std::uint32_t>(y) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<double>((h ^ (h >> 16)) & 0xffffff) / 16777216.0;
}
double valueNoise(double x, double y, std::uint32_t seed) {
    int xi = static_cast<int>(std::floor(x)), yi = static_cast<int>(std::floor(y));
    double xf = x - xi, yf = y - yi;
    double sx = xf * xf * (3 - 2 * xf), sy = yf * yf * (3 - 2 * yf);
    return lerp(lerp(hash2(xi, yi, seed), hash2(xi + 1, yi, seed), sx),
                lerp(hash2(xi, yi + 1, seed), hash2(xi + 1, yi + 1, seed), sx), sy);
}
} // namespace

// --------------------------------------------------------------------- frost
FixturePhotometry applyFrost(const FixturePhotometry& f, const FrostParams& p) {
    double x = clamp01(p.insertion01);
    if (x <= 0) return f;
    FixturePhotometry out = f;
    double targetBeam = std::max(p.maxBeamAngleDeg, f.beamAngleDeg);
    // Log-angle interpolation: halfway frost already opens the beam a lot,
    // matching how a real frost filter behaves on insertion.
    out.beamAngleDeg = std::exp(lerp(std::log(f.beamAngleDeg), std::log(targetBeam), x));
    double fieldRatio = f.beamAngleDeg > 0 ? f.fieldAngleDeg / f.beamAngleDeg : 1.6;
    double targetField = std::min(targetBeam * lerp(fieldRatio, 1.35, x), 165.0);
    out.fieldAngleDeg = std::exp(lerp(std::log(std::max(f.fieldAngleDeg, 0.1)),
                                      std::log(targetField), x));
    out.fieldAngleDeg = std::max(out.fieldAngleDeg, out.beamAngleDeg * 1.05);
    out.cutoffAngleDeg = 0;
    if (x > 0.5) out.profile = Profile::Gaussian; // frost destroys flat-top/batwing shape
    out.totalLumens = resolvedLumens(f) * lerp(1.0, clamp01(p.transmission), x);
    out.peakCandela = 0; // derive from widened shape: peak collapses
    return out;
}
double goboContrastAfterFrost(const FrostParams& p) {
    return 1.0 - clamp01(p.insertion01) * clamp01(p.goboContrastKill);
}

// --------------------------------------------------------------- focus / iris
double defocusBlurDeg(const FocusParams& p) {
    return std::abs(clamp01(p.focus01) - 0.5) * 2.0 * std::max(p.maxBlurDeg, 0.0);
}
FixturePhotometry applyFocus(const FixturePhotometry& f, const FocusParams& p) {
    double blur = defocusBlurDeg(p);
    if (blur <= 0) return f;
    FixturePhotometry out = f;
    auto widen = [&](double fullDeg) {
        double half = fullDeg * 0.5;
        return 2.0 * std::sqrt(half * half + blur * blur); // quadrature addition
    };
    out.beamAngleDeg = widen(f.beamAngleDeg);
    out.fieldAngleDeg = std::max(widen(f.fieldAngleDeg), out.beamAngleDeg * 1.05);
    out.cutoffAngleDeg = 0;
    out.totalLumens = resolvedLumens(f); // flux kept, peak drops
    out.peakCandela = 0;
    return out;
}
double irisTransmission(double iris01) {
    double r = clamp01(iris01);
    return r <= 0.001 ? 0.0 : std::max(r * r, 0.002); // area law + leak floor
}
FixturePhotometry applyIris(const FixturePhotometry& f, double iris01) {
    return attenuated(f, irisTransmission(iris01));
}

// ---------------------------------------------------------------------- gobo
const char* toString(GoboPattern p) {
    switch (p) {
    case GoboPattern::Open: return "open";
    case GoboPattern::Dots: return "dots";
    case GoboPattern::Breakup: return "breakup";
    case GoboPattern::Lines: return "lines";
    case GoboPattern::Grid: return "grid";
    case GoboPattern::Star: return "star";
    case GoboPattern::Rings: return "rings";
    case GoboPattern::Triangles: return "triangles";
    case GoboPattern::Leaves: return "leaves";
    case GoboPattern::Custom: return "custom";
    }
    return "?";
}

double goboTransmission(const GoboParams& g, double u, double v, double timeSec) {
    if (g.pattern == GoboPattern::Open) return (u * u + v * v <= 1.0) ? 1.0 : 0.0;
    if (g.pattern == GoboPattern::Custom)
        return (u * u + v * v <= 1.0) ? clamp01(g.customCoverage) : 0.0;
    // Shake: small deterministic Lissajous offset.
    double sh = clamp01(g.shake01) * 0.06;
    u += sh * std::sin(timeSec * 23.0);
    v += sh * std::sin(timeSec * 31.0 + 1.7);
    double r2 = u * u + v * v;
    if (r2 > 1.0) return 0.0;
    double rot = deg2rad(g.rotationDeg);
    double x = u * std::cos(rot) - v * std::sin(rot);
    double y = u * std::sin(rot) + v * std::cos(rot);
    double r = std::sqrt(r2);
    double edge = 0.015 + clamp01(g.softness01) * 0.22; // smoothstep half-width
    double t = 0;
    switch (g.pattern) {
    case GoboPattern::Dots: {
        double gx = std::fmod(std::abs(x) * 3.0, 1.0) - 0.5;
        double gy = std::fmod(std::abs(y) * 3.0, 1.0) - 0.5;
        double d = std::sqrt(gx * gx + gy * gy) / 3.0;
        t = 1.0 - smoothstep(0.10 - edge, 0.10 + edge, d);
        break;
    }
    case GoboPattern::Lines:
        t = smoothstep(-edge, edge, std::sin(x * kPi * 5.0) * 0.09);
        break;
    case GoboPattern::Grid: {
        // Dark bars where sin crosses zero, open cells between.
        double bx = smoothstep(0.0, 0.35 + edge * 4, std::abs(std::sin(x * kPi * 4.0)));
        double by = smoothstep(0.0, 0.35 + edge * 4, std::abs(std::sin(y * kPi * 4.0)));
        t = bx * by;
        break;
    }
    case GoboPattern::Rings:
        t = 0.5 + 0.5 * std::sin(r * kPi * 9.0);
        t = smoothstep(0.5 - edge * 4, 0.5 + edge * 4, t);
        break;
    case GoboPattern::Star: {
        double ang = std::atan2(y, x);
        double starR = 0.55 + 0.35 * std::cos(ang * 5.0);
        t = 1.0 - smoothstep(starR - edge, starR + edge, r);
        break;
    }
    case GoboPattern::Triangles: {
        double a = std::fmod(std::atan2(y, x) + kPi, 2.0 * kPi / 6.0) - kPi / 6.0;
        double triR = 0.72 * std::cos(kPi / 6.0) / std::max(std::cos(a), 0.2);
        t = 1.0 - smoothstep(triR - edge, triR + edge, r);
        break;
    }
    case GoboPattern::Breakup: {
        double n = 0.65 * valueNoise(x * 3.0 + 10, y * 3.0 + 10, g.seed) +
                   0.35 * valueNoise(x * 7.0 + 40, y * 7.0 + 40, g.seed + 7);
        t = smoothstep(0.42 - edge * 2, 0.42 + edge * 2, n);
        break;
    }
    case GoboPattern::Leaves: {
        double n = valueNoise(x * 2.2 + 90, y * 5.0 + 90, g.seed + 13);
        t = smoothstep(0.38 - edge * 2, 0.38 + edge * 2, n) *
            (0.35 + 0.65 * smoothstep(0.45 - edge * 2, 0.45 + edge * 2,
                                     valueNoise(x * 6.0, y * 6.0, g.seed + 29)));
        break;
    }
    default: t = 1.0; break;
    }
    // Rim fade so the disc edge itself is not a hard step when soft.
    t *= 1.0 - smoothstep(1.0 - edge, 1.0, r) * clamp01(g.softness01);
    return clamp01(t);
}

double goboCoverage(const GoboParams& g, int gridN) {
    int n = std::max(gridN, 8);
    double sum = 0; long inside = 0;
    for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i) {
            double u = -1.0 + 2.0 * (i + 0.5) / n, v = -1.0 + 2.0 * (j + 0.5) / n;
            if (u * u + v * v > 1.0) continue;
            ++inside;
            sum += goboTransmission(g, u, v);
        }
    return inside ? clamp01(sum / static_cast<double>(inside)) : 0.0;
}
double goboEdgeSharpness(const GoboParams& g, int gridN) {
    int n = std::max(gridN, 8);
    double h = 2.0 / n, sum = 0; long cnt = 0;
    for (int j = 1; j < n - 1; ++j)
        for (int i = 1; i < n - 1; ++i) {
            double u = -1.0 + 2.0 * (i + 0.5) / n, v = -1.0 + 2.0 * (j + 0.5) / n;
            if (u * u + v * v > 0.81) continue;
            double gx = (goboTransmission(g, u + h, v) - goboTransmission(g, u - h, v)) / (2 * h);
            double gy = (goboTransmission(g, u, v + h) - goboTransmission(g, u, v - h)) / (2 * h);
            sum += std::sqrt(gx * gx + gy * gy);
            ++cnt;
        }
    return cnt ? sum / static_cast<double>(cnt) : 0.0;
}
double goboProjectedDiameterM(const FixturePhotometry& f, double throwM) {
    return fieldDiameterAt(f, throwM);
}
double goboBlurAtThrowM(const FixturePhotometry& f, double throwM, double softness01) {
    // Softness 1 ~ blur disc of 12% of the projected diameter (documented approx).
    return goboProjectedDiameterM(f, throwM) * 0.12 * clamp01(softness01);
}

// Gobo wheel
int GoboWheel::nearestSlot(double position01) const {
    if (slots.empty()) return -1;
    double x = position01 - std::floor(position01);
    return static_cast<int>(std::llround(x * static_cast<double>(slots.size()))) %
           static_cast<int>(slots.size());
}
double GoboWheel::snapPosition(double position01) const {
    if (slots.empty()) return 0;
    return static_cast<double>(nearestSlot(position01)) / static_cast<double>(slots.size());
}
double GoboWheel::splitBlend(double position01) const {
    if (slots.size() < 2) return 0;
    double x = (position01 - std::floor(position01)) * static_cast<double>(slots.size());
    double frac = x - std::floor(x);
    return frac <= 0.5 ? frac : frac - 1.0; // signed offset from nearest slot centre
}
double GoboWheel::advance(double position01, double rpm, double dtSec) const {
    double x = position01 + rpm / 60.0 * dtSec;
    return x - std::floor(x);
}
double GoboWheel::transmissionAt(double position01, double u, double v, double rotationDeg,
                                 double softness01, double timeSec) const {
    if (slots.empty()) return 0;
    double blend = splitBlend(position01);
    int slot = nearestSlot(position01);
    GoboParams g;
    g.rotationDeg = rotationDeg; g.softness01 = softness01;
    g.pattern = slots[static_cast<std::size_t>(slot)];
    double a = goboTransmission(g, u, v, timeSec);
    if (std::abs(blend) < 1e-6) return a;
    int next = (slot + (blend > 0 ? 1 : -1) + static_cast<int>(slots.size())) %
               static_cast<int>(slots.size());
    g.pattern = slots[static_cast<std::size_t>(next)];
    double b = goboTransmission(g, u, v, timeSec);
    return lerp(a, b, std::abs(blend) * 2.0 * 0.5); // half-in at |blend|=0.5 -> 50/50
}

// --------------------------------------------------------------------- prism
const char* toString(PrismKind k) {
    switch (k) {
    case PrismKind::None: return "none";
    case PrismKind::Facet3: return "3-facet";
    case PrismKind::Facet4: return "4-facet";
    case PrismKind::Facet6: return "6-facet";
    case PrismKind::Facet8: return "8-facet";
    case PrismKind::Linear: return "linear";
    }
    return "?";
}
int prismFacetCount(PrismKind k) {
    switch (k) {
    case PrismKind::Facet3: return 3;
    case PrismKind::Facet4: return 4;
    case PrismKind::Facet6: return 6;
    case PrismKind::Facet8: return 8;
    case PrismKind::Linear: return 2;
    default: return 0;
    }
}
std::vector<SubBeam> prismSplit(const FixturePhotometry& f, Vec3 axis, const PrismParams& p) {
    int facets = prismFacetCount(p.kind);
    Vec3 a = axis.normalized();
    if (a.length() < 1e-9) a = {0, -1, 0};
    if (facets <= 0) return {SubBeam{a, 1.0, f, 0}};
    Vec3 u, v; basis(a, u, v);
    double spread = deg2rad(std::max(p.spreadDeg, 0.0));
    double frac = clamp01(p.transmission) / facets;
    std::vector<SubBeam> out;
    for (int i = 0; i < facets; ++i) {
        double ang;
        Vec3 dir;
        if (p.kind == PrismKind::Linear) {
            double s = (i == 0 ? -1.0 : 1.0);
            double rot = deg2rad(p.rotationDeg);
            Vec3 side = u * std::cos(rot) + v * std::sin(rot);
            dir = (a * std::cos(spread) + side * (s * std::sin(spread))).normalized();
        } else {
            ang = deg2rad(p.rotationDeg) + 2.0 * kPi * i / facets;
            dir = (a * std::cos(spread) +
                   (u * std::cos(ang) + v * std::sin(ang)) * std::sin(spread)).normalized();
        }
        SubBeam sb;
        sb.direction = dir;
        sb.fluxFraction = frac;
        sb.photometry = attenuated(f, frac);
        sb.facet = i;
        out.push_back(sb);
    }
    return out;
}
double prismSeparationM(const PrismParams& p, double throwM) {
    // Opposite facet centres (or the two linear images) on a flat plane.
    return 2.0 * throwM * std::tan(deg2rad(std::max(p.spreadDeg, 0.0)));
}
double prismOverlapRatio(const FixturePhotometry& f, const PrismParams& p, double throwM) {
    double disc = beamDiameterAt(f, throwM);
    return disc > 0 ? prismSeparationM(p, throwM) / disc : 0.0;
}
std::string prismOverlapState(const FixturePhotometry& f, const PrismParams& p, double throwM) {
    if (prismFacetCount(p.kind) <= 0) return "no prism";
    double r = prismOverlapRatio(f, p, throwM);
    if (r < 0.5) return "merged (facets overlap into one brighter disc)";
    if (r < 1.2) return "partially separated (distinct lobes, shared centre)";
    return "separated (individual facet images)";
}
double prismCenterCandela(const FixturePhotometry& f, const PrismParams& p) {
    int facets = prismFacetCount(p.kind);
    if (facets <= 0) return resolvedPeakCandela(f);
    double perFacetPeak = resolvedPeakCandela(f) * clamp01(p.transmission) / facets;
    return facets * perFacetPeak * profileShape(f, p.spreadDeg);
}

// ------------------------------------------------------------------ full chain
ChainResult evaluateChain(const FixturePhotometry& fixture, Vec3 axis,
                          const OpticalChain& chain, double throwM) {
    ChainResult r;
    double fluxIn = std::max(resolvedLumens(fixture), 1e-9);
    FixturePhotometry cur = fixture;

    r.dimmerFactor = dimmerLevel(chain.dimmerCurve, chain.dimmer01);
    cur = attenuated(cur, r.dimmerFactor);

    r.irisFactor = irisTransmission(chain.iris01);
    cur = applyIris(cur, chain.iris01);

    // Gobo: flux factor = coverage; softness grows with defocus + frost.
    double softness = clamp01(chain.gobo.softness01 + defocusBlurDeg(chain.focus) / 6.0 +
                              clamp01(chain.frost.insertion01) * 0.8);
    GoboParams g = chain.gobo;
    g.softness01 = softness;
    r.goboFactor = g.pattern == GoboPattern::Open ? 1.0 : goboCoverage(g, 64);
    r.goboContrast = goboContrastAfterFrost(chain.frost) *
                     (1.0 - clamp01(chain.gobo.softness01) * 0.6);
    cur = attenuated(cur, r.goboFactor);

    r.prismFactor = prismFacetCount(chain.prism.kind) > 0 ? clamp01(chain.prism.transmission) : 1.0;

    double lumensBeforeFrost = resolvedLumens(cur);
    cur = applyFrost(cur, chain.frost);
    r.frostFactor = lumensBeforeFrost > 0 ? resolvedLumens(cur) / lumensBeforeFrost : 1.0;

    cur = applyFocus(cur, chain.focus);

    r.gelFactor = clamp01(chain.gelTransmission);
    cur = attenuated(cur, r.gelFactor, chain.gelTint);

    r.strobeFactor = chain.strobeHz > 0 ? clamp01(chain.strobeDuty01) : 1.0;
    // Effective photometry is the instantaneous (gate-open) state; strobe
    // only scales the time average, reported via totalTransmission.
    r.effective = cur;
    r.totalTransmission = resolvedLumens(cur) / fluxIn * r.prismFactor * r.strobeFactor;

    // Sub-beams carry prism split of the effective state.
    r.subBeams = prismSplit(cur, axis, chain.prism);
    if (prismFacetCount(chain.prism.kind) <= 0 && !r.subBeams.empty())
        r.subBeams[0].fluxFraction = 1.0;

    // Warnings (explain/suggest hooks).
    auto warn = [&](const char* code, std::string msg, int sev) {
        r.warnings.push_back({code, std::move(msg), sev});
    };
    if (chain.gobo.pattern != GoboPattern::Open && r.goboContrast < 0.25)
        warn("gobo-washed", "frost/softness leaves <25% gobo contrast: pattern will read as texture, not image", 1);
    if (prismFacetCount(chain.prism.kind) > 0 && chain.frost.insertion01 > 0.5)
        warn("prism-frost", "prism behind heavy frost: facet separation largely washed out", 1);
    if (chain.iris01 < 0.15 && chain.iris01 > 0)
        warn("iris-nearly-closed", "iris <15%: flux under ~2%, consider dimmer instead for smoothness", 0);
    if (prismFacetCount(chain.prism.kind) > 0) {
        char buf[160];
        std::snprintf(buf, sizeof buf, "prism at %.1f m: %s (separation %.2f m)",
                      throwM, prismOverlapState(cur, chain.prism, throwM).c_str(),
                      prismSeparationM(chain.prism, throwM));
        warn("prism-overlap", buf, 0);
    }
    if (r.totalTransmission < 0.02 && chain.dimmer01 > 0.5)
        warn("chain-starved", "optical chain passes <2% of rated flux at >50% dimmer: check gel/gobo/iris stack", 1);
    return r;
}
std::string explainChain(const ChainResult& r, double throwM) {
    // Biggest loss contributor.
    struct Item { const char* name; double factor; };
    Item items[] = {{"dimmer", r.dimmerFactor}, {"iris", r.irisFactor}, {"gobo", r.goboFactor},
                    {"prism", r.prismFactor}, {"frost", r.frostFactor}, {"gel", r.gelFactor},
                    {"strobe duty", r.strobeFactor}};
    Item worst = items[0];
    for (auto& it : items) if (it.factor < worst.factor) worst = it;
    char buf[640];
    std::snprintf(buf, sizeof buf,
                  "Chain passes %.1f%% of rated flux (dimmer %.2f, iris %.2f, gobo %.2f, "
                  "prism %.2f, frost %.2f, gel %.2f, strobe %.2f); biggest loss: %s. "
                  "Effective: %.1f deg beam, %.0f cd peak, %.0f lm, %.0f lx centre at %.1f m, "
                  "%zu sub-beam(s), gobo contrast %.0f%%.",
                  r.totalTransmission * 100.0, r.dimmerFactor, r.irisFactor, r.goboFactor,
                  r.prismFactor, r.frostFactor, r.gelFactor, r.strobeFactor, worst.name,
                  r.effective.beamAngleDeg, resolvedPeakCandela(r.effective),
                  resolvedLumens(r.effective), luxAt(r.effective, throwM), throwM,
                  r.subBeams.size(), r.goboContrast * 100.0);
    return buf;
}

} // namespace lumen::opt3

// LUMEN color2 — gel matching depth implementation.
#include "lumen/color2/gel_matching.hpp"

#include "lumen/color/temperature.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::color2 {
namespace {
using namespace lumen::color;

bool usable(const Gel& g, const GelMatchOptions& opts) {
    if (opts.excludeDiffusion && g.category == GelCategory::Diffusion)
        return false;
    if (opts.onlyCategory && g.category != *opts.onlyCategory) return false;
    return true;
}

GelMatch2 evaluate(const std::vector<Gel>& gels, const Srgb& target,
                   const GelMatchOptions& opts) {
    GelMatch2 m;
    m.gels = gels;
    const LinearRgb source = kelvinToLinearRgb(opts.sourceKelvin);
    LinearRgb lin = applyGels(source, gels);
    m.transmissionY = stackGels(gels).transmissionY();
    m.dimmer = 1.0;
    if (opts.allowDimmer) {
        const double achievedY = linearRgbToXyz(lin).y;
        const double targetY = srgbToXyz(target).y;
        if (achievedY > targetY && achievedY > 1e-12) {
            m.dimmer = targetY / achievedY;
            lin = lin * m.dimmer;
        }
    }
    m.achieved = Srgb::fromLinear(lin);
    m.deltaE = deltaE2000Srgb(m.achieved, target);
    m.score = m.deltaE + opts.transmissionWeight * (1.0 - m.transmissionY);
    return m;
}

std::vector<GelMatch2> search(const Srgb& target, const GelMatchOptions& opts,
                              bool requireCorrection) {
    std::vector<GelMatch2> out;
    const auto& lib = gelLibrary();
    const std::size_t maxStack =
        std::min<std::size_t>(opts.allowStacks ? opts.maxStack : 1, 2);
    auto consider = [&](const std::vector<Gel>& gels) {
        GelMatch2 m = evaluate(gels, target, opts);
        if (m.transmissionY >= opts.minTransmission) out.push_back(std::move(m));
    };
    if (!requireCorrection)
        for (const Gel& g : lib) if (usable(g, opts)) consider({g});
    if (maxStack >= 2 && !opts.onlyCategory) {
        for (std::size_t i = 0; i < lib.size(); ++i) {
            if (!usable(lib[i], opts)) continue;
            for (std::size_t j = i; j < lib.size(); ++j) {
                if (!usable(lib[j], opts)) continue;
                if (requireCorrection &&
                    lib[i].category != GelCategory::Correction &&
                    lib[j].category != GelCategory::Correction)
                    continue;
                if (requireCorrection &&
                    lib[i].category == GelCategory::Correction &&
                    lib[j].category == GelCategory::Correction)
                    continue; // exactly one correction gel
                consider({lib[i], lib[j]});
            }
        }
    }
    std::sort(out.begin(), out.end(),
              [](const GelMatch2& a, const GelMatch2& b) {
                  return a.score != b.score ? a.score < b.score
                                            : a.deltaE < b.deltaE;
              });
    return out;
}
} // namespace

std::string GelMatch2::describe() const {
    std::string s;
    for (std::size_t i = 0; i < gels.size(); ++i) {
        if (i) s += " + ";
        s += gels[i].name;
    }
    return s.empty() ? "(no gel)" : s;
}

std::vector<GelMatch2> matchGel(const Srgb& target, std::size_t count,
                                const GelMatchOptions& opts) {
    std::vector<GelMatch2> out = search(target, opts, false);
    if (out.size() > count) out.resize(count);
    return out;
}

std::vector<GelMatch2> matchGelChromaticity(Xy targetXy, std::size_t count,
                                            const GelMatchOptions& opts) {
    std::vector<GelMatch2> out;
    const auto targetUv = xyToUv1960(targetXy);
    if (!targetUv) return out;
    for (const Gel& g : gelLibrary()) {
        if (!usable(g, opts)) continue;
        GelMatch2 m;
        m.gels = {g};
        m.transmissionY = g.transmissionY();
        if (m.transmissionY < opts.minTransmission) continue;
        m.achieved = g.previewSrgb(opts.sourceKelvin);
        const auto uv = xyToUv1960(g.chromaticity(opts.sourceKelvin));
        m.deltaE = uv ? 1000.0 * std::hypot(uv->u - targetUv->u,
                                            uv->v - targetUv->v)
                      : 1e9;
        m.score = m.deltaE;
        out.push_back(std::move(m));
    }
    std::sort(out.begin(), out.end(),
              [](const GelMatch2& a, const GelMatch2& b) {
                  return a.score < b.score;
              });
    if (out.size() > count) out.resize(count);
    return out;
}

LinearRgb requiredTransmittance(const LinearRgb& source,
                                const LinearRgb& target) {
    auto ratio = [](double s, double t) {
        if (s <= 1e-12) return 1.0;
        return clamp01(t / s);
    };
    return {ratio(source.r, target.r), ratio(source.g, target.g),
            ratio(source.b, target.b)};
}

std::optional<GelMatch2> brightestGelWithin(const Srgb& target, double maxDeltaE,
                                            const GelMatchOptions& opts) {
    std::optional<GelMatch2> best;
    for (const GelMatch2& m : search(target, opts, false)) {
        if (m.deltaE > maxDeltaE) continue;
        if (!best || m.transmissionY > best->transmissionY) best = m;
    }
    return best;
}

std::vector<GelMatch2> matchGelWithCorrection(const Srgb& target,
                                              std::size_t count,
                                              const GelMatchOptions& opts) {
    GelMatchOptions o = opts;
    o.allowStacks = true;
    o.maxStack = 2;
    o.onlyCategory.reset();
    std::vector<GelMatch2> out = search(target, o, true);
    if (out.size() > count) out.resize(count);
    return out;
}

KelvinShiftMatch gelForKelvinShift(double fromKelvin, double toKelvin) {
    KelvinShiftMatch best;
    best.achievedKelvin = fromKelvin;
    best.kelvinError = fromKelvin - toKelvin;
    if (!finite(fromKelvin) || !finite(toKelvin) || fromKelvin <= 0 ||
        toKelvin <= 0)
        return best;
    const double neededMired =
        kelvinToMired(toKelvin) - kelvinToMired(fromKelvin);
    if (std::abs(neededMired) < 5.0) {
        best.kelvinError = fromKelvin - toKelvin;
        return best; // no gel needed
    }
    std::vector<Gel> correction;
    for (const Gel& g : gelLibrary())
        if (g.category == GelCategory::Correction && g.miredShift != 0.0)
            correction.push_back(g);
    auto consider = [&](const std::vector<Gel>& gels) {
        double shift = 0;
        for (const Gel& g : gels) shift += g.miredShift;
        const double achieved = shiftKelvinByMired(fromKelvin, shift);
        const double err = std::abs(achieved - toKelvin);
        if (err < std::abs(best.kelvinError) ||
            (err == std::abs(best.kelvinError) && gels.size() < best.gels.size())) {
            best.gels = gels;
            best.achievedKelvin = achieved;
            best.kelvinError = achieved - toKelvin;
            best.transmissionY = stackGels(gels).transmissionY();
        }
    };
    for (const Gel& g : correction) consider({g});
    for (std::size_t i = 0; i < correction.size(); ++i)
        for (std::size_t j = i; j < correction.size(); ++j)
            consider({correction[i], correction[j]});
    return best;
}

GelVsEmitter compareGelVsEmitters(const Srgb& target, const EmitterSet& set,
                                  const GelMatchOptions& opts) {
    GelVsEmitter out;
    const auto gels = matchGel(target, 1, opts);
    if (!gels.empty()) out.bestGel = gels[0];
    out.emitterMix = solveMixSrgb(set, target);
    out.gelCloser = out.bestGel && out.bestGel->deltaE < out.emitterMix.deltaE;
    return out;
}

} // namespace lumen::color2

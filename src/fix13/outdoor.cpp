// LUMEN fixture depth-13: outdoor/environmental planning. See outdoor.hpp.
#include "lumen/fix13/outdoor.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>

namespace lumen::fix13 {
namespace {
bool fin(double v) { return std::isfinite(v); }
bool nonNeg(const std::optional<double>& v) { return v && fin(*v) && *v >= 0.0; }
bool badValue(const std::optional<double>& v) { return v && (!fin(*v) || *v < 0.0); }
} // namespace

std::optional<double> kmhToMs(double kmh) {
    if (!fin(kmh) || kmh < 0.0) return std::nullopt;
    return kmh / 3.6;
}
std::optional<double> msToKmh(double ms) {
    if (!fin(ms) || ms < 0.0) return std::nullopt;
    return ms * 3.6;
}
std::optional<double> mphToMs(double mph) {
    if (!fin(mph) || mph < 0.0) return std::nullopt;
    return mph * 0.44704;
}
std::optional<double> knotsToMs(double knots) {
    if (!fin(knots) || knots < 0.0) return std::nullopt;
    return knots * 1852.0 / 3600.0;
}
std::optional<int> beaufort(double ms) {
    if (!fin(ms) || ms < 0.0) return std::nullopt;
    static constexpr double kThresholds[] = {0.3, 1.6, 3.4, 5.5, 8.0,  10.8,
                                             13.9, 17.2, 20.8, 24.5, 28.5, 32.7};
    int band = 0;
    for (double t : kThresholds)
        if (ms >= t) ++band;
    return band;
}
std::optional<double> gustMs(double meanMs, double gustFactor) {
    if (!fin(meanMs) || !fin(gustFactor) || meanMs < 0.0 || gustFactor < 1.0)
        return std::nullopt;
    return meanMs * gustFactor;
}

std::optional<double> dynamicPressurePa(double windMs, double rhoKgM3) {
    if (!fin(windMs) || !fin(rhoKgM3) || windMs < 0.0 || rhoKgM3 <= 0.0) return std::nullopt;
    return 0.5 * rhoKgM3 * windMs * windMs;
}
std::optional<double> dragForceN(double windMs, double areaM2, double dragCoeff,
                                 double rhoKgM3) {
    auto q = dynamicPressurePa(windMs, rhoKgM3);
    if (!q || !fin(areaM2) || !fin(dragCoeff) || areaM2 < 0.0 || dragCoeff < 0.0)
        return std::nullopt;
    return *q * dragCoeff * areaM2;
}
std::optional<double> forceScaleForSpeedFactor(double factor) {
    if (!fin(factor) || factor < 0.0) return std::nullopt;
    return factor * factor;
}
std::optional<double> windMsForForceN(double forceN, double areaM2, double dragCoeff,
                                      double rhoKgM3) {
    if (!fin(forceN) || !fin(areaM2) || !fin(dragCoeff) || !fin(rhoKgM3) || forceN < 0.0 ||
        areaM2 <= 0.0 || dragCoeff <= 0.0 || rhoKgM3 <= 0.0)
        return std::nullopt;
    return std::sqrt(2.0 * forceN / (rhoKgM3 * dragCoeff * areaM2));
}
std::optional<double> overturningMomentNm(double forceN, double centreHeightM) {
    if (!fin(forceN) || !fin(centreHeightM) || forceN < 0.0 || centreHeightM < 0.0)
        return std::nullopt;
    return forceN * centreHeightM;
}
std::optional<double> restoringMomentNm(double massKg, double halfBaseWidthM) {
    if (!fin(massKg) || !fin(halfBaseWidthM) || massKg < 0.0 || halfBaseWidthM < 0.0)
        return std::nullopt;
    return massKg * kGravityMs2 * halfBaseWidthM;
}

Stability assessStability(const OutdoorFixture& f, double windMs,
                          std::optional<double> requiredFactor, double rhoKgM3) {
    Stability out;
    const bool invalid = !fin(windMs) || windMs < 0.0 || !fin(rhoKgM3) || rhoKgM3 <= 0.0 ||
                         badValue(f.areaM2) || badValue(f.dragCoeff) ||
                         badValue(f.centreHeightM) || badValue(f.massKg) ||
                         badValue(f.halfBaseWidthM) ||
                         (requiredFactor && (!fin(*requiredFactor) || *requiredFactor <= 0.0));
    if (invalid) {
        out.verdict = StabilityVerdict::Invalid;
        return out;
    }
    if (nonNeg(f.areaM2) && nonNeg(f.dragCoeff))
        out.forceN = dragForceN(windMs, *f.areaM2, *f.dragCoeff, rhoKgM3);
    if (out.forceN && nonNeg(f.centreHeightM))
        out.overturningNm = overturningMomentNm(*out.forceN, *f.centreHeightM);
    if (nonNeg(f.massKg) && nonNeg(f.halfBaseWidthM))
        out.restoringNm = restoringMomentNm(*f.massKg, *f.halfBaseWidthM);
    if (!out.overturningNm || !out.restoringNm || !requiredFactor) {
        out.verdict = StabilityVerdict::Unknown;
        return out;
    }
    if (*out.overturningNm == 0.0) {
        // No overturning load (calm / zero area / ground level): stable
        // under the declared model; SF unbounded, left nullopt.
        out.verdict = StabilityVerdict::Stable;
        return out;
    }
    out.safetyFactor = *out.restoringNm / *out.overturningNm;
    if (*out.safetyFactor >= *requiredFactor)
        out.verdict = StabilityVerdict::Stable;
    else if (*out.safetyFactor >= 1.0)
        out.verdict = StabilityVerdict::Marginal;
    else
        out.verdict = StabilityVerdict::Unstable;
    return out;
}

OutdoorReport evaluateOutdoor(const std::vector<OutdoorFixture>& fixtures, double windMs,
                              std::optional<double> requiredFactor, double rhoKgM3) {
    OutdoorReport report;
    std::set<std::string> seen;
    double lowestSf = 0.0;
    for (const auto& f : fixtures) {
        if (f.id.empty())
            report.issues.push_back("empty_id: outdoor fixture with empty id");
        else if (!seen.insert(f.id).second)
            report.issues.push_back("duplicate_id: " + f.id);
        Stability s = assessStability(f, windMs, requiredFactor, rhoKgM3);
        switch (s.verdict) {
            case StabilityVerdict::Stable: ++report.stable; break;
            case StabilityVerdict::Marginal: ++report.marginal; break;
            case StabilityVerdict::Unstable: ++report.unstable; break;
            case StabilityVerdict::Unknown: ++report.unknown; break;
            case StabilityVerdict::Invalid: ++report.invalid; break;
        }
        if (s.forceN)
            report.knownForceTotalN += *s.forceN;
        else
            ++report.forceUnknownCount;
        if (s.safetyFactor && (!report.lowestSafetyId || *s.safetyFactor < lowestSf)) {
            lowestSf = *s.safetyFactor;
            report.lowestSafetyId = f.id;
        }
        report.fixtures.emplace_back(f.id, s);
    }
    return report;
}

std::optional<IpRating> parseIpRating(const std::string& text) {
    std::string t;
    for (unsigned char c : text)
        if (!std::isspace(c)) t.push_back(static_cast<char>(std::toupper(c)));
    if (t.size() < 4 || t.size() > 5 || t[0] != 'I' || t[1] != 'P') return std::nullopt;
    IpRating rating;
    auto digit = [](char c, int max, std::optional<int>& out) {
        if (c == 'X') return true;
        if (c < '0' || c > '0' + max) return false;
        out = c - '0';
        return true;
    };
    if (!digit(t[2], 6, rating.solids)) return std::nullopt;
    if (!digit(t[3], 9, rating.liquids)) return std::nullopt;
    if (t.size() == 5) {
        if (t[4] != 'K') return std::nullopt;
        rating.kSuffix = true;
    }
    return rating;
}

IpVerdict ipMeets(const IpRating& actual, const IpRating& required) {
    auto bad = [](const IpRating& r) {
        return (r.solids && (*r.solids < 0 || *r.solids > 6)) ||
               (r.liquids && (*r.liquids < 0 || *r.liquids > 9));
    };
    if (bad(actual) || bad(required)) return IpVerdict::Invalid;
    bool unknown = false;
    if (required.solids) {
        if (!actual.solids)
            unknown = true;
        else if (*actual.solids < *required.solids)
            return IpVerdict::Below;
    }
    if (required.liquids) {
        if (!actual.liquids) {
            unknown = true;
        } else if (*actual.liquids < *required.liquids) {
            return IpVerdict::Below;
        } else if ((*required.liquids == 5 || *required.liquids == 6) &&
                   (*actual.liquids == 7 || *actual.liquids == 8)) {
            unknown = true; // immersion does not by itself prove jets
        }
    }
    return unknown ? IpVerdict::Unknown : IpVerdict::Meets;
}

TemperatureCheck checkTemperature(std::optional<double> ambientC, std::optional<double> minC,
                                  std::optional<double> maxC) {
    TemperatureCheck out;
    auto bad = [](const std::optional<double>& v) { return v && !fin(*v); };
    if (bad(ambientC) || bad(minC) || bad(maxC) || (minC && maxC && *minC > *maxC)) {
        out.verdict = TemperatureVerdict::Invalid;
        return out;
    }
    if (!ambientC || (!minC && !maxC)) {
        out.verdict = TemperatureVerdict::Unknown;
        return out;
    }
    if (minC && *ambientC < *minC) {
        out.verdict = TemperatureVerdict::BelowMin;
        out.marginK = *ambientC - *minC;
    } else if (maxC && *ambientC > *maxC) {
        out.verdict = TemperatureVerdict::AboveMax;
        out.marginK = *maxC - *ambientC;
    } else {
        out.verdict = TemperatureVerdict::Within;
        double margin = 1e30;
        if (minC) margin = std::min(margin, *ambientC - *minC);
        if (maxC) margin = std::min(margin, *maxC - *ambientC);
        out.marginK = margin;
    }
    return out;
}

} // namespace lumen::fix13

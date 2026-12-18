#include "lumen/fix14/prism.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace lumen::fix14 {
namespace {
constexpr double kPi = 3.14159265358979323846;
bool fin(double v) { return std::isfinite(v); }
double norm360(double deg) {
    double r = std::fmod(deg, 360.0);
    if (r < 0.0) r += 360.0;
    return r == 0.0 ? 0.0 : r; // avoid -0
}
} // namespace

std::optional<int> prismImageCount(int facets) {
    if (facets < 2) return std::nullopt;
    return facets;
}

std::optional<long long> stackedPrismImageCount(int facetsA, int facetsB) {
    if (facetsA < 2 || facetsB < 2) return std::nullopt;
    const long long a = facetsA, b = facetsB;
    if (a > std::numeric_limits<long long>::max() / b) return std::nullopt;
    return a * b;
}

std::optional<double> prismImageOffsetM(double throwM, double deviationDeg) {
    if (!fin(throwM) || !fin(deviationDeg) || throwM < 0.0 || deviationDeg < 0.0 ||
        deviationDeg >= 90.0)
        return std::nullopt;
    return throwM * std::tan(deviationDeg * kPi / 180.0);
}

std::optional<double> prismDeviationDeg(double offsetM, double throwM) {
    if (!fin(offsetM) || !fin(throwM) || offsetM < 0.0 || throwM <= 0.0) return std::nullopt;
    return std::atan2(offsetM, throwM) * 180.0 / kPi;
}

std::vector<PrismImagePos> prismImagePositions(int facets, double radiusM, double rotationDeg) {
    if (facets < 2 || !fin(radiusM) || radiusM < 0.0 || !fin(rotationDeg)) return {};
    std::vector<PrismImagePos> out;
    out.reserve(static_cast<std::size_t>(facets));
    for (int i = 0; i < facets; ++i) {
        const double ang = norm360(rotationDeg + 360.0 * i / facets);
        const double rad = ang * kPi / 180.0;
        out.push_back({radiusM * std::cos(rad), radiusM * std::sin(rad), ang});
    }
    return out;
}

std::optional<double> prismAdjacentSeparationM(int facets, double radiusM) {
    if (facets < 2 || !fin(radiusM) || radiusM < 0.0) return std::nullopt;
    return 2.0 * radiusM * std::sin(kPi / facets);
}

std::optional<bool> prismImagesOverlap(int facets, double radiusM, double imageDiameterM) {
    if (!fin(imageDiameterM) || imageDiameterM < 0.0) return std::nullopt;
    const auto sep = prismAdjacentSeparationM(facets, radiusM);
    if (!sep) return std::nullopt;
    return *sep < imageDiameterM - 1e-9; // touching (within fp tolerance) is not overlap
}

std::optional<double> prismOrbitPeriodSeconds(double rpm) {
    if (!fin(rpm) || rpm == 0.0) return std::nullopt;
    return 60.0 / std::abs(rpm);
}

std::optional<double> prismImageSpeedMps(double radiusM, double rpm) {
    if (!fin(radiusM) || radiusM < 0.0 || !fin(rpm)) return std::nullopt;
    return 2.0 * kPi * radiusM * std::abs(rpm) / 60.0;
}

std::optional<double> prismRpmForImageSpeed(double radiusM, double speedMps) {
    if (!fin(radiusM) || radiusM <= 0.0 || !fin(speedMps) || speedMps < 0.0) return std::nullopt;
    return speedMps * 60.0 / (2.0 * kPi * radiusM);
}

std::optional<double> frostWidenedBeamDeg(double beamDeg, double diffusionHalfAngleDeg) {
    if (!fin(beamDeg) || !fin(diffusionHalfAngleDeg) || beamDeg <= 0.0 || beamDeg >= 180.0 ||
        diffusionHalfAngleDeg < 0.0)
        return std::nullopt;
    const double widened = beamDeg + 2.0 * diffusionHalfAngleDeg;
    if (widened >= 180.0) return std::nullopt;
    return widened;
}

std::optional<double> frostAreaRatio(double beamDeg, double widenedDeg) {
    if (!fin(beamDeg) || !fin(widenedDeg) || beamDeg <= 0.0 || beamDeg >= 180.0 ||
        widenedDeg <= 0.0 || widenedDeg >= 180.0)
        return std::nullopt;
    const double t = std::tan(widenedDeg * kPi / 360.0) / std::tan(beamDeg * kPi / 360.0);
    return t * t;
}

std::optional<double> frostIlluminanceRatio(double beamDeg, double widenedDeg) {
    const auto area = frostAreaRatio(beamDeg, widenedDeg);
    if (!area || *area == 0.0) return std::nullopt;
    return 1.0 / *area;
}

PrismReport planPrisms(const std::vector<PrismRequest>& requests) {
    PrismReport rep;
    std::set<std::string> seen;
    bool allImagesKnown = true;
    long long total = 0;
    long long bestImages = -1;
    for (const auto& req : requests) {
        PrismPlanEntry e;
        e.id = req.id;
        bool invalid = false;
        if (req.id.empty()) {
            invalid = true;
            e.issues.push_back({"empty_id", "prism request with empty id"});
        } else if (!seen.insert(req.id).second) {
            invalid = true;
            rep.issues.push_back({"duplicate_id", "duplicate prism id '" + req.id + "'"});
            e.issues.push_back({"duplicate_id", "duplicate prism id '" + req.id + "'"});
        }
        if (req.facets) {
            if (auto n = prismImageCount(*req.facets)) {
                e.images = *n;
            } else {
                invalid = true;
                e.issues.push_back({"invalid_facets", "'" + req.id + "' facets must be >= 2"});
            }
        }
        if (req.throwM && (!fin(*req.throwM) || *req.throwM < 0.0)) {
            invalid = true;
            e.issues.push_back({"invalid_throw", "'" + req.id + "' throw must be >= 0"});
        }
        if (req.deviationDeg &&
            (!fin(*req.deviationDeg) || *req.deviationDeg < 0.0 || *req.deviationDeg >= 90.0)) {
            invalid = true;
            e.issues.push_back(
                {"invalid_deviation", "'" + req.id + "' deviation must be in [0,90)"});
        }
        if (req.rotationRpm) {
            if (!fin(*req.rotationRpm)) {
                invalid = true;
                e.issues.push_back({"invalid_rpm", "'" + req.id + "' rpm must be finite"});
            } else {
                e.orbitPeriodSeconds = prismOrbitPeriodSeconds(*req.rotationRpm);
            }
        }
        if (req.throwM && req.deviationDeg)
            e.offsetM = prismImageOffsetM(*req.throwM, *req.deviationDeg);

        if (invalid) {
            e.verdict = PrismVerdict::Invalid;
            ++rep.invalid;
        } else if (req.facets && req.throwM && req.deviationDeg) {
            e.verdict = PrismVerdict::Ready;
            ++rep.ready;
        } else {
            e.verdict = PrismVerdict::Unknown;
            ++rep.unknown;
        }
        if (e.images) {
            total += *e.images;
            if (*e.images > bestImages) {
                bestImages = *e.images;
                rep.mostImagesId = req.id;
            }
        } else {
            allImagesKnown = false;
        }
        rep.entries.push_back(std::move(e));
    }
    if (allImagesKnown && !requests.empty()) rep.totalImages = total;
    return rep;
}

} // namespace lumen::fix14

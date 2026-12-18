#include "lumen/fix15/accessories.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace lumen::fix15 {
namespace {
constexpr double kPi = 3.14159265358979323846;
bool fin(double v) { return std::isfinite(v); }
bool validTransmission(double t) { return fin(t) && t > 0.0 && t <= 1.0; }
} // namespace

std::optional<double> gelStackTransmission(const std::vector<double>& gels) {
    double product = 1.0;
    for (double g : gels) {
        if (!validTransmission(g)) return std::nullopt;
        product *= g;
    }
    return product;
}

std::optional<long long> gelsForTargetTransmission(double perGel, double target) {
    if (!validTransmission(perGel) || !validTransmission(target)) return std::nullopt;
    if (target >= 1.0) return 0LL;
    if (perGel >= 1.0) return std::nullopt; // never dims
    const double n = std::log(target) / std::log(perGel);
    if (!fin(n) || n > 9.0e18) return std::nullopt;
    long long count = static_cast<long long>(std::ceil(n - 1e-12));
    if (count < 0) count = 0;
    // Correct any floating-point edge so the count is truly minimal.
    while (count > 0 && std::pow(perGel, static_cast<double>(count - 1)) <= target) --count;
    while (std::pow(perGel, static_cast<double>(count)) > target) ++count;
    return count;
}

std::optional<double> gelTransmissionAfter(double perGel, long long count) {
    if (!validTransmission(perGel) || count < 0) return std::nullopt;
    return std::pow(perGel, static_cast<double>(count));
}

std::optional<double> barnDoorCutHalfAngleDeg(double apertureRadiusM, double flapLengthM,
                                              double flapAngleDeg) {
    if (!fin(apertureRadiusM) || !fin(flapLengthM) || !fin(flapAngleDeg) ||
        apertureRadiusM <= 0.0 || flapLengthM <= 0.0 || flapAngleDeg < 0.0 ||
        flapAngleDeg >= 90.0)
        return std::nullopt;
    const double a = flapAngleDeg * kPi / 180.0;
    const double radial = apertureRadiusM - flapLengthM * std::sin(a);
    if (radial <= 0.0) return 0.0; // tip at/past axis: side closed
    const double axial = flapLengthM * std::cos(a);
    return std::atan2(radial, axial) * 180.0 / kPi;
}

std::optional<double> barnDoorFlapAngleDeg(double apertureRadiusM, double flapLengthM,
                                           double cutHalfAngleDeg) {
    if (!fin(apertureRadiusM) || !fin(flapLengthM) || !fin(cutHalfAngleDeg) ||
        apertureRadiusM <= 0.0 || flapLengthM <= 0.0 || cutHalfAngleDeg < 0.0 ||
        cutHalfAngleDeg >= 90.0)
        return std::nullopt;
    if (cutHalfAngleDeg == 0.0) {
        // Closed side needs the tip to reach the axis: sin(a) >= R/L.
        if (apertureRadiusM > flapLengthM) return std::nullopt;
        return std::asin(apertureRadiusM / flapLengthM) * 180.0 / kPi;
    }
    // R - L sin(a) = tan(phi) L cos(a)  =>  sin(a) + t cos(a) = R/L.
    const double t = std::tan(cutHalfAngleDeg * kPi / 180.0);
    const double ratio = apertureRadiusM / flapLengthM;
    const double amp = std::sqrt(1.0 + t * t);
    if (ratio > amp) return std::nullopt; // flap too short to cut this far
    const double a = std::asin(ratio / amp) - std::atan(t);
    const double deg = a * 180.0 / kPi;
    if (deg < -1e-9 || deg >= 90.0) return std::nullopt;
    return deg < 0.0 ? 0.0 : deg;
}

std::optional<SnootAngles> snootAngles(double lengthM, double exitRadiusM,
                                       double sourceRadiusM) {
    if (!fin(lengthM) || !fin(exitRadiusM) || !fin(sourceRadiusM) || lengthM <= 0.0 ||
        exitRadiusM <= 0.0 || sourceRadiusM < 0.0)
        return std::nullopt;
    SnootAngles out;
    out.spillHalfDeg = std::atan2(exitRadiusM + sourceRadiusM, lengthM) * 180.0 / kPi;
    out.fullBeamHalfDeg = exitRadiusM > sourceRadiusM
                              ? std::atan2(exitRadiusM - sourceRadiusM, lengthM) * 180.0 / kPi
                              : 0.0;
    return out;
}

std::optional<double> snootLengthForSpillM(double exitRadiusM, double sourceRadiusM,
                                           double spillHalfDeg) {
    if (!fin(exitRadiusM) || !fin(sourceRadiusM) || !fin(spillHalfDeg) || exitRadiusM <= 0.0 ||
        sourceRadiusM < 0.0 || spillHalfDeg <= 0.0 || spillHalfDeg >= 90.0)
        return std::nullopt;
    return (exitRadiusM + sourceRadiusM) / std::tan(spillHalfDeg * kPi / 180.0);
}

GelCutReport planGelCuts(double sheetWidthMm, double sheetHeightMm,
                         const std::vector<GelCut>& cuts, double kerfMm, bool allowRotate) {
    GelCutReport report;
    bool invalid = false;
    if (!fin(sheetWidthMm) || !fin(sheetHeightMm) || sheetWidthMm <= 0.0 || sheetHeightMm <= 0.0) {
        report.issues.push_back({"invalid_sheet", "sheet dimensions must be positive"});
        invalid = true;
    }
    if (!fin(kerfMm) || kerfMm < 0.0) {
        report.issues.push_back({"invalid_kerf", "kerf must be >= 0"});
        invalid = true;
    }
    std::set<std::string> seen;
    long long expanded = 0;
    for (const auto& c : cuts) {
        if (c.id.empty()) {
            report.issues.push_back({"empty_id", "gel cut with empty id"});
            invalid = true;
        } else if (!seen.insert(c.id).second) {
            report.issues.push_back({"duplicate_id", "duplicate gel cut id: " + c.id});
            invalid = true;
        }
        if (!fin(c.widthMm) || !fin(c.heightMm) || c.widthMm <= 0.0 || c.heightMm <= 0.0) {
            report.issues.push_back({"invalid_cut_size", "cut " + c.id + " has non-positive size"});
            invalid = true;
        }
        if (c.count < 1) {
            report.issues.push_back({"invalid_count", "cut " + c.id + " count must be >= 1"});
            invalid = true;
        } else {
            expanded += c.count;
            if (expanded > 100000) {
                report.issues.push_back({"too_many_cuts", "expanded cut count over 100000"});
                invalid = true;
            }
        }
    }
    report.totalCuts = expanded;
    if (invalid) {
        report.verdict = GelCutVerdict::Invalid;
        return report;
    }
    if (cuts.empty()) {
        report.verdict = GelCutVerdict::Ready;
        return report; // 0 sheets, no waste figure
    }

    struct Piece {
        double w, h;
        std::size_t order;
    };
    std::vector<Piece> pieces;
    double cutArea = 0.0;
    for (std::size_t i = 0; i < cuts.size(); ++i) {
        const auto& c = cuts[i];
        double w = c.widthMm, h = c.heightMm;
        const bool fitsPlain = w <= sheetWidthMm && h <= sheetHeightMm;
        const bool fitsRotated = allowRotate && h <= sheetWidthMm && w <= sheetHeightMm;
        if (!fitsPlain && !fitsRotated) {
            report.unplacedIds.push_back(c.id);
            report.issues.push_back(
                {"cut_larger_than_sheet", "cut " + c.id + " fits no sheet orientation"});
            continue;
        }
        if (allowRotate) {
            // Landscape orientation when it fits the sheet width.
            const double lw = std::max(w, h), lh = std::min(w, h);
            if (lw <= sheetWidthMm && lh <= sheetHeightMm) {
                w = lw;
                h = lh;
            }
        }
        for (long long k = 0; k < c.count; ++k) pieces.push_back({w, h, i});
        cutArea += c.widthMm * c.heightMm * static_cast<double>(c.count);
    }
    std::stable_sort(pieces.begin(), pieces.end(),
                     [](const Piece& a, const Piece& b) { return a.h > b.h; });

    std::size_t sheets = 0;
    double x = 0.0, shelfY = 0.0, shelfH = 0.0;
    bool sheetOpen = false;
    for (const auto& p : pieces) {
        if (!sheetOpen) {
            ++sheets;
            x = 0.0;
            shelfY = 0.0;
            shelfH = p.h;
            sheetOpen = true;
        }
        if (x > 0.0 && x + kerfMm + p.w > sheetWidthMm) {
            // New shelf.
            shelfY += shelfH + kerfMm;
            x = 0.0;
            shelfH = p.h;
            if (shelfY + p.h > sheetHeightMm) {
                ++sheets;
                shelfY = 0.0;
            }
        }
        x = (x == 0.0) ? p.w : x + kerfMm + p.w;
        shelfH = std::max(shelfH, p.h);
    }
    report.sheets = sheets;
    if (sheets > 0)
        report.wasteFraction =
            1.0 - cutArea / (static_cast<double>(sheets) * sheetWidthMm * sheetHeightMm);
    report.verdict = report.unplacedIds.empty() ? GelCutVerdict::Ready : GelCutVerdict::Invalid;
    return report;
}

FitReport checkAccessoryFit(const AccessorySpec& spec,
                            const std::vector<FixtureFront>& fixtures) {
    FitReport report;
    bool specInvalid = false;
    if (!fin(spec.minClearanceMm) || !fin(spec.maxClearanceMm) ||
        spec.minClearanceMm > spec.maxClearanceMm) {
        report.issues.push_back({"invalid_clearance_range", "clearance range is empty/invalid"});
        specInvalid = true;
    }
    if (spec.innerDiameterMm && (!fin(*spec.innerDiameterMm) || *spec.innerDiameterMm <= 0.0)) {
        report.issues.push_back({"invalid_inner_diameter", "inner diameter must be > 0"});
        specInvalid = true;
    }
    if (spec.tabWidthMm && (!fin(*spec.tabWidthMm) || *spec.tabWidthMm < 0.0)) {
        report.issues.push_back({"invalid_tab_width", "tab width must be >= 0"});
        specInvalid = true;
    }
    std::set<std::string> seen;
    std::optional<double> tightest;
    for (const auto& f : fixtures) {
        FitEntry entry;
        entry.id = f.id;
        bool bad = specInvalid;
        if (f.id.empty()) {
            entry.issues.push_back({"empty_id", "fixture with empty id"});
            bad = true;
        } else if (!seen.insert(f.id).second) {
            entry.issues.push_back({"duplicate_id", "duplicate fixture id: " + f.id});
            report.issues.push_back({"duplicate_id", "duplicate fixture id: " + f.id});
            bad = true;
        }
        if (f.frontDiameterMm && (!fin(*f.frontDiameterMm) || *f.frontDiameterMm <= 0.0)) {
            entry.issues.push_back({"invalid_front_diameter", f.id + " front diameter <= 0"});
            bad = true;
        }
        if (f.slotWidthMm && (!fin(*f.slotWidthMm) || *f.slotWidthMm < 0.0)) {
            entry.issues.push_back({"invalid_slot_width", f.id + " slot width < 0"});
            bad = true;
        }
        if (spec.innerDiameterMm && f.frontDiameterMm && fin(*spec.innerDiameterMm) &&
            fin(*f.frontDiameterMm))
            entry.clearanceMm = *spec.innerDiameterMm - *f.frontDiameterMm;
        if (bad) {
            entry.verdict = FitVerdict::Invalid;
            ++report.invalid;
        } else if (!spec.innerDiameterMm || !spec.tabWidthMm || !f.frontDiameterMm ||
                   !f.slotWidthMm) {
            entry.verdict = FitVerdict::Unknown;
            entry.issues.push_back({"unknown_fit", f.id + " fit figure missing"});
            ++report.unknown;
        } else if (*entry.clearanceMm >= spec.minClearanceMm &&
                   *entry.clearanceMm <= spec.maxClearanceMm &&
                   *spec.tabWidthMm <= *f.slotWidthMm) {
            entry.verdict = FitVerdict::Fits;
            ++report.fits;
        } else {
            entry.verdict = FitVerdict::NoFit;
            ++report.noFit;
        }
        if (entry.clearanceMm && entry.verdict != FitVerdict::Invalid &&
            (!tightest || *entry.clearanceMm < *tightest)) {
            tightest = entry.clearanceMm;
            report.tightestId = f.id;
        }
        report.entries.push_back(std::move(entry));
    }
    return report;
}

} // namespace lumen::fix15

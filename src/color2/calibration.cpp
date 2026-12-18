// LUMEN color2 — calibration depth implementation.
#include "lumen/color2/calibration.hpp"

#include "lumen/color/temperature.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <sstream>

namespace lumen::color2 {
namespace {
using namespace lumen::color;

std::vector<ResponseSample> cleanSamples(std::vector<ResponseSample> s) {
    std::vector<ResponseSample> pts;
    for (const auto& p : s)
        if (finite(p.drive) && finite(p.output))
            pts.push_back({clamp01(p.drive), std::max(0.0, p.output)});
    std::sort(pts.begin(), pts.end(),
              [](const ResponseSample& a, const ResponseSample& b) {
                  return a.drive < b.drive;
              });
    std::vector<ResponseSample> merged;
    for (const auto& p : pts) {
        if (!merged.empty() && std::abs(merged.back().drive - p.drive) < 1e-9) {
            merged.back().output = (merged.back().output + p.output) / 2.0;
        } else merged.push_back(p);
    }
    return merged;
}
} // namespace

// ---------------------------------------------------------- response curves
double ResponseCurve::predict(double drive) const {
    const double d = clamp01(drive);
    if (lut.size() >= 2) {
        if (d <= lut.front().drive) return lut.front().output;
        if (d >= lut.back().drive) return lut.back().output;
        for (std::size_t i = 1; i < lut.size(); ++i) {
            if (d <= lut[i].drive) {
                const double t = (d - lut[i - 1].drive) /
                                 (lut[i].drive - lut[i - 1].drive);
                return lut[i - 1].output +
                       t * (lut[i].output - lut[i - 1].output);
            }
        }
    }
    return blackLevel + gain * std::pow(d, gamma);
}
double ResponseCurve::driveForOutput(double desired) const {
    if (!finite(desired) || desired <= predict(0.0)) return 0.0;
    if (desired >= predict(1.0)) return 1.0;
    double lo = 0.0, hi = 1.0; // predict() is monotone by construction
    for (int i = 0; i < 60; ++i) {
        const double mid = (lo + hi) / 2.0;
        if (predict(mid) < desired) lo = mid; else hi = mid;
    }
    return (lo + hi) / 2.0;
}

ResponseCurve fitResponseCurve(std::vector<ResponseSample> samples, bool buildLut) {
    ResponseCurve curve;
    const std::vector<ResponseSample> pts = cleanSamples(std::move(samples));
    if (pts.size() < 2) return curve;
    curve.blackLevel = (pts.front().drive <= 1e-9) ? pts.front().output : 0.0;
    // Log-log regression output-black = gain * drive^gamma.
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    int n = 0;
    for (const auto& p : pts) {
        const double y = p.output - curve.blackLevel;
        if (p.drive > 1e-6 && y > 1e-9) {
            const double lx = std::log(p.drive), ly = std::log(y);
            sx += lx; sy += ly; sxx += lx * lx; sxy += lx * ly; ++n;
        }
    }
    if (n >= 2) {
        const double denom = n * sxx - sx * sx;
        if (std::abs(denom) > 1e-12) {
            curve.gamma = clampd((n * sxy - sx * sy) / denom, 0.1, 6.0);
            curve.gain = std::exp((sy - curve.gamma * sx) / n);
        }
    } else if (n == 1) {
        curve.gamma = 1.0;
        curve.gain = std::max(0.0, pts.back().output - curve.blackLevel);
    }
    if (buildLut) {
        curve.lut = pts;
        double running = 0.0; // enforce monotonicity (cumulative max)
        for (auto& p : curve.lut) {
            running = std::max(running, p.output);
            p.output = running;
        }
        if (curve.lut.front().drive > 0)
            curve.lut.insert(curve.lut.begin(), {0.0, curve.blackLevel});
        if (curve.lut.back().drive < 1.0)
            curve.lut.push_back({1.0, curve.blackLevel + curve.gain});
    }
    double sumSq = 0;
    for (const auto& p : pts) {
        const double resid = curve.predict(p.drive) - p.output;
        sumSq += resid * resid;
        curve.maxResidual = std::max(curve.maxResidual, std::abs(resid));
    }
    curve.rmsResidual = std::sqrt(sumSq / static_cast<double>(pts.size()));
    curve.valid = true;
    return curve;
}

std::vector<std::string> validateMeasurements(
    const std::vector<ResponseSample>& samples) {
    std::vector<std::string> issues;
    if (samples.size() < 3) issues.push_back("fewer than 3 samples");
    std::vector<ResponseSample> sorted = samples;
    for (const auto& p : samples) {
        if (!finite(p.drive) || !finite(p.output))
            issues.push_back("non-finite sample");
        else if (p.drive < 0.0 || p.drive > 1.0)
            issues.push_back("drive outside 0..1");
        else if (p.output < 0.0)
            issues.push_back("negative output");
    }
    std::sort(sorted.begin(), sorted.end(),
              [](const ResponseSample& a, const ResponseSample& b) {
                  return a.drive < b.drive;
              });
    for (std::size_t i = 1; i < sorted.size(); ++i) {
        if (std::abs(sorted[i].drive - sorted[i - 1].drive) < 1e-9)
            issues.push_back("duplicate drive level");
        if (sorted[i].output < sorted[i - 1].output - 1e-9)
            issues.push_back("output decreases as drive increases");
    }
    if (sorted.size() >= 2) {
        const auto& a = sorted[sorted.size() - 2];
        const auto& b = sorted.back();
        if (b.drive > a.drive + 0.05 &&
            std::abs(b.output - a.output) < 1e-9 && b.output > 0)
            issues.push_back("top end saturated (output flat while drive rises)");
        if (sorted.front().drive > 0.01)
            issues.push_back("no black-level (drive 0) sample");
        if (sorted.back().drive < 0.99)
            issues.push_back("no full-drive sample");
    }
    std::sort(issues.begin(), issues.end());
    issues.erase(std::unique(issues.begin(), issues.end()), issues.end());
    return issues;
}

std::string responseCurveToCsv(const ResponseCurve& curve, int steps) {
    std::ostringstream os;
    os << "drive,output\n";
    steps = std::max(2, steps);
    for (int i = 0; i < steps; ++i) {
        const double d = static_cast<double>(i) / (steps - 1);
        os << d << ',' << curve.predict(d) << '\n';
    }
    return os.str();
}
std::optional<ResponseCurve> responseCurveFromCsv(const std::string& text) {
    std::vector<ResponseSample> samples;
    std::istringstream is(text);
    std::string line;
    while (std::getline(is, line)) {
        std::replace(line.begin(), line.end(), ';', ',');
        const auto comma = line.find(',');
        if (comma == std::string::npos) continue;
        try {
            const double d = std::stod(line.substr(0, comma));
            const double o = std::stod(line.substr(comma + 1));
            samples.push_back({d, o});
        } catch (...) { /* header / junk line */ }
    }
    if (samples.size() < 2) return std::nullopt;
    ResponseCurve curve = fitResponseCurve(samples, true);
    if (!curve.valid) return std::nullopt;
    return curve;
}

// ---------------------------------------------------------- matrix correction
Xyz MatrixCorrection::apply(const Xyz& measured) const {
    return valid ? matrix.mul(measured) : measured;
}
MatrixCorrection fitMatrixCorrection(const std::vector<Xyz>& measured,
                                     const std::vector<Xyz>& target) {
    MatrixCorrection out;
    const std::size_t n = std::min(measured.size(), target.size());
    if (n < 3) return out;
    Matrix3 a{}, b{}; // A = sum m m^T, B = sum t m^T ; M = B A^-1
    for (std::size_t i = 0; i < n; ++i) {
        if (!measured[i].isFinite() || !target[i].isFinite()) return out;
        const double m[3] = {measured[i].x, measured[i].y, measured[i].z};
        const double t[3] = {target[i].x, target[i].y, target[i].z};
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c) {
                a.m[r][c] += m[r] * m[c];
                b.m[r][c] += t[r] * m[c];
            }
    }
    const auto aInv = a.inverse();
    if (!aInv) return out;
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) {
            double s = 0;
            for (int k = 0; k < 3; ++k) s += b.m[r][k] * aInv->m[k][c];
            out.matrix.m[r][c] = s;
        }
    out.valid = true;
    double sum = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const double de = deltaE2000(xyzToLab(target[i]),
                                     xyzToLab(out.apply(measured[i])));
        sum += de;
        out.maxDeltaE = std::max(out.maxDeltaE, de);
    }
    out.meanDeltaE = sum / static_cast<double>(n);
    return out;
}

// ---------------------------------------------------------- white balance
WhiteBalanceResult solveWhiteBalanceXy(const EmitterSet& set, Xy targetWhite,
                                       double targetY, double powerPenalty) {
    WhiteBalanceResult r;
    r.drives.assign(set.emitters.size(), 0.0);
    if (set.emitters.empty() || !targetWhite.isFinite() || targetY <= 0)
        return r;
    const Xyz target = XyY{targetWhite.x, targetWhite.y, targetY}.toXyz();
    const std::size_t cols = set.emitters.size();
    std::vector<std::vector<double>> a(3, std::vector<double>(cols));
    for (std::size_t c = 0; c < cols; ++c) {
        a[0][c] = set.emitters[c].xyzPerUnit.x;
        a[1][c] = set.emitters[c].xyzPerUnit.y;
        a[2][c] = set.emitters[c].xyzPerUnit.z;
    }
    std::vector<double> b = {target.x, target.y, target.z};
    if (powerPenalty > 0) {
        // Rank-1 row: penalizes total power (p.x)^2, not drive spreading.
        std::vector<double> row(cols, 0.0);
        for (std::size_t c = 0; c < cols; ++c)
            row[c] = std::sqrt(powerPenalty) *
                     std::max(0.0, set.emitters[c].powerWatts) / 500.0;
        a.push_back(row);
        b.push_back(0.0);
    }
    r.drives = nnls(a, b);
    // Renormalize to the requested luminance (chromaticity unchanged), then
    // respect per-emitter caps by uniform scale-down.
    Xyz achieved = set.combined(r.drives);
    if (achieved.y > 1e-12) {
        const double s = targetY / achieved.y;
        for (double& d : r.drives) d *= s;
    }
    double capScale = 1.0;
    for (std::size_t i = 0; i < cols; ++i)
        if (r.drives[i] > set.emitters[i].maxDrive && r.drives[i] > 0)
            capScale = std::min(capScale,
                                set.emitters[i].maxDrive / r.drives[i]);
    if (capScale < 1.0) for (double& d : r.drives) d *= capScale;
    achieved = set.combined(r.drives);
    r.achievedY = achieved.y;
    r.powerWatts = set.totalPowerWatts(r.drives);
    if (const auto xy = xyzToXy(achieved)) {
        r.achievedXy = *xy;
        const auto uvT = xyToUv1960(targetWhite);
        const auto uvA = xyToUv1960(*xy);
        if (uvT && uvA)
            r.deltaUv = std::hypot(uvT->u - uvA->u, uvT->v - uvA->v);
    }
    r.feasible = r.deltaUv < 0.002 &&
                 std::abs(r.achievedY - targetY) <= 0.01 * targetY;
    return r;
}
WhiteBalanceResult solveWhiteBalance(const EmitterSet& set, double kelvin,
                                     double targetY, double powerPenalty) {
    return solveWhiteBalanceXy(set, planckianXy(kelvin), targetY, powerPenalty);
}

// ---------------------------------------------------------- fixture calibration
FixtureCalibration buildFixtureCalibration(
    const std::string& fixtureId, const EmitterSet& ideal,
    const std::vector<Xyz>& measuredFullDrive,
    const std::vector<std::vector<ResponseSample>>& samplesPerEmitter,
    double referenceKelvin) {
    FixtureCalibration cal;
    cal.fixtureId = fixtureId;
    cal.referenceKelvin = referenceKelvin;
    cal.measured = measuredEmitterSet(ideal, measuredFullDrive);
    for (std::size_t i = 0; i < ideal.emitters.size(); ++i) {
        if (i < samplesPerEmitter.size() && samplesPerEmitter[i].size() >= 2)
            cal.curves.push_back(fitResponseCurve(samplesPerEmitter[i], true));
        else {
            ResponseCurve identity;
            identity.valid = true;
            cal.curves.push_back(identity);
        }
    }
    cal.valid = !ideal.emitters.empty() &&
                measuredFullDrive.size() >= ideal.emitters.size();
    return cal;
}
std::vector<double> drivesForTarget(const FixtureCalibration& cal,
                                    const Xyz& target) {
    std::vector<double> drives(cal.measured.emitters.size(), 0.0);
    if (!target.isFinite() || target.isBlack()) return drives;
    const MixResult mix = solveMix(cal.measured, target);
    drives = mix.drives;
    for (std::size_t i = 0; i < drives.size() && i < cal.curves.size(); ++i) {
        const ResponseCurve& curve = cal.curves[i];
        if (!curve.valid) continue;
        // Desired linear fraction of full output -> pre-distorted drive.
        const double full = curve.predict(1.0);
        const double desired = curve.blackLevel +
                               clamp01(drives[i]) * (full - curve.blackLevel);
        drives[i] = clamp01(curve.driveForOutput(desired));
    }
    return drives;
}

// ---------------------------------------------------------- inter-fixture
std::string FixtureMatchReport::summary() const {
    std::ostringstream os;
    os << fixtureIds.size() << " fixtures, mean pairwise dE " << meanPairwiseDeltaE
       << ", max " << maxPairwiseDeltaE << " (tolerance " << tolerance << ") -> "
       << (withinTolerance ? "PASS" : "FAIL");
    return os.str();
}
FixtureMatchReport matchFixtures(const std::vector<FixtureCalibration>& fixtures,
                                 const std::vector<Xyz>& testColors,
                                 double tolerance) {
    FixtureMatchReport rep;
    rep.tolerance = tolerance;
    for (const auto& f : fixtures) rep.fixtureIds.push_back(f.fixtureId);
    rep.perFixtureMeanDeltaE.assign(fixtures.size(), 0.0);
    if (fixtures.size() < 2 || testColors.empty()) {
        rep.withinTolerance = fixtures.size() < 2;
        return rep;
    }
    // achieved[color][fixture]
    std::vector<std::vector<Xyz>> achieved(
        testColors.size(), std::vector<Xyz>(fixtures.size()));
    for (std::size_t c = 0; c < testColors.size(); ++c)
        for (std::size_t f = 0; f < fixtures.size(); ++f) {
            // Physical output: pre-distorted drives pass through each
            // emitter's response curve before producing light.
            std::vector<double> drives =
                drivesForTarget(fixtures[f], testColors[c]);
            for (std::size_t i = 0; i < drives.size() &&
                                    i < fixtures[f].curves.size(); ++i) {
                const ResponseCurve& curve = fixtures[f].curves[i];
                if (!curve.valid) continue;
                const double span = curve.predict(1.0) - curve.blackLevel;
                if (span > 1e-12)
                    drives[i] = clamp01((curve.predict(drives[i]) -
                                         curve.blackLevel) / span);
            }
            achieved[c][f] = fixtures[f].measured.combined(drives);
        }
    double pairSum = 0;
    std::size_t pairCount = 0;
    for (std::size_t c = 0; c < testColors.size(); ++c) {
        Xyz mean{};
        for (std::size_t f = 0; f < fixtures.size(); ++f)
            mean = mean + achieved[c][f];
        mean = mean * (1.0 / static_cast<double>(fixtures.size()));
        for (std::size_t f = 0; f < fixtures.size(); ++f)
            rep.perFixtureMeanDeltaE[f] +=
                deltaE2000(xyzToLab(mean), xyzToLab(achieved[c][f])) /
                static_cast<double>(testColors.size());
        for (std::size_t i = 0; i < fixtures.size(); ++i)
            for (std::size_t j = i + 1; j < fixtures.size(); ++j) {
                const double de = deltaE2000(xyzToLab(achieved[c][i]),
                                             xyzToLab(achieved[c][j]));
                pairSum += de;
                ++pairCount;
                rep.maxPairwiseDeltaE = std::max(rep.maxPairwiseDeltaE, de);
            }
    }
    rep.meanPairwiseDeltaE =
        pairCount ? pairSum / static_cast<double>(pairCount) : 0.0;
    rep.withinTolerance = rep.maxPairwiseDeltaE <= tolerance;
    return rep;
}
GamutPolygon commonGamut(const std::vector<EmitterSet>& sets) {
    if (sets.empty()) return {};
    GamutPolygon common = gamutPolygonForEmitters(sets[0]);
    for (std::size_t i = 1; i < sets.size() && common.valid(); ++i)
        common = polygonIntersection(common, gamutPolygonForEmitters(sets[i]));
    return common;
}

// ---------------------------------------------------------- drift
double ThermalModel::junctionTempAt(double minutesOn) const {
    const double t = std::max(0.0, minutesOn);
    const double tau = std::max(1e-6, timeConstantMin);
    return ambientC + steadyStateRiseC * (1.0 - std::exp(-t / tau));
}
double ThermalModel::outputFactorAt(double minutesOn) const {
    return std::max(0.0, 1.0 + tempCoeffPerC *
                                   (junctionTempAt(minutesOn) - ambientC));
}
double ThermalModel::steadyStateFactor() const {
    return std::max(0.0, 1.0 + tempCoeffPerC * steadyStateRiseC);
}
double hoursToOutputFraction(double agingRatePer1000h, double fraction) {
    if (agingRatePer1000h >= 0 || fraction >= 1.0)
        return std::numeric_limits<double>::infinity();
    if (fraction <= 0) return std::numeric_limits<double>::infinity();
    return (fraction - 1.0) / agingRatePer1000h * 1000.0;
}
RecalibrationAdvice adviseRecalibration(const CalibrationProfile& profile,
                                        double currentLampHours, double ambientC,
                                        double thresholdDeltaE) {
    RecalibrationAdvice advice;
    const double factor = driftFactor(profile, ambientC, currentLampHours);
    advice.predictedDeltaE = 30.0 * std::abs(1.0 - factor);
    advice.due = advice.predictedDeltaE >= thresholdDeltaE;
    if (advice.due) {
        advice.hoursUntilDue = 0.0;
        advice.reason = "predicted drift exceeds threshold; recalibrate now";
        return advice;
    }
    // Solve aging-only drift for the threshold, holding ambient fixed.
    const double tempPart = profile.tempCoeffPerC *
                            (ambientC - profile.referenceAmbientC);
    const double agingNow = profile.agingRatePer1000h *
                            std::max(0.0, currentLampHours -
                                              profile.measuredAtHours) / 1000.0;
    const double budget = thresholdDeltaE / 30.0; // allowed |1-factor|
    if (profile.agingRatePer1000h < 0) {
        const double remaining = budget - std::abs(tempPart + agingNow);
        advice.hoursUntilDue =
            std::max(0.0, remaining / -profile.agingRatePer1000h * 1000.0);
        advice.reason = "within tolerance; aging will reach threshold in ~" +
                        std::to_string(static_cast<long long>(
                            advice.hoursUntilDue)) + " h";
    } else {
        advice.hoursUntilDue = std::numeric_limits<double>::infinity();
        advice.reason = "within tolerance; no aging drift configured";
    }
    return advice;
}
char calibrationGrade(double meanDeltaE, double maxDeltaE) {
    const double thresholds[] = {1.0, 2.0, 3.5, 6.0};
    const char grades[] = {'A', 'B', 'C', 'D'};
    int idx = 4;
    for (int i = 0; i < 4; ++i)
        if (meanDeltaE <= thresholds[i]) { idx = i; break; }
    if (idx < 4 && maxDeltaE > 2.0 * thresholds[idx]) ++idx;
    return idx < 4 ? grades[idx] : 'F';
}

} // namespace lumen::color2

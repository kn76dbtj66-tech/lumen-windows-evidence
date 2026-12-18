// LUMEN color5 — measurement-session statistics. Demo mode only.
#include "lumen/color5/measure.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <numeric>
#include <random>
#include <sstream>

namespace lumen::color5 {
namespace {

double deltaE2000Xyz(const Xyz& a, const Xyz& b) {
    return color::deltaE2000(color::xyzToLab(a), color::xyzToLab(b));
}
double medianOf(std::vector<double> v) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    const std::size_t n = v.size();
    return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2.0;
}
std::vector<Xyz> xyzOf(const std::vector<XyzSample>& samples) {
    std::vector<Xyz> out;
    out.reserve(samples.size());
    for (const auto& s : samples) out.push_back(s.xyz);
    return out;
}

} // namespace

Xyz averageXyz(const std::vector<Xyz>& values) {
    if (values.empty()) return {};
    Xyz sum{};
    for (const Xyz& v : values) sum = sum + v;
    return sum * (1.0 / static_cast<double>(values.size()));
}

Xyz weightedAverageXyz(const std::vector<Xyz>& values,
                       const std::vector<double>& weights) {
    const std::size_t n = std::min(values.size(), weights.size());
    double wSum = 0;
    Xyz sum{};
    for (std::size_t i = 0; i < n; ++i) {
        const double w = std::max(0.0, weights[i]);
        sum = sum + values[i] * w;
        wSum += w;
    }
    if (wSum <= 0) return averageXyz(values);
    return sum * (1.0 / wSum);
}

Xyz medianXyz(const std::vector<Xyz>& values) {
    if (values.empty()) return {};
    std::vector<double> xs, ys, zs;
    for (const Xyz& v : values) {
        xs.push_back(v.x);
        ys.push_back(v.y);
        zs.push_back(v.z);
    }
    return {medianOf(xs), medianOf(ys), medianOf(zs)};
}

SampleStats sampleStats(const std::vector<XyzSample>& samples) {
    SampleStats s;
    s.count = samples.size();
    if (samples.empty()) return s;
    const std::vector<Xyz> vals = xyzOf(samples);
    s.mean = averageXyz(vals);
    s.median = medianXyz(vals);
    s.meanY = s.mean.y;
    s.minY = s.maxY = vals.front().y;
    double varX = 0, varY = 0, varZ = 0;
    for (const Xyz& v : vals) {
        varX += (v.x - s.mean.x) * (v.x - s.mean.x);
        varY += (v.y - s.mean.y) * (v.y - s.mean.y);
        varZ += (v.z - s.mean.z) * (v.z - s.mean.z);
        s.minY = std::min(s.minY, v.y);
        s.maxY = std::max(s.maxY, v.y);
    }
    const double n = static_cast<double>(vals.size());
    s.stdDev = {std::sqrt(varX / n), std::sqrt(varY / n), std::sqrt(varZ / n)};
    s.yCoefficientOfVariation = s.meanY != 0 ? s.stdDev.y / std::abs(s.meanY) : 0;
    return s;
}

std::vector<XyzSample> rejectOutliers(const std::vector<XyzSample>& samples,
                                      double madThreshold, double minKeepDeltaE) {
    if (samples.size() <= 2) return samples;
    const Xyz med = medianXyz(xyzOf(samples));
    std::vector<double> dist;
    dist.reserve(samples.size());
    for (const auto& s : samples) dist.push_back(deltaE2000Xyz(s.xyz, med));
    const double medD = medianOf(dist);
    std::vector<double> dev;
    dev.reserve(dist.size());
    for (double d : dist) dev.push_back(std::abs(d - medD));
    const double mad = medianOf(dev);
    const double limit = medD + std::max(madThreshold * 1.4826 * mad, minKeepDeltaE);
    std::vector<XyzSample> kept;
    for (std::size_t i = 0; i < samples.size(); ++i)
        if (dist[i] <= limit) kept.push_back(samples[i]);
    return kept.empty() ? samples : kept;
}

Repeatability repeatability(const std::vector<XyzSample>& samples) {
    Repeatability r;
    if (samples.empty()) return r;
    r.empty = false;
    const SampleStats stats = sampleStats(samples);
    double sum = 0;
    for (const auto& s : samples) {
        const double d = deltaE2000Xyz(s.xyz, stats.mean);
        sum += d;
        r.maxDeltaE = std::max(r.maxDeltaE, d);
    }
    r.meanDeltaE = sum / static_cast<double>(samples.size());
    r.stdYPercent = stats.yCoefficientOfVariation * 100.0;
    return r;
}

DriftReport driftReport(const std::vector<XyzSample>& samples) {
    DriftReport r;
    if (samples.size() < 2) return r;
    std::vector<XyzSample> sorted = samples;
    std::sort(sorted.begin(), sorted.end(),
              [](const XyzSample& a, const XyzSample& b) {
                  return a.timeSec < b.timeSec;
              });
    const double spanSec = sorted.back().timeSec - sorted.front().timeSec;
    if (spanSec <= 0) return r;
    r.hours = spanSec / 3600.0;
    r.deltaEFirstLast = deltaE2000Xyz(sorted.front().xyz, sorted.back().xyz);
    if (sorted.front().xyz.y != 0)
        r.yChangePercent =
            (sorted.back().xyz.y - sorted.front().xyz.y) / sorted.front().xyz.y * 100.0;
    // Least-squares slopes vs hours.
    const double n = static_cast<double>(sorted.size());
    double meanT = 0, meanY = 0, meanXyX = 0, meanXyY = 0;
    std::vector<double> ts, xyXs, xyYs;
    for (const auto& s : sorted) {
        const double t = (s.timeSec - sorted.front().timeSec) / 3600.0;
        const auto xy = color::xyzToXy(s.xyz).value_or(Xy{});
        ts.push_back(t);
        xyXs.push_back(xy.x);
        xyYs.push_back(xy.y);
        meanT += t;
        meanY += s.xyz.y;
        meanXyX += xy.x;
        meanXyY += xy.y;
    }
    meanT /= n; meanY /= n; meanXyX /= n; meanXyY /= n;
    double covY = 0, covX = 0, covYc = 0, varT = 0;
    for (std::size_t i = 0; i < sorted.size(); ++i) {
        const double dt = ts[i] - meanT;
        varT += dt * dt;
        covY += dt * (sorted[i].xyz.y - meanY);
        covX += dt * (xyXs[i] - meanXyX);
        covYc += dt * (xyYs[i] - meanXyY);
    }
    if (varT <= 0) return r;
    r.slopeYPerHour = covY / varT;
    r.slopeXyPerHour = std::hypot(covX / varT, covYc / varT);
    r.valid = true;
    return r;
}

UncertaintyReport monteCarloDeltaE(const Xyz& target, const Xyz& sigma,
                                   std::size_t trials, std::uint64_t seed) {
    UncertaintyReport r;
    r.trials = trials;
    if (trials == 0) return r;
    std::mt19937_64 rng(seed);
    std::normal_distribution<double> gauss(0.0, 1.0);
    std::vector<double> values;
    values.reserve(trials);
    double sum = 0;
    for (std::size_t i = 0; i < trials; ++i) {
        const Xyz perturbed{target.x + gauss(rng) * std::abs(sigma.x),
                            target.y + gauss(rng) * std::abs(sigma.y),
                            target.z + gauss(rng) * std::abs(sigma.z)};
        const double d = deltaE2000Xyz(perturbed, target);
        values.push_back(d);
        sum += d;
        r.maxDeltaE = std::max(r.maxDeltaE, d);
    }
    r.meanDeltaE = sum / static_cast<double>(trials);
    std::sort(values.begin(), values.end());
    const std::size_t idx = static_cast<std::size_t>(
        std::min<double>(values.size() - 1, std::ceil(0.95 * trials) - 1));
    r.p95DeltaE = values[idx];
    return r;
}

double toleranceDistance(const Xyz& xyz, const XyzTolerance& tol) {
    auto term = [](double v, double center, double radius) {
        const double r = std::abs(radius);
        if (r <= 0) return v == center ? 0.0 : 1e9;
        const double t = (v - center) / r;
        return t * t;
    };
    return std::sqrt(term(xyz.x, tol.center.x, tol.radii.x) +
                     term(xyz.y, tol.center.y, tol.radii.y) +
                     term(xyz.z, tol.center.z, tol.radii.z));
}

bool withinTolerance(const Xyz& xyz, const XyzTolerance& tol) {
    return toleranceDistance(xyz, tol) <= 1.0;
}

std::vector<std::size_t> rankByDeltaE(const std::vector<XyzSample>& samples,
                                      const Xyz& target) {
    std::vector<std::size_t> idx(samples.size());
    std::iota(idx.begin(), idx.end(), std::size_t{0});
    std::sort(idx.begin(), idx.end(), [&](std::size_t a, std::size_t b) {
        return deltaE2000Xyz(samples[a].xyz, target) <
               deltaE2000Xyz(samples[b].xyz, target);
    });
    return idx;
}

SessionReport analyzeSession(const MeasurementSession& session) {
    SessionReport r;
    r.stats = sampleStats(session.samples);
    r.repeat = repeatability(session.samples);
    r.drift = driftReport(session.samples);
    if (session.samples.empty()) return r;
    double sum = 0;
    std::size_t within = 0;
    for (const auto& s : session.samples) {
        const double d = deltaE2000Xyz(s.xyz, session.target);
        sum += d;
        r.maxDeltaEToTarget = std::max(r.maxDeltaEToTarget, d);
        if (d <= session.toleranceDeltaE) ++within;
    }
    r.meanDeltaEToTarget = sum / static_cast<double>(session.samples.size());
    r.fractionWithinTolerance =
        static_cast<double>(within) / static_cast<double>(session.samples.size());
    r.pass = r.meanDeltaEToTarget <= session.toleranceDeltaE &&
             r.maxDeltaEToTarget <= 2.0 * session.toleranceDeltaE;
    return r;
}

std::string sessionToCsv(const MeasurementSession& session) {
    std::ostringstream out;
    out << "label,time_sec,x,y,z,delta_e2000_to_target\n";
    out << std::fixed << std::setprecision(6);
    for (const auto& s : session.samples) {
        out << s.label << ',' << s.timeSec << ',' << s.xyz.x << ',' << s.xyz.y
            << ',' << s.xyz.z << ',' << deltaE2000Xyz(s.xyz, session.target)
            << '\n';
    }
    return out.str();
}

std::string sessionReportText(const MeasurementSession& session) {
    const SessionReport r = analyzeSession(session);
    std::ostringstream out;
    out << std::fixed << std::setprecision(3);
    out << "Session: " << (session.name.empty() ? "(unnamed)" : session.name)
        << "\nSamples: " << r.stats.count
        << "\nMean XYZ: " << r.stats.mean.x << ", " << r.stats.mean.y << ", "
        << r.stats.mean.z
        << "\nMean deltaE2000 to target: " << r.meanDeltaEToTarget
        << "\nMax deltaE2000 to target: " << r.maxDeltaEToTarget
        << "\nWithin tolerance (" << session.toleranceDeltaE << "): "
        << (r.fractionWithinTolerance * 100.0) << "%"
        << "\nRepeatability mean/max deltaE: " << r.repeat.meanDeltaE << " / "
        << r.repeat.maxDeltaE
        << "\nVerdict: " << (r.pass ? "PASS" : "FAIL") << '\n';
    if (r.drift.valid)
        out << "Drift: " << r.drift.slopeYPerHour << " Y/hour over "
            << r.drift.hours << " h\n";
    return out.str();
}

} // namespace lumen::color5

// LUMEN fixture depth-13: strobe/flash timing planning. See strobe.hpp.
#include "lumen/fix13/strobe.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace lumen::fix13 {
namespace {
bool fin(double v) { return std::isfinite(v); }
bool validDuty(double d) { return fin(d) && d > 0.0 && d <= 1.0; }
constexpr double kPi = 3.14159265358979323846;
} // namespace

std::optional<double> strobePeriodSeconds(double rateHz) {
    if (!fin(rateHz) || rateHz <= 0.0) return std::nullopt;
    return 1.0 / rateHz;
}
std::optional<double> strobeRateHz(double periodSeconds) {
    if (!fin(periodSeconds) || periodSeconds <= 0.0) return std::nullopt;
    return 1.0 / periodSeconds;
}
std::optional<double> pulseWidthSeconds(double rateHz, double duty) {
    auto period = strobePeriodSeconds(rateHz);
    if (!period || !validDuty(duty)) return std::nullopt;
    return *period * duty;
}
std::optional<double> dutyFraction(double rateHz, double pulseSeconds) {
    auto period = strobePeriodSeconds(rateHz);
    if (!period || !fin(pulseSeconds) || pulseSeconds <= 0.0 || pulseSeconds > *period)
        return std::nullopt;
    return pulseSeconds / *period;
}
std::optional<double> darkGapSeconds(double rateHz, double duty) {
    auto period = strobePeriodSeconds(rateHz);
    auto pulse = pulseWidthSeconds(rateHz, duty);
    if (!period || !pulse) return std::nullopt;
    return *period - *pulse;
}

std::optional<long long> flashesInWindow(double rateHz, double windowSeconds) {
    if (!fin(rateHz) || rateHz < 0.0 || !fin(windowSeconds) || windowSeconds <= 0.0)
        return std::nullopt;
    if (rateHz == 0.0) return 0LL;
    // Starts at k/rate < window  <=>  k < rate*window.
    const double x = rateHz * windowSeconds;
    if (!fin(x) || x > 9.0e18) return std::nullopt;
    return static_cast<long long>(std::ceil(x - 1e-9));
}
std::optional<double> flashesDuringRamp(double fromHz, double toHz, double durationSeconds) {
    if (!fin(fromHz) || !fin(toHz) || !fin(durationSeconds) || fromHz < 0.0 || toHz < 0.0 ||
        durationSeconds < 0.0)
        return std::nullopt;
    return 0.5 * (fromHz + toHz) * durationSeconds;
}
std::optional<double> rampDurationForFlashes(double fromHz, double toHz, double flashes) {
    if (!fin(fromHz) || !fin(toHz) || !fin(flashes) || fromHz < 0.0 || toHz < 0.0 ||
        flashes < 0.0)
        return std::nullopt;
    if (flashes == 0.0) return 0.0;
    const double mean = 0.5 * (fromHz + toHz);
    if (mean <= 0.0) return std::nullopt;
    return flashes / mean;
}

std::optional<double> energyPerFlashJ(double peakW, double pulseSeconds) {
    if (!fin(peakW) || !fin(pulseSeconds) || peakW < 0.0 || pulseSeconds < 0.0)
        return std::nullopt;
    return peakW * pulseSeconds;
}
std::optional<double> averagePowerW(double peakW, double duty) {
    if (!fin(peakW) || peakW < 0.0 || !fin(duty) || duty < 0.0 || duty > 1.0)
        return std::nullopt;
    return peakW * duty;
}
std::optional<double> peakPowerW(double averageW, double duty) {
    if (!fin(averageW) || averageW < 0.0 || !validDuty(duty)) return std::nullopt;
    return averageW / duty;
}
std::optional<DutyCap> maxDutyForAveragePower(double peakW, double averageCapW) {
    if (!fin(peakW) || !fin(averageCapW) || peakW < 0.0 || averageCapW < 0.0)
        return std::nullopt;
    if (peakW == 0.0) return DutyCap{1.0, true};
    const double duty = averageCapW / peakW;
    if (duty >= 1.0) return DutyCap{1.0, duty > 1.0};
    return DutyCap{duty, false};
}

std::optional<PhaseSpread> phaseSpread(const std::vector<double>& phasesDeg) {
    if (phasesDeg.empty()) return std::nullopt;
    std::vector<double> p;
    p.reserve(phasesDeg.size());
    double sx = 0.0, sy = 0.0;
    for (double deg : phasesDeg) {
        if (!fin(deg)) return std::nullopt;
        double n = std::fmod(deg, 360.0);
        if (n < 0.0) n += 360.0;
        p.push_back(n);
        const double rad = n * kPi / 180.0;
        sx += std::cos(rad);
        sy += std::sin(rad);
    }
    std::sort(p.begin(), p.end());
    double largestGap = 0.0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const double next = (i + 1 < p.size()) ? p[i + 1] : p[0] + 360.0;
        largestGap = std::max(largestGap, next - p[i]);
    }
    PhaseSpread out;
    out.count = p.size();
    out.spreadDeg = (p.size() == 1) ? 0.0 : 360.0 - largestGap;
    out.meanResultant = std::hypot(sx, sy) / static_cast<double>(p.size());
    if (out.meanResultant > 1e-12) {
        double mean = std::atan2(sy, sx) * 180.0 / kPi;
        if (mean < 0.0) mean += 360.0;
        out.meanPhaseDeg = mean;
    }
    return out;
}
std::optional<double> alignDelaySeconds(double phaseDeg, double referenceDeg, double rateHz) {
    auto period = strobePeriodSeconds(rateHz);
    if (!period || !fin(phaseDeg) || !fin(referenceDeg)) return std::nullopt;
    double diff = std::fmod(referenceDeg - phaseDeg, 360.0);
    if (diff < 0.0) diff += 360.0;
    return diff / 360.0 * *period;
}

std::vector<StrobeIssue> validateFlashLimit(const FlashLimit& limit) {
    std::vector<StrobeIssue> issues;
    if (limit.maxRateHz && (!fin(*limit.maxRateHz) || *limit.maxRateHz < 0.0))
        issues.push_back({"invalid_max_rate", "max rate must be >= 0 Hz"});
    if (limit.maxFlashes && *limit.maxFlashes < 0)
        issues.push_back({"invalid_max_flashes", "max flashes must be >= 0"});
    if (limit.maxFlashes && (!fin(limit.windowSeconds) || limit.windowSeconds <= 0.0))
        issues.push_back({"invalid_window", "flash window must be > 0 s"});
    if (!limit.maxRateHz && !limit.maxFlashes)
        issues.push_back({"empty_limit", "no flash limit declared; nothing can be judged"});
    return issues;
}

StrobeAssessment assessStrobe(const StrobeFixture& fixture, const FlashLimit& limit) {
    StrobeAssessment out;
    out.id = fixture.id;
    bool invalid = false;
    if (fixture.id.empty()) {
        out.issues.push_back({"empty_id", "strobe fixture with empty id"});
        invalid = true;
    }
    if (fixture.rateHz && (!fin(*fixture.rateHz) || *fixture.rateHz < 0.0)) {
        out.issues.push_back({"invalid_rate", fixture.id + ": rate must be >= 0 Hz"});
        invalid = true;
    }
    if (fixture.dutyFraction &&
        (!fin(*fixture.dutyFraction) || *fixture.dutyFraction < 0.0 ||
         *fixture.dutyFraction > 1.0)) {
        out.issues.push_back({"invalid_duty", fixture.id + ": duty must be in [0,1]"});
        invalid = true;
    }
    if (fixture.peakW && (!fin(*fixture.peakW) || *fixture.peakW < 0.0)) {
        out.issues.push_back({"invalid_peak", fixture.id + ": peak power must be >= 0 W"});
        invalid = true;
    }
    if (fixture.peakW && fixture.dutyFraction && !invalid)
        out.averageW = averagePowerW(*fixture.peakW, *fixture.dutyFraction);
    if (invalid) {
        out.verdict = FlashVerdict::Invalid;
        return out;
    }
    if (!fixture.rateHz) {
        out.verdict = FlashVerdict::Unknown;
        out.issues.push_back({"unknown_rate", fixture.id + ": rate unknown, not judged"});
        return out;
    }
    if (!validateFlashLimit(limit).empty()) {
        out.verdict = FlashVerdict::Unknown;
        return out;
    }
    bool exceeds = false;
    if (limit.maxRateHz && *fixture.rateHz > *limit.maxRateHz) exceeds = true;
    if (limit.maxFlashes) {
        out.flashesInWindow = flashesInWindow(*fixture.rateHz, limit.windowSeconds);
        if (out.flashesInWindow && *out.flashesInWindow > *limit.maxFlashes) exceeds = true;
    }
    out.verdict = exceeds ? FlashVerdict::Exceeds : FlashVerdict::Within;
    return out;
}

StrobeReport evaluateStrobe(const std::vector<StrobeFixture>& fixtures,
                            const FlashLimit& limit) {
    StrobeReport report;
    for (auto& issue : validateFlashLimit(limit)) report.issues.push_back(issue);
    std::set<std::string> seen;
    double worstRate = -1.0;
    for (const auto& f : fixtures) {
        if (!f.id.empty() && !seen.insert(f.id).second)
            report.issues.push_back({"duplicate_id", "duplicate strobe id: " + f.id});
        StrobeAssessment a = assessStrobe(f, limit);
        switch (a.verdict) {
            case FlashVerdict::Within: ++report.within; break;
            case FlashVerdict::Exceeds:
                ++report.exceeds;
                if (f.rateHz && *f.rateHz > worstRate) {
                    worstRate = *f.rateHz;
                    report.worstId = f.id;
                }
                break;
            case FlashVerdict::Unknown: ++report.unknown; break;
            case FlashVerdict::Invalid: ++report.invalid; break;
        }
        report.fixtures.push_back(std::move(a));
    }
    const std::size_t assessed = report.within + report.exceeds;
    if (assessed > 0)
        report.passRate = static_cast<double>(report.within) / static_cast<double>(assessed);
    return report;
}

} // namespace lumen::fix13

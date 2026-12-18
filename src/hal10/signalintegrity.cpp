// LUMEN hal10 signal-integrity implementation. Arithmetic only: no device
// opened, no waveform measured, nothing transmitted (AGENTS.md S39).
#include "lumen/hal10/signalintegrity.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace lumen::hal10 {
namespace {

hal2::Issue issue(hal2::Severity sev, const char* code, std::string msg, std::string ctx) {
    return {sev, code, std::move(msg), std::move(ctx)};
}
bool finitePos(double v) { return std::isfinite(v) && v > 0.0; }
double clampVf(double vf) { return std::clamp(std::isfinite(vf) ? vf : 0.66, 0.1, 1.0); }
constexpr double kLightMPerNs = 0.299792458;
std::string fmt(const char* pattern, double a) {
    char buf[192];
    std::snprintf(buf, sizeof buf, pattern, a);
    return buf;
}
int verdictRank(SignalVerdict v) {
    switch (v) {
        case SignalVerdict::Clean: return 0;
        case SignalVerdict::Marginal: return 1;
        case SignalVerdict::Degraded: return 2;
        case SignalVerdict::Unusable: return 3;
    }
    return 0;
}

}  // namespace

const char* signalVerdictName(SignalVerdict v) {
    switch (v) {
        case SignalVerdict::Clean: return "clean";
        case SignalVerdict::Marginal: return "marginal";
        case SignalVerdict::Degraded: return "degraded";
        case SignalVerdict::Unusable: return "unusable";
    }
    return "?";
}

double propagationDelayNs(double lengthM, double velocityFactor) {
    if (!finitePos(lengthM)) return 0.0;
    return lengthM / (kLightMPerNs * clampVf(velocityFactor));
}

double reflectionCoefficient(double loadOhms, double characteristicOhms) {
    if (!finitePos(characteristicOhms)) return 1.0;
    if (loadOhms == 0.0) return -1.0;  // short circuit
    if (!finitePos(loadOhms)) return 1.0;  // open / degenerate
    return (loadOhms - characteristicOhms) / (loadOhms + characteristicOhms);
}

double vswr(double gamma) {
    const double g = std::fabs(std::isfinite(gamma) ? gamma : 1.0);
    if (g >= 1.0) return std::numeric_limits<double>::infinity();
    return (1.0 + g) / (1.0 - g);
}

double returnLossDb(double gamma) {
    const double g = std::fabs(std::isfinite(gamma) ? gamma : 1.0);
    if (g == 0.0) return std::numeric_limits<double>::infinity();
    if (g >= 1.0) return 0.0;
    return -20.0 * std::log10(g);
}

double stubLimitM(double driverRiseNs, double velocityFactor) {
    if (!finitePos(driverRiseNs)) return 0.0;
    return driverRiseNs * kLightMPerNs * clampVf(velocityFactor) / 10.0;
}

double rcRiseTimeNs(double sourceOhms, double capacitancePf) {
    if (!finitePos(sourceOhms) || !finitePos(capacitancePf)) return 0.0;
    return 2.2 * sourceOhms * capacitancePf * 1e-3;  // ohm*pF -> ns is 1e-3
}

SegmentEvaluation evaluateSegment(const SignalSegment& s) {
    SegmentEvaluation ev;
    const bool unterminated = !(s.terminationOhms > 0.0);
    ev.delayNs = propagationDelayNs(s.lengthM, s.velocityFactor);
    ev.gamma = unterminated ? 1.0
                            : reflectionCoefficient(s.terminationOhms, s.characteristicOhms);
    ev.vswr = vswr(ev.gamma);
    ev.returnLossDb = returnLossDb(ev.gamma);
    ev.totalCapacitancePf =
        (finitePos(s.lengthM) && finitePos(s.capacitancePfPerM))
            ? s.lengthM * s.capacitancePfPerM
            : 0.0;
    ev.rcRiseNs = rcRiseTimeNs(s.sourceOhms, ev.totalCapacitancePf);
    const double driver = finitePos(s.driverRiseNs) ? s.driverRiseNs : 0.0;
    ev.effectiveRiseNs = std::sqrt(driver * driver + ev.rcRiseNs * ev.rcRiseNs);
    ev.bitPeriodNs = finitePos(s.baud) ? 1e9 / s.baud : 0.0;
    ev.riseFraction = ev.bitPeriodNs > 0.0 ? ev.effectiveRiseNs / ev.bitPeriodNs : 0.0;
    ev.stubLimitM = stubLimitM(s.driverRiseNs, s.velocityFactor);
    ev.stubFraction =
        (finitePos(s.stubM) && ev.stubLimitM > 0.0) ? s.stubM / ev.stubLimitM : 0.0;
    ev.attenuationDb = (finitePos(s.lengthM) && std::isfinite(s.attenuationDbPer100m) &&
                        s.attenuationDbPer100m > 0.0)
                           ? s.attenuationDbPer100m * s.lengthM / 100.0
                           : 0.0;

    auto add = [&](hal2::Severity sev, const char* code, std::string msg) {
        ev.issues.push_back(issue(sev, code, std::move(msg), s.id));
    };
    if (!finitePos(s.lengthM))
        add(hal2::Severity::Error, "signal.bad-length", "segment length must be positive");
    if (!finitePos(s.characteristicOhms))
        add(hal2::Severity::Error, "signal.bad-impedance",
            "characteristic impedance must be positive");
    if (!finitePos(s.baud))
        add(hal2::Severity::Error, "signal.bad-baud", "baud rate must be positive");
    if (unterminated) {
        add(hal2::Severity::Error, "signal.unterminated",
            "no termination: open end reflects the full wave (Gamma = 1)");
    } else if (std::fabs(ev.gamma) > 0.5) {
        add(hal2::Severity::Error, "signal.severe-mismatch",
            fmt("termination mismatch |Gamma| = %.2f reflects most of the wave",
                std::fabs(ev.gamma)));
    } else if (std::fabs(ev.gamma) > 0.2) {
        add(hal2::Severity::Warning, "signal.mismatch",
            fmt("termination mismatch |Gamma| = %.2f (check 120 ohm DMX cable/terminator)",
                std::fabs(ev.gamma)));
    }
    if (ev.stubFraction > 2.0) {
        add(hal2::Severity::Error, "signal.stub-too-long",
            fmt("stub is %.1fx the rise-time stub limit", ev.stubFraction));
    } else if (ev.stubFraction > 1.0) {
        add(hal2::Severity::Error, "signal.stub-over-limit",
            fmt("stub is %.2fx the rise-time stub limit", ev.stubFraction));
    } else if (ev.stubFraction > 0.7) {
        add(hal2::Severity::Warning, "signal.stub-near-limit",
            fmt("stub is %.0f%% of the rise-time stub limit", ev.stubFraction * 100.0));
    }
    if (ev.riseFraction > 0.5) {
        add(hal2::Severity::Error, "signal.rise-too-slow",
            fmt("effective rise time is %.0f%% of the bit period; eye is closed",
                ev.riseFraction * 100.0));
    } else if (ev.riseFraction > 0.3) {
        add(hal2::Severity::Warning, "signal.rise-slow",
            fmt("effective rise time is %.0f%% of the bit period (cable capacitance)",
                ev.riseFraction * 100.0));
    }
    if (ev.attenuationDb > 12.0) {
        add(hal2::Severity::Error, "signal.attenuation-high",
            fmt("modelled attenuation %.1f dB leaves little receiver margin",
                ev.attenuationDb));
    } else if (ev.attenuationDb > 6.0) {
        add(hal2::Severity::Warning, "signal.attenuation",
            fmt("modelled attenuation %.1f dB; consider a splitter/repeater",
                ev.attenuationDb));
    }

    const bool unusable = unterminated || std::fabs(ev.gamma) > 0.5 ||
                          ev.riseFraction > 0.5 || ev.stubFraction > 2.0;
    if (unusable) {
        ev.verdict = SignalVerdict::Unusable;
    } else if (hal2::hasErrors(ev.issues)) {
        ev.verdict = SignalVerdict::Degraded;
    } else if (!ev.issues.empty()) {
        ev.verdict = SignalVerdict::Marginal;
    } else {
        ev.verdict = SignalVerdict::Clean;
    }
    return ev;
}

bool SignalPlan::addSegment(const SignalSegment& segment, std::string* error) {
    if (!hal2::isValidId(segment.id)) {
        if (error) *error = "invalid segment id";
        return false;
    }
    if (findSegment(segment.id) != nullptr) {
        if (error) *error = "duplicate segment id: " + segment.id;
        return false;
    }
    segments_.push_back(segment);
    return true;
}

bool SignalPlan::removeSegment(const std::string& id) {
    const auto it = std::find_if(segments_.begin(), segments_.end(),
                                 [&](const SignalSegment& s) { return s.id == id; });
    if (it == segments_.end()) return false;
    segments_.erase(it);
    return true;
}

const SignalSegment* SignalPlan::findSegment(const std::string& id) const {
    for (const auto& s : segments_)
        if (s.id == id) return &s;
    return nullptr;
}

double SignalPlan::totalLengthM() const {
    double total = 0.0;
    for (const auto& s : segments_)
        if (finitePos(s.lengthM)) total += s.lengthM;
    return total;
}

double SignalPlan::totalDelayNs() const {
    double total = 0.0;
    for (const auto& s : segments_) total += propagationDelayNs(s.lengthM, s.velocityFactor);
    return total;
}

std::size_t SignalPlan::terminatedCount() const {
    std::size_t n = 0;
    for (const auto& s : segments_)
        if (s.terminationOhms > 0.0) ++n;
    return n;
}

std::optional<std::string> SignalPlan::worstSegmentId() const {
    std::optional<std::string> worst;
    int worstRank = -1;
    double worstRise = -1.0;
    for (const auto& s : segments_) {
        const auto ev = evaluateSegment(s);
        const int rank = verdictRank(ev.verdict);
        if (rank > worstRank || (rank == worstRank && ev.riseFraction > worstRise)) {
            worst = s.id;
            worstRank = rank;
            worstRise = ev.riseFraction;
        }
    }
    return worst;
}

SignalPlan SignalPlan::withProperTermination(double ohms) const {
    SignalPlan copy = *this;
    for (std::size_t i = 0; i < copy.segments_.size(); ++i)
        copy.segments_[i].terminationOhms =
            (i + 1 == copy.segments_.size()) ? ohms : 0.0;
    return copy;
}

std::vector<hal2::Issue> SignalPlan::validate() const {
    std::vector<hal2::Issue> issues;
    if (segments_.empty()) {
        issues.push_back(issue(hal2::Severity::Error, "signal.empty-plan",
                               "chain has no segments", ""));
        return issues;
    }
    for (const auto& s : segments_) {
        const auto ev = evaluateSegment(s);
        // Per-segment termination findings are re-judged at chain level
        // below (only the far end should be terminated).
        for (const auto& i : ev.issues)
            if (i.code != "signal.unterminated") issues.push_back(i);
    }
    const std::size_t terminated = terminatedCount();
    if (terminated == 0) {
        issues.push_back(issue(hal2::Severity::Error, "signal.chain-unterminated",
                               "no segment is terminated; terminate the far end", ""));
    } else if (terminated > 1) {
        issues.push_back(issue(hal2::Severity::Warning, "signal.double-termination",
                               "more than one termination loads the driver and "
                               "halves the signal swing",
                               ""));
    } else if (!(segments_.back().terminationOhms > 0.0)) {
        issues.push_back(issue(hal2::Severity::Warning, "signal.termination-not-at-end",
                               "the single termination is not on the final segment",
                               segments_.back().id));
    }
    double lo = std::numeric_limits<double>::max();
    double hi = 0.0;
    for (const auto& s : segments_)
        if (finitePos(s.characteristicOhms)) {
            lo = std::min(lo, s.characteristicOhms);
            hi = std::max(hi, s.characteristicOhms);
        }
    if (hi - lo > 20.0)
        issues.push_back(issue(hal2::Severity::Warning, "signal.mixed-impedance",
                               fmt("characteristic impedance spread %.0f ohm along the "
                                   "chain (mixed cable types reflect at every joint)",
                                   hi - lo),
                               ""));
    return issues;
}

std::string SignalPlan::summary() const {
    char buf[320];
    const auto worst = worstSegmentId();
    std::snprintf(buf, sizeof buf,
                  "signal chain: %zu segments, %.0f m, %.0f ns delay, %zu terminated, "
                  "worst %s",
                  segments_.size(), totalLengthM(), totalDelayNs(), terminatedCount(),
                  worst ? worst->c_str() : "-");
    return buf;
}

std::string SignalPlan::toCsv() const {
    std::string out =
        "id,length_m,characteristic_ohms,termination_ohms,stub_m,gamma,rise_fraction,"
        "verdict\n";
    char buf[256];
    for (const auto& s : segments_) {
        const auto ev = evaluateSegment(s);
        std::snprintf(buf, sizeof buf, "%s,%.1f,%.0f,%.0f,%.1f,%.3f,%.3f,%s\n",
                      s.id.c_str(), s.lengthM, s.characteristicOhms, s.terminationOhms,
                      s.stubM, ev.gamma, ev.riseFraction, signalVerdictName(ev.verdict));
        out += buf;
    }
    return out;
}

}  // namespace lumen::hal10

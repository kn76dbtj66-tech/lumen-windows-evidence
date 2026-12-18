#include "lumen/fix15/motion.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace lumen::fix15 {
namespace {
bool fin(double v) { return std::isfinite(v); }
bool profileArgsOk(double d, double vmax, double amax) {
    return fin(d) && fin(vmax) && fin(amax) && d >= 0.0 && vmax > 0.0 && amax > 0.0;
}
} // namespace

std::optional<MotionProfile> motionProfile(double distanceDeg, double maxVelDegPerSec,
                                           double maxAccelDegPerSec2) {
    if (!profileArgsOk(distanceDeg, maxVelDegPerSec, maxAccelDegPerSec2)) return std::nullopt;
    MotionProfile p;
    p.distanceDeg = distanceDeg;
    if (distanceDeg == 0.0) return p; // real zero-time profile
    const double rampDistanceBoth = maxVelDegPerSec * maxVelDegPerSec / maxAccelDegPerSec2;
    if (distanceDeg >= rampDistanceBoth) {
        p.triangular = false;
        p.peakVelDegPerSec = maxVelDegPerSec;
        p.accelTimeSec = maxVelDegPerSec / maxAccelDegPerSec2;
        p.accelDistanceDeg = 0.5 * rampDistanceBoth;
        p.cruiseTimeSec = (distanceDeg - rampDistanceBoth) / maxVelDegPerSec;
    } else {
        p.triangular = true;
        p.peakVelDegPerSec = std::sqrt(distanceDeg * maxAccelDegPerSec2);
        p.accelTimeSec = p.peakVelDegPerSec / maxAccelDegPerSec2;
        p.accelDistanceDeg = 0.5 * distanceDeg;
        p.cruiseTimeSec = 0.0;
    }
    p.timeSec = 2.0 * p.accelTimeSec + p.cruiseTimeSec;
    return p;
}

std::optional<double> motionDistanceAt(double distanceDeg, double maxVelDegPerSec,
                                       double maxAccelDegPerSec2, double tSec) {
    const auto p = motionProfile(distanceDeg, maxVelDegPerSec, maxAccelDegPerSec2);
    if (!p || !fin(tSec) || tSec < 0.0 || tSec > p->timeSec) return std::nullopt;
    const double a = maxAccelDegPerSec2;
    if (tSec <= p->accelTimeSec) return 0.5 * a * tSec * tSec;
    if (tSec <= p->accelTimeSec + p->cruiseTimeSec)
        return p->accelDistanceDeg + p->peakVelDegPerSec * (tSec - p->accelTimeSec);
    const double remaining = p->timeSec - tSec;
    return distanceDeg - 0.5 * a * remaining * remaining;
}

std::optional<double> motionVelocityAt(double distanceDeg, double maxVelDegPerSec,
                                       double maxAccelDegPerSec2, double tSec) {
    const auto p = motionProfile(distanceDeg, maxVelDegPerSec, maxAccelDegPerSec2);
    if (!p || !fin(tSec) || tSec < 0.0 || tSec > p->timeSec) return std::nullopt;
    if (tSec <= p->accelTimeSec) return maxAccelDegPerSec2 * tSec;
    if (tSec <= p->accelTimeSec + p->cruiseTimeSec) return p->peakVelDegPerSec;
    return maxAccelDegPerSec2 * (p->timeSec - tSec);
}

std::optional<double> peakVelForMoveTime(double distanceDeg, double timeSec,
                                         double maxAccelDegPerSec2) {
    if (!fin(distanceDeg) || !fin(timeSec) || !fin(maxAccelDegPerSec2) || distanceDeg < 0.0 ||
        timeSec <= 0.0 || maxAccelDegPerSec2 <= 0.0)
        return std::nullopt;
    if (distanceDeg == 0.0) return 0.0;
    const double a = maxAccelDegPerSec2;
    const double disc = a * a * timeSec * timeSec - 4.0 * a * distanceDeg;
    if (disc < 0.0) {
        // Tolerate a hair of rounding at the triangular boundary.
        if (disc < -1e-9 * a * a * timeSec * timeSec) return std::nullopt;
        return 0.5 * a * timeSec;
    }
    return 0.5 * (a * timeSec - std::sqrt(disc));
}

std::optional<double> accelForMoveTime(double distanceDeg, double timeSec,
                                       double maxVelDegPerSec) {
    if (!fin(distanceDeg) || !fin(timeSec) || !fin(maxVelDegPerSec) || distanceDeg < 0.0 ||
        timeSec <= 0.0 || maxVelDegPerSec <= 0.0)
        return std::nullopt;
    if (distanceDeg == 0.0) return 0.0;
    const double triangularPeak = 2.0 * distanceDeg / timeSec;
    if (triangularPeak <= maxVelDegPerSec)
        return 4.0 * distanceDeg / (timeSec * timeSec);
    const double slack = maxVelDegPerSec * timeSec - distanceDeg;
    if (slack <= 0.0) return std::nullopt; // would need infinite accel
    return maxVelDegPerSec * maxVelDegPerSec / slack;
}

SyncReport planSyncArrival(const std::vector<MotionFixture>& fixtures,
                           std::optional<double> targetTimeSec) {
    SyncReport report;
    bool anyInvalid = false, anyUnknown = false, anyTooFast = false;
    if (targetTimeSec && (!fin(*targetTimeSec) || *targetTimeSec <= 0.0)) {
        report.issues.push_back({"invalid_target_time", "target time must be > 0"});
        anyInvalid = true;
    }
    std::set<std::string> seen;
    std::optional<double> slowestTime;
    struct Pending {
        std::size_t index;
        double natural;
    };
    std::vector<Pending> known;
    for (const auto& f : fixtures) {
        SyncEntry entry;
        entry.id = f.id;
        bool bad = false;
        if (f.id.empty()) {
            entry.issues.push_back({"empty_id", "fixture with empty id"});
            bad = true;
        } else if (!seen.insert(f.id).second) {
            entry.issues.push_back({"duplicate_id", "duplicate fixture id: " + f.id});
            report.issues.push_back({"duplicate_id", "duplicate fixture id: " + f.id});
            bad = true;
        }
        if (f.distanceDeg && (!fin(*f.distanceDeg) || *f.distanceDeg < 0.0)) {
            entry.issues.push_back({"invalid_distance", f.id + " distance < 0"});
            bad = true;
        }
        if (f.maxVelDegPerSec && (!fin(*f.maxVelDegPerSec) || *f.maxVelDegPerSec <= 0.0)) {
            entry.issues.push_back({"invalid_max_vel", f.id + " max velocity <= 0"});
            bad = true;
        }
        if (f.maxAccelDegPerSec2 &&
            (!fin(*f.maxAccelDegPerSec2) || *f.maxAccelDegPerSec2 <= 0.0)) {
            entry.issues.push_back({"invalid_max_accel", f.id + " max accel <= 0"});
            bad = true;
        }
        if (bad) {
            entry.verdict = SyncVerdict::Invalid;
            anyInvalid = true;
            ++report.invalid;
        } else if (!f.distanceDeg || !f.maxVelDegPerSec || !f.maxAccelDegPerSec2) {
            entry.verdict = SyncVerdict::Unknown;
            entry.issues.push_back({"unknown_motion", f.id + " motion figure missing"});
            anyUnknown = true;
            ++report.unknown;
        } else {
            const auto profile = motionProfile(*f.distanceDeg, *f.maxVelDegPerSec,
                                               *f.maxAccelDegPerSec2);
            entry.naturalTimeSec = profile->timeSec;
            known.push_back({report.entries.size(), profile->timeSec});
            if (!slowestTime || profile->timeSec > *slowestTime) {
                slowestTime = profile->timeSec;
                report.slowestId = f.id;
            }
        }
        report.entries.push_back(std::move(entry));
    }

    if (fixtures.empty()) {
        report.verdict = SyncVerdict::Unknown;
        report.issues.push_back({"empty_group", "no fixtures to synchronise"});
        return report;
    }

    std::optional<double> arrival;
    if (!anyInvalid && !anyUnknown && slowestTime)
        arrival = targetTimeSec ? *targetTimeSec : *slowestTime;
    // A zero-distance group lands at time 0 with no target; with a
    // positive target every peak scales to 0 and they "arrive" then.
    for (const auto& k : known) {
        auto& entry = report.entries[k.index];
        const auto& f = fixtures[k.index];
        if (anyInvalid || anyUnknown) {
            // Natural time is still reported, but no sync claim is made.
            entry.verdict = anyInvalid ? SyncVerdict::Invalid : SyncVerdict::Unknown;
            if (anyInvalid)
                ++report.invalid;
            else
                ++report.unknown;
            continue;
        }
        if (k.natural > *arrival + 1e-12) {
            entry.verdict = SyncVerdict::TooFast;
            entry.issues.push_back(
                {"target_too_fast", f.id + " cannot land by the target time"});
            anyTooFast = true;
            ++report.tooFast;
            continue;
        }
        entry.verdict = SyncVerdict::Ready;
        ++report.ready;
        if (*arrival == 0.0) {
            entry.scaledPeakVelDegPerSec = 0.0;
        } else {
            entry.scaledPeakVelDegPerSec =
                peakVelForMoveTime(*f.distanceDeg, *arrival, *f.maxAccelDegPerSec2);
        }
    }
    if (anyInvalid)
        report.verdict = SyncVerdict::Invalid;
    else if (anyUnknown)
        report.verdict = SyncVerdict::Unknown;
    else if (anyTooFast)
        report.verdict = SyncVerdict::TooFast;
    else
        report.verdict = SyncVerdict::Ready;
    if (!anyInvalid && !anyUnknown) report.arrivalTimeSec = arrival;
    return report;
}

std::optional<double> shortestAngularDeltaDeg(double fromDeg, double toDeg) {
    if (!fin(fromDeg) || !fin(toDeg)) return std::nullopt;
    double d = std::fmod(toDeg - fromDeg, 360.0);
    if (d <= -180.0)
        d += 360.0;
    else if (d > 180.0)
        d -= 360.0;
    return d == 0.0 ? 0.0 : d;
}

std::optional<double> longestAngularDeltaDeg(double fromDeg, double toDeg) {
    const auto shortest = shortestAngularDeltaDeg(fromDeg, toDeg);
    if (!shortest) return std::nullopt;
    if (*shortest == 0.0) return 0.0;
    return *shortest > 0.0 ? *shortest - 360.0 : *shortest + 360.0;
}

std::optional<long long> wholeRevolutions(double totalDeg) {
    if (!fin(totalDeg)) return std::nullopt;
    const double turns = std::trunc(totalDeg / 360.0);
    if (turns > 9.0e18 || turns < -9.0e18) return std::nullopt;
    return static_cast<long long>(turns);
}

std::optional<double> revolutionRemainderDeg(double totalDeg) {
    if (!fin(totalDeg)) return std::nullopt;
    const double r = std::fmod(totalDeg, 360.0);
    return r == 0.0 ? 0.0 : r;
}

std::optional<double> cableWrapTurnsAfter(double currentTurns, double deltaDeg) {
    if (!fin(currentTurns) || !fin(deltaDeg)) return std::nullopt;
    return currentTurns + deltaDeg / 360.0;
}

std::optional<bool> cableWrapWithinLimit(double turns, double maxTurns) {
    if (!fin(turns) || !fin(maxTurns) || maxTurns < 0.0) return std::nullopt;
    return std::abs(turns) <= maxTurns;
}

std::optional<double> settlingResidualDeg(double initialDeg, double tauSec, double tSec) {
    if (!fin(initialDeg) || !fin(tauSec) || !fin(tSec) || initialDeg < 0.0 || tauSec <= 0.0 ||
        tSec < 0.0)
        return std::nullopt;
    return initialDeg * std::exp(-tSec / tauSec);
}

std::optional<double> settlingTimeSec(double initialDeg, double tauSec, double thresholdDeg) {
    if (!fin(initialDeg) || !fin(tauSec) || !fin(thresholdDeg) || initialDeg < 0.0 ||
        tauSec <= 0.0 || thresholdDeg <= 0.0)
        return std::nullopt;
    if (thresholdDeg >= initialDeg) return 0.0;
    return tauSec * std::log(initialDeg / thresholdDeg);
}

} // namespace lumen::fix15

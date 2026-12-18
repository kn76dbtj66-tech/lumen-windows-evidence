// LUMEN fixture depth-13: colour/gobo wheel motion planning. See wheel.hpp.
#include "lumen/fix13/wheel.hpp"

#include <cmath>
#include <limits>
#include <set>

namespace lumen::fix13 {
namespace {
bool fin(double v) { return std::isfinite(v); }
bool specOk(const WheelSpec& s) {
    return s.slotCount >= 1 && fin(s.offsetDeg) &&
           (!s.apertureDeg || (fin(*s.apertureDeg) && *s.apertureDeg > 0.0));
}
} // namespace

double normalizeDeg360(double deg) {
    if (!fin(deg)) return deg;
    double n = std::fmod(deg, 360.0);
    if (n < 0.0) n += 360.0;
    return n == 360.0 ? 0.0 : n;
}
double shortestRotationDeg(double fromDeg, double toDeg) {
    if (!fin(fromDeg) || !fin(toDeg)) return std::numeric_limits<double>::quiet_NaN();
    double d = normalizeDeg360(toDeg - fromDeg); // [0,360)
    if (d > 180.0) d -= 360.0;                   // (-180,180]
    return d;
}

std::vector<WheelIssue> validateWheel(const WheelSpec& spec) {
    std::vector<WheelIssue> issues;
    if (spec.slotCount < 1)
        issues.push_back({"invalid_slot_count", "slot count must be >= 1"});
    if (!fin(spec.offsetDeg))
        issues.push_back({"invalid_offset", "slot 0 offset must be finite"});
    if (spec.apertureDeg && (!fin(*spec.apertureDeg) || *spec.apertureDeg <= 0.0))
        issues.push_back({"invalid_aperture", "aperture must be > 0 deg"});
    return issues;
}
std::optional<double> slotPitchDeg(const WheelSpec& spec) {
    if (!specOk(spec)) return std::nullopt;
    return 360.0 / spec.slotCount;
}
std::optional<double> slotAngleDeg(const WheelSpec& spec, int index) {
    auto pitch = slotPitchDeg(spec);
    if (!pitch || index < 0 || index >= spec.slotCount) return std::nullopt;
    return normalizeDeg360(spec.offsetDeg + index * *pitch);
}
std::optional<double> aperturePitchFraction(const WheelSpec& spec) {
    auto pitch = slotPitchDeg(spec);
    if (!pitch || !spec.apertureDeg) return std::nullopt;
    return *spec.apertureDeg / *pitch;
}
std::optional<NearestSlot> nearestSlot(const WheelSpec& spec, double angleDeg) {
    if (!specOk(spec) || !fin(angleDeg)) return std::nullopt;
    std::optional<NearestSlot> best;
    for (int i = 0; i < spec.slotCount; ++i) {
        const double slot = *slotAngleDeg(spec, i);
        const double residual = shortestRotationDeg(angleDeg, slot);
        if (!best || std::abs(residual) < std::abs(best->residualDeg) - 1e-12)
            best = NearestSlot{i, slot, residual};
    }
    return best;
}
std::optional<bool> isIndexed(const WheelSpec& spec, double angleDeg, double toleranceDeg) {
    if (!fin(toleranceDeg) || toleranceDeg < 0.0) return std::nullopt;
    auto near = nearestSlot(spec, angleDeg);
    if (!near) return std::nullopt;
    return std::abs(near->residualDeg) <= toleranceDeg;
}
std::optional<double> splitAngleDeg(const WheelSpec& spec, int index, double fraction) {
    auto slot = slotAngleDeg(spec, index);
    auto pitch = slotPitchDeg(spec);
    if (!slot || !pitch || !fin(fraction) || fraction < 0.0 || fraction > 1.0)
        return std::nullopt;
    return normalizeDeg360(*slot + fraction * *pitch);
}
std::optional<double> indexErrorDeg(double commandedDeg, double measuredDeg) {
    if (!fin(commandedDeg) || !fin(measuredDeg)) return std::nullopt;
    return shortestRotationDeg(commandedDeg, measuredDeg);
}

WheelDirection shortestDirection(double fromDeg, double toDeg) {
    const double d = shortestRotationDeg(fromDeg, toDeg);
    if (!fin(d) || std::abs(d) < 1e-9) return WheelDirection::None;
    return d > 0.0 ? WheelDirection::Clockwise : WheelDirection::CounterClockwise;
}
std::optional<double> indexTimeSeconds(double fromDeg, double toDeg, double slewDegPerSec) {
    if (!fin(fromDeg) || !fin(toDeg) || !fin(slewDegPerSec) || slewDegPerSec <= 0.0)
        return std::nullopt;
    return std::abs(shortestRotationDeg(fromDeg, toDeg)) / slewDegPerSec;
}
std::optional<TrapezoidMove> trapezoidMove(double fromDeg, double toDeg, double slewDegPerSec,
                                           double accelDegPerSec2) {
    if (!fin(fromDeg) || !fin(toDeg) || !fin(slewDegPerSec) || !fin(accelDegPerSec2) ||
        slewDegPerSec <= 0.0 || accelDegPerSec2 <= 0.0)
        return std::nullopt;
    TrapezoidMove move;
    move.distanceDeg = std::abs(shortestRotationDeg(fromDeg, toDeg));
    if (move.distanceDeg < 1e-12) return move; // already there: zero move
    // Distance to accelerate to slew and back: v^2/a.
    const double rampDistance = slewDegPerSec * slewDegPerSec / accelDegPerSec2;
    if (move.distanceDeg >= rampDistance) {
        move.peakDegPerSec = slewDegPerSec;
        move.accelSeconds = slewDegPerSec / accelDegPerSec2;
        move.cruiseSeconds = (move.distanceDeg - rampDistance) / slewDegPerSec;
    } else {
        move.peakDegPerSec = std::sqrt(move.distanceDeg * accelDegPerSec2);
        move.accelSeconds = move.peakDegPerSec / accelDegPerSec2;
        move.cruiseSeconds = 0.0;
    }
    move.totalSeconds = 2.0 * move.accelSeconds + move.cruiseSeconds;
    return move;
}

std::optional<double> rpmToDegPerSec(double rpm) {
    if (!fin(rpm)) return std::nullopt;
    return rpm * 360.0 / 60.0;
}
std::optional<double> degPerSecToRpm(double degPerSec) {
    if (!fin(degPerSec)) return std::nullopt;
    return degPerSec * 60.0 / 360.0;
}
std::optional<double> slotPassHz(const WheelSpec& spec, double rpm) {
    if (!specOk(spec) || !fin(rpm)) return std::nullopt;
    return std::abs(rpm) / 60.0 * spec.slotCount;
}
std::optional<double> apertureDwellSeconds(const WheelSpec& spec, double rpm) {
    if (!specOk(spec) || !spec.apertureDeg || !fin(rpm) || rpm == 0.0) return std::nullopt;
    return *spec.apertureDeg / std::abs(*rpmToDegPerSec(rpm));
}
std::optional<double> rpmForSlotPassHz(const WheelSpec& spec, double hz) {
    if (!specOk(spec) || !fin(hz) || hz < 0.0) return std::nullopt;
    return hz * 60.0 / spec.slotCount;
}

WheelReport planWheelMoves(const std::vector<WheelRequest>& requests) {
    WheelReport report;
    std::set<std::string> seen;
    for (const auto& req : requests) {
        WheelPlanEntry entry;
        entry.id = req.id;
        bool invalid = false;
        if (req.id.empty()) {
            entry.issues.push_back({"empty_id", "wheel request with empty id"});
            invalid = true;
        } else if (!seen.insert(req.id).second) {
            report.issues.push_back({"duplicate_id", "duplicate wheel id: " + req.id});
        }
        for (auto& issue : validateWheel(req.spec)) {
            entry.issues.push_back(issue);
            invalid = true;
        }
        auto target = slotAngleDeg(req.spec, req.targetSlot);
        if (!target && specOk(req.spec)) {
            entry.issues.push_back({"invalid_slot", req.id + ": target slot out of range"});
            invalid = true;
        }
        entry.targetAngleDeg = target;
        if (req.currentAngleDeg && !fin(*req.currentAngleDeg)) {
            entry.issues.push_back({"invalid_current_angle", req.id + ": current angle"});
            invalid = true;
        }
        if (req.slewDegPerSec && (!fin(*req.slewDegPerSec) || *req.slewDegPerSec <= 0.0)) {
            entry.issues.push_back({"invalid_slew", req.id + ": slew must be > 0 deg/s"});
            invalid = true;
        }
        if (req.accelDegPerSec2 &&
            (!fin(*req.accelDegPerSec2) || *req.accelDegPerSec2 <= 0.0)) {
            entry.issues.push_back({"invalid_accel", req.id + ": accel must be > 0 deg/s2"});
            invalid = true;
        }
        if (invalid) {
            entry.verdict = WheelVerdict::Invalid;
            ++report.invalid;
            report.entries.push_back(std::move(entry));
            continue;
        }
        if (!req.currentAngleDeg || !req.slewDegPerSec) {
            entry.verdict = WheelVerdict::Unknown;
            entry.issues.push_back(
                {"unknown_move", req.id + ": current angle or slew unknown, move not judged"});
            ++report.unknown;
            report.entries.push_back(std::move(entry));
            continue;
        }
        entry.rotationDeg = shortestRotationDeg(*req.currentAngleDeg, *target);
        if (req.accelDegPerSec2) {
            auto move = trapezoidMove(*req.currentAngleDeg, *target, *req.slewDegPerSec,
                                      *req.accelDegPerSec2);
            if (move) entry.moveSeconds = move->totalSeconds;
        } else {
            entry.moveSeconds =
                indexTimeSeconds(*req.currentAngleDeg, *target, *req.slewDegPerSec);
        }
        entry.verdict = WheelVerdict::Ready;
        ++report.ready;
        if (entry.moveSeconds &&
            (!report.slowestSeconds || *entry.moveSeconds > *report.slowestSeconds)) {
            report.slowestSeconds = entry.moveSeconds;
            report.slowestId = req.id;
        }
        report.entries.push_back(std::move(entry));
    }
    return report;
}

} // namespace lumen::fix13

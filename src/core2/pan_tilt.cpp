#include "lumen/core2/pan_tilt.hpp"

#include <algorithm>
#include <cmath>

#include "lumen/core/json.hpp"
#include "lumen/core2/scaling.hpp"

namespace lumen::core2::pantilt {
namespace {
bool finite(double v) { return std::isfinite(v); }
double clamp(double v, double lo, double hi) {
    if (std::isnan(v)) return lo;
    return std::max(lo, std::min(hi, v));
}
void validateAxis(const AxisCalibration& a, const char* name,
                  std::vector<std::string>& errs) {
    const std::string n = name;
    if (!finite(a.rangeDeg) || a.rangeDeg <= 0) errs.push_back(n + ".rangeDeg must be > 0");
    if (!finite(a.limitMinDeg) || !finite(a.limitMaxDeg) ||
        a.limitMinDeg < 0 || a.limitMaxDeg > a.rangeDeg ||
        a.limitMinDeg >= a.limitMaxDeg)
        errs.push_back(n + " limits must satisfy 0 <= min < max <= range");
    if (!finite(a.homeDeg) || a.homeDeg < 0 || a.homeDeg > a.rangeDeg)
        errs.push_back(n + ".homeDeg outside range");
    if (!finite(a.offsetDeg) || a.limitMinDeg + a.offsetDeg < 0 ||
        a.limitMaxDeg + a.offsetDeg > a.rangeDeg)
        errs.push_back(n + ".offsetDeg pushes calibrated window outside range");
}
double axisForward(const AxisCalibration& a, double u) {
    if (a.invert) u = 1.0 - u;
    return a.limitMinDeg + u * (a.limitMaxDeg - a.limitMinDeg) + a.offsetDeg;
}
double axisInverse(const AxisCalibration& a, double deg) {
    double u = (deg - a.offsetDeg - a.limitMinDeg) /
               (a.limitMaxDeg - a.limitMinDeg);
    if (a.invert) u = 1.0 - u;
    return clamp(u, 0.0, 1.0);
}
using lumen::core::json::Value;
Value axisJson(const AxisCalibration& a) {
    return Value(Value::Object{{"rangeDeg", a.rangeDeg},
        {"limitMinDeg", a.limitMinDeg}, {"limitMaxDeg", a.limitMaxDeg},
        {"invert", a.invert}, {"homeDeg", a.homeDeg},
        {"offsetDeg", a.offsetDeg}});
}
bool axisFromJson(const Value* v, AxisCalibration& a) {
    if (!v || !v->isObject()) return false;
    auto num = [&](const char* k, double& out) {
        const Value* f = v->find(k);
        if (!f || !f->isNumber()) return false;
        out = f->asNumber(); return true;
    };
    const Value* inv = v->find("invert");
    if (!inv || !inv->isBool()) return false;
    a.invert = inv->asBool();
    return num("rangeDeg", a.rangeDeg) && num("limitMinDeg", a.limitMinDeg) &&
           num("limitMaxDeg", a.limitMaxDeg) && num("homeDeg", a.homeDeg) &&
           num("offsetDeg", a.offsetDeg);
}
} // namespace

std::vector<std::string> Calibration::validate() const {
    std::vector<std::string> errs;
    validateAxis(pan, "pan", errs);
    validateAxis(tilt, "tilt", errs);
    return errs;
}

Position Calibration::apply(Position logical) const {
    double u = clamp(std::isnan(logical.panDeg) ? pan.homeDeg : logical.panDeg,
                     0.0, pan.rangeDeg) / pan.rangeDeg;
    double v = clamp(std::isnan(logical.tiltDeg) ? tilt.homeDeg : logical.tiltDeg,
                     0.0, tilt.rangeDeg) / tilt.rangeDeg;
    if (swap) std::swap(u, v);
    return {axisForward(pan, u), axisForward(tilt, v)};
}

Position Calibration::inverse(Position output) const {
    double u = axisInverse(pan, clamp(output.panDeg, 0.0, pan.rangeDeg));
    double v = axisInverse(tilt, clamp(output.tiltDeg, 0.0, tilt.rangeDeg));
    if (swap) std::swap(u, v);
    return {u * pan.rangeDeg, v * tilt.rangeDeg};
}

Position Calibration::padToLogical(PadPoint p) const {
    return {clamp(p.x, 0.0, 1.0) * pan.rangeDeg,
            (1.0 - clamp(p.y, 0.0, 1.0)) * tilt.rangeDeg};
}
PadPoint Calibration::logicalToPad(Position logical) const {
    return {clamp(logical.panDeg, 0.0, pan.rangeDeg) / pan.rangeDeg,
            1.0 - clamp(logical.tiltDeg, 0.0, tilt.rangeDeg) / tilt.rangeDeg};
}

Dmx16Pair Calibration::toDmx16(Position logical) const {
    const Position out = apply(logical);
    return {static_cast<std::uint16_t>(scaling::normalizedToDmx(
                out.panDeg / pan.rangeDeg, 16)),
            static_cast<std::uint16_t>(scaling::normalizedToDmx(
                out.tiltDeg / tilt.rangeDeg, 16))};
}
Position Calibration::fromDmx16(Dmx16Pair d) const {
    return inverse({scaling::dmxToNormalized(d.pan, 16) * pan.rangeDeg,
                    scaling::dmxToNormalized(d.tilt, 16) * tilt.rangeDeg});
}

std::string Calibration::toJson() const {
    return Value(Value::Object{{"format", "lumen-pantilt-calibration/1"},
        {"pan", axisJson(pan)}, {"tilt", axisJson(tilt)},
        {"swap", swap}}).dump();
}

std::optional<Calibration> Calibration::fromJson(const std::string& text) {
    const auto parsed = lumen::core::json::parse(text);
    if (!parsed.ok || !parsed.value.isObject()) return std::nullopt;
    const Value* fmt = parsed.value.find("format");
    const Value* sw = parsed.value.find("swap");
    if (!fmt || !fmt->isString() ||
        fmt->asString() != "lumen-pantilt-calibration/1" ||
        !sw || !sw->isBool()) return std::nullopt;
    Calibration c;
    c.swap = sw->asBool();
    if (!axisFromJson(parsed.value.find("pan"), c.pan) ||
        !axisFromJson(parsed.value.find("tilt"), c.tilt) || !c.valid())
        return std::nullopt;
    return c;
}

CalibrationHistory::CalibrationHistory(Calibration initial, std::size_t capacity)
    : current_(initial), capacity_(std::max<std::size_t>(capacity, 1)) {}

bool CalibrationHistory::set(Calibration next) {
    if (!next.valid() || next == current_) return false;
    undo_.push_back(current_);
    if (undo_.size() > capacity_) undo_.erase(undo_.begin());
    redo_.clear();
    current_ = next;
    return true;
}
bool CalibrationHistory::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(current_); current_ = undo_.back(); undo_.pop_back();
    return true;
}
bool CalibrationHistory::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(current_); current_ = redo_.back(); redo_.pop_back();
    return true;
}

} // namespace lumen::core2::pantilt

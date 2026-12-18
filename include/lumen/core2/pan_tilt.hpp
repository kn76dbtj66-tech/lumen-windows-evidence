#pragma once
// Pan/tilt calibration (S09.03): per-axis travel limits, invert, home and
// offset, pan<->tilt swap, XY-pad mapping and 16-bit DMX encoding.
// Logical programmer degrees -> calibrated output degrees, exactly
// reversible for every valid calibration. Pure logic, demo/virtual only.
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::core2::pantilt {

struct AxisCalibration {
    double rangeDeg = 540.0;   // physical travel of the axis
    double limitMinDeg = 0.0;  // calibrated window inside [0, rangeDeg]
    double limitMaxDeg = 540.0;
    bool invert = false;
    double homeDeg = 270.0;    // logical home position
    double offsetDeg = 0.0;    // added after limits; window+offset in range
    bool operator==(const AxisCalibration&) const = default;
};

struct Position { double panDeg = 270.0; double tiltDeg = 135.0;
    bool operator==(const Position&) const = default; };
struct PadPoint { double x = 0.5; double y = 0.5; }; // y down (screen)
struct Dmx16Pair { std::uint16_t pan = 0; std::uint16_t tilt = 0; };

struct Calibration {
    AxisCalibration pan{};                                  // 540 deg
    AxisCalibration tilt{270.0, 0.0, 270.0, false, 135.0, 0.0};
    bool swap = false; // logical pan drives tilt axis and vice versa
    bool operator==(const Calibration&) const = default;

    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] bool valid() const { return validate().empty(); }
    // Logical -> output: normalize, optional swap, invert, squeeze into
    // [limitMin,limitMax], add offset. Inputs clamp; NaN -> home.
    [[nodiscard]] Position apply(Position logical) const;
    [[nodiscard]] Position inverse(Position output) const; // exact reverse
    [[nodiscard]] Position homeLogical() const { return {pan.homeDeg, tilt.homeDeg}; }
    [[nodiscard]] Position homeOutput() const { return apply(homeLogical()); }
    // XY pad: x left->right = pan, y top->bottom = tilt high->low.
    [[nodiscard]] Position padToLogical(PadPoint p) const;
    [[nodiscard]] PadPoint logicalToPad(Position logical) const;
    [[nodiscard]] Position padToOutput(PadPoint p) const { return apply(padToLogical(p)); }
    [[nodiscard]] Dmx16Pair toDmx16(Position logical) const;
    [[nodiscard]] Position fromDmx16(Dmx16Pair d) const; // inverse of toDmx16
    [[nodiscard]] std::string toJson() const;
    // Strict, atomic: wrong format/missing/invalid fields -> nullopt.
    static std::optional<Calibration> fromJson(const std::string& text);
};

// Bounded undo/redo over calibration edits (no-op edits not recorded).
class CalibrationHistory {
public:
    explicit CalibrationHistory(Calibration initial = {}, std::size_t capacity = 64);
    [[nodiscard]] const Calibration& current() const { return current_; }
    bool set(Calibration next); // false: invalid or unchanged
    bool undo(); bool redo();
    [[nodiscard]] bool canUndo() const { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const { return !redo_.empty(); }
private:
    Calibration current_; std::vector<Calibration> undo_, redo_;
    std::size_t capacity_;
};

} // namespace lumen::core2::pantilt

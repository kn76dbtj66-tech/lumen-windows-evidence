#include "lumen/camview/camview.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <numbers>
#include <string>
#include <system_error>
#include <vector>

namespace lumen::camview {
namespace {

constexpr double kEpsilon = 1.0e-9;
constexpr double kMaxCoordinate = 1.0e9;
constexpr double kMinDistance = 0.05;
constexpr double kMaxDistance = 1.0e9;

double dot(Vec3 a, Vec3 b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Vec3 cross(Vec3 a, Vec3 b) noexcept {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

double length(Vec3 value) noexcept {
    return std::sqrt(dot(value, value));
}

bool finite_vec(Vec3 value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) &&
           std::isfinite(value.z) &&
           std::abs(value.x) <= kMaxCoordinate &&
           std::abs(value.y) <= kMaxCoordinate &&
           std::abs(value.z) <= kMaxCoordinate;
}

Vec3 normalized_or(Vec3 value, Vec3 fallback) noexcept {
    const double magnitude = length(value);
    if (!std::isfinite(magnitude) || magnitude <= kEpsilon) {
        return fallback;
    }
    return value / magnitude;
}

Vec3 stable_up(Vec3 position, Vec3 target, Vec3 candidate) noexcept {
    const Vec3 forward = normalized_or(target - position, {0.0, 0.0, -1.0});
    Vec3 projected = candidate - forward * dot(candidate, forward);
    if (length(projected) <= kEpsilon) {
        const Vec3 axis = std::abs(forward.y) < 0.9
            ? Vec3{0.0, 1.0, 0.0}
            : Vec3{0.0, 0.0, 1.0};
        projected = axis - forward * dot(axis, forward);
    }
    return normalized_or(projected, {0.0, 1.0, 0.0});
}

bool valid_mode(Mode mode) noexcept {
    return mode == Mode::Fly || mode == Mode::Walk;
}

int mode_value(Mode mode) noexcept {
    return mode == Mode::Walk ? 1 : 0;
}

bool parse_mode(std::string_view text, Mode& mode) noexcept {
    int value = -1;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() ||
        (value != 0 && value != 1)) {
        return false;
    }
    mode = value == 0 ? Mode::Fly : Mode::Walk;
    return true;
}

bool parse_int(std::string_view text, int& value) noexcept {
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

bool parse_double(std::string_view text, double& value) noexcept {
    const auto result = std::from_chars(
        text.data(), text.data() + text.size(), value, std::chars_format::general);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size() &&
           std::isfinite(value);
}

void append_double(std::string& output, double value) {
    std::array<char, 64> buffer{};
    const auto result = std::to_chars(
        buffer.data(), buffer.data() + buffer.size(), value,
        std::chars_format::general, std::numeric_limits<double>::max_digits10);
    if (result.ec == std::errc{}) {
        output.append(buffer.data(), result.ptr);
    }
}

void append_field(std::string& output, double value) {
    output.push_back(',');
    append_double(output, value);
}

std::array<double, 10> state_values(const CameraState& state) noexcept {
    return {
        state.position.x, state.position.y, state.position.z,
        state.target.x, state.target.y, state.target.z,
        state.up.x, state.up.y, state.up.z,
        state.fov
    };
}

void append_state_fields(std::string& output, const CameraState& state) {
    for (const double value : state_values(state)) {
        append_field(output, value);
    }
}

std::vector<std::string_view> split(std::string_view text, char separator) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (true) {
        const std::size_t end = text.find(separator, start);
        if (end == std::string_view::npos) {
            fields.push_back(text.substr(start));
            break;
        }
        fields.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    return fields;
}

bool parse_state_fields(const std::vector<std::string_view>& fields,
                        std::size_t offset, CameraState& state) noexcept {
    if (fields.size() < offset + 10) { // coordinator fix: transition line carries two states
        return false;
    }

    std::array<double, 10> values{};
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (!parse_double(fields[offset + i], values[i])) {
            return false;
        }
    }

    state = {
        {values[0], values[1], values[2]},
        {values[3], values[4], values[5]},
        {values[6], values[7], values[8]},
        values[9]
    };
    return is_valid_state(state);
}

CameraState interpolate(const CameraState& from, const CameraState& to,
                        double amount) noexcept {
    const auto mix = [amount](double a, double b) noexcept {
        return a + (b - a) * amount;
    };
    const auto mix_vec = [&mix](Vec3 a, Vec3 b) noexcept {
        return Vec3{mix(a.x, b.x), mix(a.y, b.y), mix(a.z, b.z)};
    };

    CameraState result{
        mix_vec(from.position, to.position),
        mix_vec(from.target, to.target),
        mix_vec(from.up, to.up),
        mix(from.fov, to.fov)
    };

    if (length(result.position - result.target) <= kEpsilon) {
        const Vec3 offset = normalized_or(
            from.position - from.target, {0.0, 0.0, 1.0});
        result.position = result.target + offset * kMinDistance;
    }
    result.up = stable_up(result.position, result.target, result.up);
    return result;
}

} // namespace

bool is_valid_state(const CameraState& state) noexcept {
    if (!finite_vec(state.position) || !finite_vec(state.target) ||
        !finite_vec(state.up) || !std::isfinite(state.fov) ||
        state.fov < 1.0 || state.fov > 179.0) {
        return false;
    }

    const Vec3 direction = state.target - state.position;
    const double direction_length = length(direction);
    const double up_length = length(state.up);
    if (!std::isfinite(direction_length) || !std::isfinite(up_length) ||
        direction_length <= kEpsilon || up_length <= kEpsilon) {
        return false;
    }

    return length(cross(direction, state.up)) >
           kEpsilon * direction_length * up_length;
}

std::optional<CameraState> make_preset(Preset preset, double distance) noexcept {
    if (!std::isfinite(distance) || distance <= 0.0) {
        return std::nullopt;
    }
    distance = std::clamp(distance, 0.1, 1000.0);

    switch (preset) {
    case Preset::Front:
        return CameraState{
            {0.0, 0.0, distance}, {0.0, 0.0, 0.0},
            {0.0, 1.0, 0.0}, 60.0
        };
    case Preset::Top:
        return CameraState{
            {0.0, distance, 0.0}, {0.0, 0.0, 0.0},
            {0.0, 0.0, -1.0}, 60.0
        };
    case Preset::Iso:
        return CameraState{
            {distance * 0.75, distance * 0.75, distance * 0.75},
            {0.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, 60.0
        };
    case Preset::Audience:
        return CameraState{
            {0.0, 1.6, distance}, {0.0, 1.0, 0.0},
            {0.0, 1.0, 0.0}, 60.0
        };
    }
    return std::nullopt;
}

std::string encode(const CameraState& state) {
    if (!is_valid_state(state)) {
        return {};
    }

    std::string output;
    const auto values = state_values(state);
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i != 0) {
            output.push_back(',');
        }
        append_double(output, values[i]);
    }
    return output;
}

std::optional<CameraState> decode_state(std::string_view data) {
    const auto fields = split(data, ',');
    CameraState state;
    if (!parse_state_fields(fields, 0, state)) {
        return std::nullopt;
    }
    return state;
}

CameraState TransitionPlan::sample(double elapsed_seconds) const noexcept {
    if (!std::isfinite(elapsed_seconds)) {
        return from;
    }
    if (!std::isfinite(duration_seconds) || duration_seconds <= 0.0 ||
        elapsed_seconds >= duration_seconds) {
        return to;
    }
    if (elapsed_seconds <= 0.0) {
        return from;
    }

    const double progress = std::clamp(elapsed_seconds / duration_seconds, 0.0, 1.0);
    const double eased = progress * progress * (3.0 - 2.0 * progress);
    return interpolate(from, to, eased);
}

const CameraState& CameraView::state() const noexcept {
    return state_;
}

Mode CameraView::mode() const noexcept {
    return mode_;
}

double CameraView::floor_height() const noexcept {
    return floor_height_;
}

const std::array<PresetSlot, 4>& CameraView::slots() const noexcept {
    return slots_;
}

bool CameraView::clamp_to_floor(CameraState& state) const noexcept {
    if (mode_ != Mode::Walk || state.position.y >= floor_height_) {
        return true;
    }

    const double correction = floor_height_ - state.position.y;
    state.position.y = floor_height_;
    state.target.y += correction;
    return is_valid_state(state);
}

bool CameraView::set_state(const CameraState& state) noexcept {
    if (!is_valid_state(state)) {
        return false;
    }
    CameraState adjusted = state;
    if (!clamp_to_floor(adjusted) || !is_valid_state(adjusted)) {
        return false;
    }
    state_ = adjusted;
    cancel_transition();
    return true;
}

bool CameraView::set_mode(Mode mode) noexcept {
    if (!valid_mode(mode)) {
        return false;
    }

    const Mode previous = mode_;
    mode_ = mode;
    CameraState adjusted = state_;
    if (!clamp_to_floor(adjusted) || !is_valid_state(adjusted)) {
        mode_ = previous;
        return false;
    }
    state_ = adjusted;
    cancel_transition();
    return true;
}

bool CameraView::set_floor_height(double height) noexcept {
    if (!std::isfinite(height) || std::abs(height) > kMaxCoordinate) {
        return false;
    }

    const double previous = floor_height_;
    floor_height_ = height;
    CameraState adjusted = state_;
    if (!clamp_to_floor(adjusted) || !is_valid_state(adjusted)) {
        floor_height_ = previous;
        return false;
    }
    state_ = adjusted;
    cancel_transition();
    return true;
}

void CameraView::orbit(double yaw_radians, double pitch_radians) noexcept {
    if (!std::isfinite(yaw_radians) || !std::isfinite(pitch_radians)) {
        return;
    }

    const Vec3 offset = state_.position - state_.target;
    const double radius = length(offset);
    if (!std::isfinite(radius) || radius <= kEpsilon) {
        return;
    }

    double yaw = std::atan2(offset.x, offset.z);
    double pitch = std::asin(std::clamp(offset.y / radius, -1.0, 1.0));
    yaw = std::remainder(yaw + yaw_radians, 2.0 * std::numbers::pi);
    pitch = std::clamp(
        pitch + pitch_radians,
        -std::numbers::pi / 2.0 + 1.0e-4,
        std::numbers::pi / 2.0 - 1.0e-4);

    const double horizontal = radius * std::cos(pitch);
    CameraState adjusted = state_;
    adjusted.position = state_.target + Vec3{
        horizontal * std::sin(yaw),
        radius * std::sin(pitch),
        horizontal * std::cos(yaw)
    };
    adjusted.up = {0.0, 1.0, 0.0};
    (void)set_state(adjusted);
}

void CameraView::pan(double horizontal, double vertical) noexcept {
    if (!std::isfinite(horizontal) || !std::isfinite(vertical)) {
        return;
    }

    const Vec3 forward = normalized_or(
        state_.target - state_.position, {0.0, 0.0, -1.0});
    Vec3 right_axis = cross(forward, state_.up);
    if (length(right_axis) <= kEpsilon) {
        right_axis = cross(forward, {0.0, 1.0, 0.0});
    }
    right_axis = normalized_or(right_axis, {1.0, 0.0, 0.0});
    const Vec3 up_axis = normalized_or(cross(right_axis, forward), state_.up);
    const Vec3 shift = right_axis * horizontal + up_axis * vertical;

    CameraState adjusted = state_;
    adjusted.position = adjusted.position + shift;
    adjusted.target = adjusted.target + shift;
    (void)set_state(adjusted);
}

void CameraView::zoom(double factor) noexcept {
    if (!std::isfinite(factor) || factor <= 0.0) {
        return;
    }

    const Vec3 offset = state_.position - state_.target;
    const double radius = length(offset);
    if (!std::isfinite(radius) || radius <= kEpsilon) {
        return;
    }

    const double scaled = std::clamp(radius * factor, kMinDistance, kMaxDistance);
    CameraState adjusted = state_;
    adjusted.position = state_.target + offset * (scaled / radius);
    (void)set_state(adjusted);
}

void CameraView::move(Vec3 world_delta) noexcept {
    if (!finite_vec(world_delta)) {
        return;
    }
    if (mode_ == Mode::Walk) {
        world_delta.y = 0.0;
    }

    CameraState adjusted = state_;
    adjusted.position = adjusted.position + world_delta;
    adjusted.target = adjusted.target + world_delta;
    (void)set_state(adjusted);
}

void CameraView::move_local(double forward_amount, double right_amount,
                            double up_amount) noexcept {
    if (!std::isfinite(forward_amount) || !std::isfinite(right_amount) ||
        !std::isfinite(up_amount)) {
        return;
    }

    Vec3 forward = normalized_or(
        state_.target - state_.position, {0.0, 0.0, -1.0});
    if (mode_ == Mode::Walk) {
        forward.y = 0.0;
        forward = normalized_or(forward, {0.0, 0.0, -1.0});
    }

    Vec3 right_axis = normalized_or(
        cross(forward, state_.up), {1.0, 0.0, 0.0});
    if (mode_ == Mode::Walk) {
        right_axis.y = 0.0;
        right_axis = normalized_or(right_axis, {1.0, 0.0, 0.0});
        up_amount = 0.0;
    }

    const Vec3 delta = forward * forward_amount +
                       right_axis * right_amount +
                       Vec3{0.0, up_amount, 0.0};
    move(delta);
}

bool CameraView::save_slot(std::size_t slot) noexcept {
    if (slot >= slots_.size()) {
        return false;
    }
    slots_[slot] = {state_, mode_, true};
    return true;
}

bool CameraView::recall_slot(std::size_t slot,
                             double transition_seconds) noexcept {
    if (slot >= slots_.size() || !slots_[slot].valid ||
        !std::isfinite(transition_seconds) || transition_seconds < 0.0) {
        return false;
    }

    const PresetSlot saved = slots_[slot];
    if (!set_mode(saved.mode)) {
        return false;
    }
    return start_transition(saved.state, transition_seconds);
}

bool CameraView::apply_preset(Preset preset, double distance,
                              double transition_seconds) noexcept {
    const auto target = make_preset(preset, distance);
    if (!target) {
        return false;
    }
    return start_transition(*target, transition_seconds);
}

std::optional<TransitionPlan> CameraView::plan_transition(
    const CameraState& target, double duration_seconds) const noexcept {
    if (!is_valid_state(target) || !std::isfinite(duration_seconds) ||
        duration_seconds < 0.0) {
        return std::nullopt;
    }
    return TransitionPlan{state_, target, duration_seconds};
}

bool CameraView::start_transition(const CameraState& target,
                                  double duration_seconds) noexcept {
    const auto plan = plan_transition(target, duration_seconds);
    if (!plan) {
        return false;
    }

    cancel_transition();
    if (duration_seconds == 0.0) {
        return set_state(target);
    }
    transition_ = *plan;
    transition_elapsed_ = 0.0;
    return true;
}

void CameraView::advance_transition(double elapsed_seconds) noexcept {
    if (!transition_ || !std::isfinite(elapsed_seconds) ||
        elapsed_seconds <= 0.0) {
        return;
    }

    const double remaining = transition_->duration_seconds - transition_elapsed_;
    if (elapsed_seconds >= remaining) {
        CameraState final_state = transition_->to;
        if (clamp_to_floor(final_state) && is_valid_state(final_state)) {
            state_ = final_state;
        }
        cancel_transition();
        return;
    }

    transition_elapsed_ += elapsed_seconds;
    CameraState next = transition_->sample(transition_elapsed_);
    if (clamp_to_floor(next) && is_valid_state(next)) {
        state_ = next;
    }
}

void CameraView::cancel_transition() noexcept {
    transition_.reset();
    transition_elapsed_ = 0.0;
}

bool CameraView::transition_active() const noexcept {
    return transition_.has_value();
}

double CameraView::transition_elapsed() const noexcept {
    return transition_elapsed_;
}

const std::optional<TransitionPlan>& CameraView::active_transition() const noexcept {
    return transition_;
}

std::string CameraView::encode() const {
    std::string output = "LCV1\nS";
    append_state_fields(output, state_);
    output += "\nM,";
    output += mode_value(mode_) == 0 ? "0," : "1,";
    append_double(output, floor_height_);

    for (std::size_t i = 0; i < slots_.size(); ++i) {
        const PresetSlot& slot = slots_[i];
        output += "\nL,";
        output += std::to_string(i); // coordinator fix: int index, not double
        output += slot.valid ? ",1," : ",0,";
        output += mode_value(slot.mode) == 0 ? "0" : "1";
        append_state_fields(output, slot.state);
    }

    const CameraState& from = transition_ ? transition_->from : state_;
    const CameraState& to = transition_ ? transition_->to : state_;
    output += "\nT,";
    output += transition_ ? "1," : "0,";
    append_double(output, transition_ ? transition_elapsed_ : 0.0);
    output.push_back(',');
    append_double(output, transition_ ? transition_->duration_seconds : 0.0);
    append_state_fields(output, from);
    append_state_fields(output, to);
    output.push_back('\n');
    return output;
}

bool CameraView::decode(std::string_view data, CameraView& output) {
    const auto lines = split(data, '\n');
    if (lines.size() == 9 && lines.back().empty()) {
        // The encoder ends with one newline.
    } else if (lines.size() != 8) {
        return false;
    }
    if (lines.empty() || lines[0] != "LCV1") {
        return false;
    }

    CameraView decoded;
    const auto state_fields = split(lines[1], ',');
    if (state_fields.empty() || state_fields[0] != "S" ||
        !parse_state_fields(state_fields, 1, decoded.state_)) {
        return false;
    }

    const auto mode_fields = split(lines[2], ',');
    if (mode_fields.size() != 3 || mode_fields[0] != "M" ||
        !parse_mode(mode_fields[1], decoded.mode_) ||
        !parse_double(mode_fields[2], decoded.floor_height_) ||
        std::abs(decoded.floor_height_) > kMaxCoordinate) {
        return false;
    }
    if (!decoded.clamp_to_floor(decoded.state_) ||
        !is_valid_state(decoded.state_)) {
        return false;
    }

    for (std::size_t i = 0; i < decoded.slots_.size(); ++i) {
        const auto fields = split(lines[3 + i], ',');
        if (fields.size() != 14 || fields[0] != "L") {
            return false;
        }

        int index = -1;
        int valid = -1;
        Mode slot_mode = Mode::Fly;
        CameraState slot_state;
        if (!parse_int(fields[1], index) ||
            index != static_cast<int>(i) ||
            !parse_int(fields[2], valid) || (valid != 0 && valid != 1) ||
            !parse_mode(fields[3], slot_mode) ||
            !parse_state_fields(fields, 4, slot_state)) {
            return false;
        }
        decoded.slots_[i] = {slot_state, slot_mode, valid == 1};
    }

    const auto transition_fields = split(lines[7], ',');
    if (transition_fields.size() != 24 || transition_fields[0] != "T") {
        return false;
    }

    int active = -1;
    double elapsed = 0.0;
    double duration = 0.0;
    CameraState from;
    CameraState to;
    if (!parse_int(transition_fields[1], active) ||
        (active != 0 && active != 1) ||
        !parse_double(transition_fields[2], elapsed) ||
        !parse_double(transition_fields[3], duration) ||
        !parse_state_fields(transition_fields, 4, from) ||
        !parse_state_fields(transition_fields, 14, to)) {
        return false;
    }

    if (active == 1) {
        if (duration <= 0.0 || elapsed < 0.0 || elapsed > duration) {
            return false;
        }
        decoded.transition_ = TransitionPlan{from, to, duration};
        decoded.transition_elapsed_ = elapsed;
    } else if (elapsed != 0.0 || duration != 0.0) {
        return false;
    }

    output = decoded;
    return true;
}

} // namespace lumen::camview

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace lumen::camview {

struct Vec3 {
    double x{};
    double y{};
    double z{};

    friend constexpr bool operator==(const Vec3&, const Vec3&) = default;
};

constexpr Vec3 operator+(Vec3 a, Vec3 b) noexcept {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

constexpr Vec3 operator-(Vec3 a, Vec3 b) noexcept {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

constexpr Vec3 operator*(Vec3 v, double scale) noexcept {
    return {v.x * scale, v.y * scale, v.z * scale};
}

constexpr Vec3 operator/(Vec3 v, double scale) noexcept {
    return {v.x / scale, v.y / scale, v.z / scale};
}

enum class Mode : std::uint8_t {
    Fly = 0,
    Walk = 1
};

enum class Preset : std::uint8_t {
    Front,
    Top,
    Iso,
    Audience
};

struct CameraState {
    Vec3 position{0.0, 1.6, 8.0};
    Vec3 target{0.0, 1.6, 0.0};
    Vec3 up{0.0, 1.0, 0.0};
    double fov{60.0};
};

bool is_valid_state(const CameraState& state) noexcept;
std::optional<CameraState> make_preset(Preset preset, double distance = 10.0) noexcept;

std::string encode(const CameraState& state);
std::optional<CameraState> decode_state(std::string_view data);

struct TransitionPlan {
    CameraState from;
    CameraState to;
    double duration_seconds{};

    // elapsed_seconds is clamped to the plan's duration. Interpolation uses smoothstep.
    CameraState sample(double elapsed_seconds) const noexcept;
};

struct PresetSlot {
    CameraState state;
    Mode mode{Mode::Fly};
    bool valid{};
};

class CameraView {
public:
    CameraView() noexcept = default;

    const CameraState& state() const noexcept;
    Mode mode() const noexcept;
    double floor_height() const noexcept;
    const std::array<PresetSlot, 4>& slots() const noexcept;

    bool set_state(const CameraState& state) noexcept;
    bool set_mode(Mode mode) noexcept;
    bool set_floor_height(double height) noexcept;

    void orbit(double yaw_radians, double pitch_radians) noexcept;
    void pan(double horizontal, double vertical) noexcept;
    void zoom(double factor) noexcept;
    void move(Vec3 world_delta) noexcept;
    void move_local(double forward, double right, double up) noexcept;

    bool save_slot(std::size_t slot) noexcept;
    bool recall_slot(std::size_t slot, double transition_seconds = 0.0) noexcept;
    bool apply_preset(Preset preset, double distance = 10.0,
                      double transition_seconds = 0.0) noexcept;

    std::optional<TransitionPlan> plan_transition(
        const CameraState& target, double duration_seconds) const noexcept;
    bool start_transition(const CameraState& target,
                         double duration_seconds) noexcept;
    void advance_transition(double elapsed_seconds) noexcept;
    void cancel_transition() noexcept;
    bool transition_active() const noexcept;
    double transition_elapsed() const noexcept;
    const std::optional<TransitionPlan>& active_transition() const noexcept;

    std::string encode() const;
    static bool decode(std::string_view data, CameraView& output);

private:
    bool clamp_to_floor(CameraState& state) const noexcept;

    CameraState state_{};
    Mode mode_{Mode::Fly};
    double floor_height_{};
    std::array<PresetSlot, 4> slots_{};
    std::optional<TransitionPlan> transition_{};
    double transition_elapsed_{};
};

} // namespace lumen::camview

#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::touchgest {

enum class PointerDevice { Touch, Pen, Mouse };
enum class PointerPhase { Down, Move, Up, Cancel };

struct PointerEvent {
    std::uint64_t pointer_id{};
    PointerDevice device{PointerDevice::Touch};
    PointerPhase phase{PointerPhase::Move};
    double x{};
    double y{};
    std::uint64_t timestamp_ms{};
    double pressure{};
    double contact_width{};
    double contact_height{};
};

enum class GestureType {
    Tap,
    DragStart,
    DragUpdate,
    DragEnd,
    TwoFingerTap,
    TwoFingerStart,
    TwoFingerUpdate,
    TwoFingerEnd,
    PinchStart,
    PinchUpdate,
    PinchEnd
};

struct GestureEvent {
    GestureType type{GestureType::Tap};
    std::uint64_t timestamp_ms{};
    std::uint64_t pointer_id{};
    double x{};
    double y{};
    double delta_x{};
    double delta_y{};
    double scale{1.0};
    double pressure{};
    bool cancelled{};
};

struct GestureConfig {
    double tap_max_distance{8.0};
    std::uint64_t tap_max_duration_ms{250};
    double drag_start_distance{8.0};
    double pinch_min_distance_change{3.0};
    double two_finger_tap_max_distance{10.0};
    std::uint64_t two_finger_tap_max_duration_ms{300};
    bool palm_rejection_enabled{true};
    double palm_contact_size{40.0};
    double pen_palm_radius{80.0};
    bool reject_touch_near_pen{true};
};

[[nodiscard]] bool valid_config(const GestureConfig& config) noexcept;
[[nodiscard]] std::string encode_config(const GestureConfig& config);
[[nodiscard]] std::optional<GestureConfig> decode_config(std::string_view text);

struct PressureSample {
    double raw{};
    double normalized{};
};

class PenPressureModel {
public:
    [[nodiscard]] static PressureSample normalize(
        double raw, double minimum = 0.0, double maximum = 1.0) noexcept;
};

class PalmRejectionPolicy {
public:
    explicit PalmRejectionPolicy(const GestureConfig& config = {});

    [[nodiscard]] bool rejects(
        const PointerEvent& event, bool pen_active,
        double pen_x, double pen_y) const noexcept;

private:
    GestureConfig config_;
};

class GestureRecognizer {
public:
    explicit GestureRecognizer(const GestureConfig& config = {});

    [[nodiscard]] std::vector<GestureEvent> process(const PointerEvent& event);
    void reset() noexcept;

    [[nodiscard]] const GestureConfig& config() const noexcept { return config_; }

private:
    struct PointerState {
        PointerDevice device{PointerDevice::Touch};
        double start_x{};
        double start_y{};
        double x{};
        double y{};
        std::uint64_t down_time_ms{};
        bool dragging{};
        bool suppressed{};
    };

    struct PairState {
        std::uint64_t id1{};
        std::uint64_t id2{};
        double start_x1{};
        double start_y1{};
        double start_x2{};
        double start_y2{};
        double x1{};
        double y1{};
        double x2{};
        double y2{};
        double previous_center_x{};
        double previous_center_y{};
        double initial_distance{};
        std::uint64_t start_time_ms{};
        bool moved{};
        bool pinch_started{};
        bool cancelled{};
        unsigned up_count{};
    };

    GestureConfig config_;
    PalmRejectionPolicy palm_policy_;
    std::map<std::uint64_t, PointerState> pointers_;
    std::optional<PairState> pair_;
    bool pen_active_{};
    std::uint64_t pen_id_{};
    double pen_x_{};
    double pen_y_{};
};

}  // namespace lumen::touchgest

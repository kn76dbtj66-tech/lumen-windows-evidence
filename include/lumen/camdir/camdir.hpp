#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace lumen::camdir {

struct Vec3 {
    double x{0.0};
    double y{0.0};
    double z{0.0};
};

struct Framing {
    // Normalized screen offsets; positive x moves right, positive y moves down.
    double horizontal_offset{0.0};
    double vertical_offset{0.0};
    double safe_margin{0.05};
};

struct Camera {
    // Evaluation never enables a camera. Keep this false for Stage Designer review.
    bool enabled{false};
    Vec3 position{0.0, 0.0, 10.0};
    Vec3 look_at{0.0, 0.0, 0.0};
    Vec3 up{0.0, 1.0, 0.0};
    double vertical_fov_degrees{45.0};
    double aspect_ratio{16.0 / 9.0};
    double near_clip{0.1};
    double far_clip{1000.0};
    Framing framing{};
};

struct SafetyCaps {
    double max_intensity_percent{100.0};
    double max_pan_degrees{270.0};
    double max_tilt_degrees{135.0};
};

struct Fixture {
    std::string id;
    Vec3 position{};
    Vec3 beam_target{};
    double occlusion_radius{0.025}; // Normalized screen-space radius.
    bool enabled{true};
};

struct StageScene {
    bool from_stage_designer{true};
    bool camera_enabled{false};
    std::vector<Fixture> fixtures;
    SafetyCaps safety_caps{};
};

struct ProjectedPoint {
    bool projectable{false};
    bool inside_viewport{false};
    bool inside_safe_frame{false};
    double x{0.0};     // Normalized viewport coordinates.
    double y{0.0};
    double depth{0.0}; // Distance along the camera forward axis.
};

struct FixtureProjection {
    std::string id;
    ProjectedPoint position;
    ProjectedPoint beam_target;
};

struct Metrics {
    double symmetry{0.0}; // 0..1; based on visible fixture-position centroid.
    double coverage{0.0}; // 0..1; visible projected-point bounding-box area.
    double balance{0.0};  // 0..1; visible projected-point centroid near center.
    std::size_t occlusion_count{0};
};

enum class Status {
    ok,
    empty_scene,
    wrong_source,
    camera_enabled,
    invalid_input
};

struct Evaluation {
    Status status{Status::invalid_input};
    bool camera_off{true};
    std::vector<FixtureProjection> fixtures;
    Metrics metrics{};
    SafetyCaps suggested_caps{};
    bool has_tightening_suggestion{false};
    std::string suggestion_reason;
    std::string message;
};

// Evaluates Stage Designer geometry without enabling a camera or output device.
Evaluation evaluate(const StageScene& scene, const Camera& camera);

// Applies component-wise minima. Returns false for invalid caps and leaves out unchanged.
bool tighten_only(const SafetyCaps& current,
                  const SafetyCaps& proposal,
                  SafetyCaps& out) noexcept;

} // namespace lumen::camdir

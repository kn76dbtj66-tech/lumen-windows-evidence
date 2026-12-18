#include "lumen/camdir/camdir.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace lumen::camdir {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kEpsilon = 1.0e-12;

Vec3 subtract(const Vec3& a, const Vec3& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

Vec3 cross(const Vec3& a, const Vec3& b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

double dot(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

bool finite(const Vec3& value) {
    return std::isfinite(value.x) && std::isfinite(value.y) &&
           std::isfinite(value.z);
}

bool normalize(const Vec3& value, Vec3& out) {
    const double length_squared = dot(value, value);
    if (!std::isfinite(length_squared) || length_squared <= kEpsilon) {
        return false;
    }
    const double inverse_length = 1.0 / std::sqrt(length_squared);
    out = {value.x * inverse_length, value.y * inverse_length,
           value.z * inverse_length};
    return finite(out);
}

bool valid_caps(const SafetyCaps& caps) {
    return std::isfinite(caps.max_intensity_percent) &&
           std::isfinite(caps.max_pan_degrees) &&
           std::isfinite(caps.max_tilt_degrees) &&
           caps.max_intensity_percent >= 0.0 &&
           caps.max_intensity_percent <= 100.0 &&
           caps.max_pan_degrees >= 0.0 &&
           caps.max_tilt_degrees >= 0.0;
}

bool valid_camera(const Camera& camera) {
    const Framing& framing = camera.framing;
    return finite(camera.position) && finite(camera.look_at) && finite(camera.up) &&
           std::isfinite(camera.vertical_fov_degrees) &&
           camera.vertical_fov_degrees > 0.0 &&
           camera.vertical_fov_degrees < 179.0 &&
           std::isfinite(camera.aspect_ratio) && camera.aspect_ratio > 0.0 &&
           std::isfinite(camera.near_clip) && camera.near_clip > 0.0 &&
           std::isfinite(camera.far_clip) &&
           camera.far_clip > camera.near_clip &&
           std::isfinite(framing.horizontal_offset) &&
           std::isfinite(framing.vertical_offset) &&
           std::abs(framing.horizontal_offset) <= 0.5 &&
           std::abs(framing.vertical_offset) <= 0.5 &&
           std::isfinite(framing.safe_margin) &&
           framing.safe_margin >= 0.0 && framing.safe_margin < 0.5;
}

bool valid_fixture(const Fixture& fixture) {
    return finite(fixture.position) && finite(fixture.beam_target) &&
           std::isfinite(fixture.occlusion_radius) &&
           fixture.occlusion_radius >= 0.0 && fixture.occlusion_radius <= 1.0;
}

struct ProjectionBasis {
    Vec3 right;
    Vec3 up;
    Vec3 forward;
    double tan_half_vertical_fov{0.0};
    double aspect_ratio{1.0};
    double near_clip{0.0};
    double far_clip{0.0};
    Framing framing{};
};

ProjectedPoint project(const Vec3& point, const ProjectionBasis& basis) {
    ProjectedPoint result;
    const Vec3 relative = subtract(point, {});
    const double depth = dot(relative, basis.forward);
    if (!std::isfinite(depth) || depth < basis.near_clip ||
        depth > basis.far_clip) {
        return result;
    }

    const double camera_x = dot(relative, basis.right);
    const double camera_y = dot(relative, basis.up);
    const double horizontal_scale =
        depth * basis.tan_half_vertical_fov * basis.aspect_ratio;
    const double vertical_scale = depth * basis.tan_half_vertical_fov;
    if (!std::isfinite(horizontal_scale) || !std::isfinite(vertical_scale) ||
        horizontal_scale <= 0.0 || vertical_scale <= 0.0) {
        return result;
    }

    const double normalized_x = camera_x / horizontal_scale;
    const double normalized_y = camera_y / vertical_scale;
    const double screen_x =
        0.5 + normalized_x * 0.5 + basis.framing.horizontal_offset;
    const double screen_y =
        0.5 - normalized_y * 0.5 + basis.framing.vertical_offset;
    if (!std::isfinite(screen_x) || !std::isfinite(screen_y)) {
        return result;
    }

    result.projectable = true;
    result.inside_viewport =
        screen_x >= 0.0 && screen_x <= 1.0 &&
        screen_y >= 0.0 && screen_y <= 1.0;
    result.inside_safe_frame =
        screen_x >= basis.framing.safe_margin &&
        screen_x <= 1.0 - basis.framing.safe_margin &&
        screen_y >= basis.framing.safe_margin &&
        screen_y <= 1.0 - basis.framing.safe_margin;
    result.x = screen_x;
    result.y = screen_y;
    result.depth = depth;
    return result;
}

void include_in_bounds(const ProjectedPoint& point,
                       double& min_x,
                       double& max_x,
                       double& min_y,
                       double& max_y,
                       double& sum_x,
                       double& sum_y,
                       std::size_t& count) {
    if (!point.projectable || !point.inside_viewport) {
        return;
    }
    min_x = std::min(min_x, point.x);
    max_x = std::max(max_x, point.x);
    min_y = std::min(min_y, point.y);
    max_y = std::max(max_y, point.y);
    sum_x += point.x;
    sum_y += point.y;
    ++count;
}

void set_error(Evaluation& result, Status status, const char* message) {
    result.status = status;
    result.message = message;
}

} // namespace

bool tighten_only(const SafetyCaps& current,
                  const SafetyCaps& proposal,
                  SafetyCaps& out) noexcept {
    if (!valid_caps(current) || !valid_caps(proposal)) {
        return false;
    }
    out = {
        std::min(current.max_intensity_percent, proposal.max_intensity_percent),
        std::min(current.max_pan_degrees, proposal.max_pan_degrees),
        std::min(current.max_tilt_degrees, proposal.max_tilt_degrees)
    };
    return true;
}

Evaluation evaluate(const StageScene& scene, const Camera& camera) {
    Evaluation result;
    result.camera_off = !scene.camera_enabled && !camera.enabled;
    result.suggested_caps = scene.safety_caps;

    if (!valid_caps(scene.safety_caps)) {
        set_error(result, Status::invalid_input, "Invalid safety caps.");
        return result;
    }
    if (!scene.from_stage_designer) {
        set_error(result, Status::wrong_source,
                  "Evaluation requires a Stage Designer scene.");
        return result;
    }
    if (scene.camera_enabled || camera.enabled) {
        set_error(result, Status::camera_enabled,
                  "Evaluation requires the camera to remain disabled.");
        return result;
    }
    if (!valid_camera(camera)) {
        set_error(result, Status::invalid_input, "Invalid camera or framing.");
        return result;
    }

    ProjectionBasis basis;
    if (!normalize(subtract(camera.look_at, camera.position), basis.forward) ||
        !normalize(cross(basis.forward, camera.up), basis.right) ||
        !normalize(cross(basis.right, basis.forward), basis.up)) {
        set_error(result, Status::invalid_input,
                  "Camera direction and up vector must define a view.");
        return result;
    }

    basis.tan_half_vertical_fov =
        std::tan(camera.vertical_fov_degrees * kPi / 360.0);
    basis.aspect_ratio = camera.aspect_ratio;
    basis.near_clip = camera.near_clip;
    basis.far_clip = camera.far_clip;
    basis.framing = camera.framing;
    if (!std::isfinite(basis.tan_half_vertical_fov) ||
        basis.tan_half_vertical_fov <= 0.0) {
        set_error(result, Status::invalid_input, "Invalid camera field of view.");
        return result;
    }

    for (const Fixture& fixture : scene.fixtures) {
        if (fixture.enabled && !valid_fixture(fixture)) {
            set_error(result, Status::invalid_input,
                      "Fixture geometry or occlusion radius is invalid.");
            return result;
        }
    }

    result.fixtures.reserve(scene.fixtures.size());
    for (const Fixture& fixture : scene.fixtures) {
        if (!fixture.enabled) {
            continue;
        }
        result.fixtures.push_back({
            fixture.id,
            project(subtract(fixture.position, camera.position), basis),
            project(subtract(fixture.beam_target, camera.position), basis)
        });
    }

    double min_x = std::numeric_limits<double>::infinity();
    double max_x = -std::numeric_limits<double>::infinity();
    double min_y = std::numeric_limits<double>::infinity();
    double max_y = -std::numeric_limits<double>::infinity();
    double fixture_x_sum = 0.0;
    std::size_t fixture_position_count = 0;
    double point_x_sum = 0.0;
    double point_y_sum = 0.0;
    std::size_t point_count = 0;

    for (const FixtureProjection& projected : result.fixtures) {
        if (projected.position.projectable &&
            projected.position.inside_viewport) {
            fixture_x_sum += projected.position.x;
            ++fixture_position_count;
        }
        include_in_bounds(projected.position, min_x, max_x, min_y, max_y,
                          point_x_sum, point_y_sum, point_count);
        include_in_bounds(projected.beam_target, min_x, max_x, min_y, max_y,
                          point_x_sum, point_y_sum, point_count);
    }

    if (point_count > 0) {
        const double count = static_cast<double>(point_count);
        const double center_x = point_x_sum / count;
        const double center_y = point_y_sum / count;
        const double distance =
            std::hypot(center_x - 0.5, center_y - 0.5) / std::sqrt(0.5);
        result.metrics.balance = 1.0 - std::min(1.0, distance);
        result.metrics.coverage =
            std::max(0.0, (max_x - min_x) * (max_y - min_y));
    }

    if (fixture_position_count > 0) {
        const double mean_x =
            fixture_x_sum / static_cast<double>(fixture_position_count);
        result.metrics.symmetry =
            1.0 - std::min(1.0, 2.0 * std::abs(mean_x - 0.5));
    }

    for (std::size_t i = 0; i < result.fixtures.size(); ++i) {
        const ProjectedPoint& target = result.fixtures[i].beam_target;
        if (!target.projectable || !target.inside_viewport) {
            continue;
        }
        for (std::size_t j = 0; j < result.fixtures.size(); ++j) {
            if (i == j) {
                continue;
            }
            const ProjectedPoint& possible_occluder =
                result.fixtures[j].position;
            if (!possible_occluder.projectable ||
                possible_occluder.depth + kEpsilon >= target.depth) {
                continue;
            }
            const double dx = possible_occluder.x - target.x;
            const double dy = possible_occluder.y - target.y;
            const double radius = scene.fixtures.size() > j
                ? scene.fixtures[j].occlusion_radius
                : 0.0;
            if (dx * dx + dy * dy <= radius * radius) {
                ++result.metrics.occlusion_count;
                break;
            }
        }
    }

    result.status = result.fixtures.empty() ? Status::empty_scene : Status::ok;
    result.message = result.fixtures.empty() ? "No enabled fixtures to evaluate."
                                             : "Evaluation complete.";

    if (result.metrics.occlusion_count > 0 &&
        scene.safety_caps.max_intensity_percent > 0.0) {
        const double reduction = std::min(
            0.25, 0.05 * static_cast<double>(result.metrics.occlusion_count));
        SafetyCaps proposal = scene.safety_caps;
        proposal.max_intensity_percent *= 1.0 - reduction;
        if (tighten_only(scene.safety_caps, proposal, result.suggested_caps) &&
            result.suggested_caps.max_intensity_percent <
                scene.safety_caps.max_intensity_percent) {
            result.has_tightening_suggestion = true;
            result.suggestion_reason =
                "Occlusion detected; review a lower intensity cap.";
        }
    }

    return result;
}

} // namespace lumen::camdir

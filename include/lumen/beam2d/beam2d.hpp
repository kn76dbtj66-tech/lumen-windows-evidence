#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::beam2d {

struct Point {
    double x = 0.0;
    double y = 0.0;
};

// Tilt is measured from straight down; zoom is the full cone angle.
struct Fixture {
    std::uint32_t id = 0;
    double x = 0.0;
    double y = 0.0;
    double height = 1.0;
    double pan_degrees = 0.0;
    double tilt_degrees = 0.0;
    double zoom_degrees = 30.0;
    double intensity = 1.0;
};

struct GridSpec {
    double min_x = -5.0;
    double min_y = -5.0;
    double max_x = 5.0;
    double max_y = 5.0;
    std::size_t columns = 101;
    std::size_t rows = 101;
};

struct Layers {
    bool fixtures = true;
    bool beams = true;
    bool intensity = true;
    bool hotspots = true;
};

struct Scene {
    std::vector<Fixture> fixtures;
    GridSpec grid;
    Layers layers;
    double falloff_power = 1.0;
    double hotspot_threshold = 0.5;
};

struct BeamFootprint {
    std::uint32_t fixture_id = 0;
    Point center;
    double major_radius = 0.0;
    double minor_radius = 0.0;
    double rotation_radians = 0.0;
};

struct FixtureMarker {
    std::uint32_t fixture_id = 0;
    Point position;
};

struct GridSample {
    Point position;
    double intensity = 0.0;
    std::uint32_t contributor_count = 0;
};

struct Hotspot {
    Point position;
    double intensity = 0.0;
    std::uint32_t contributor_count = 0;
};

struct Overlay {
    GridSpec grid;
    Layers layers;
    std::vector<FixtureMarker> fixture_markers;
    std::vector<BeamFootprint> beams;
    // Row-major: y increases from min_y to max_y, x from min_x to max_x.
    std::vector<GridSample> intensity_grid;
    std::vector<Hotspot> hotspots;
};

// Reports the first invalid field through error when provided.
bool validate(const Scene& scene, std::string* error = nullptr);

// Returns an empty optional and an error message for invalid scenes.
std::optional<Overlay> build_overlay(
    const Scene& scene,
    std::string* error = nullptr);

// Ellipse distance in beam-local coordinates. Values <= 1 are inside.
double normalized_distance_squared(
    const BeamFootprint& beam,
    Point position) noexcept;

// Versioned, locale-independent text format. encode throws
// std::invalid_argument when the scene is invalid.
std::string encode(const Scene& scene);
std::optional<Scene> decode(
    std::string_view data,
    std::string* error = nullptr);

} // namespace lumen::beam2d

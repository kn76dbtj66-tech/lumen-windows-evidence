#include "lumen/beam2d/beam2d.hpp"

#include <cmath>
#include <iostream>
#include <string>

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                   \
    do {                                                                    \
        ++checks;                                                           \
        if (!(expression)) {                                                \
            ++failures;                                                     \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression      \
                      << '\n';                                              \
        }                                                                   \
    } while (false)

bool near(double left, double right, double tolerance = 1.0e-10) {
    return std::abs(left - right) <= tolerance;
}

lumen::beam2d::Fixture make_fixture(
    std::uint32_t id,
    double x,
    double y,
    double height,
    double pan,
    double tilt,
    double zoom,
    double intensity) {
    return {id, x, y, height, pan, tilt, zoom, intensity};
}

} // namespace

int main() {
    using namespace lumen::beam2d;

    Scene geometry_scene;
    geometry_scene.fixtures.push_back(
        make_fixture(11, 1.5, -0.5, 4.0, 0.0, 0.0, 90.0, 0.75));
    geometry_scene.layers = {true, true, false, false};

    std::string error;
    CHECK(validate(geometry_scene, &error));
    const auto geometry_overlay = build_overlay(geometry_scene, &error);
    CHECK(geometry_overlay.has_value());

    if (geometry_overlay.has_value()) {
        CHECK(geometry_overlay->beams.size() == 1);
        CHECK(geometry_overlay->fixture_markers.size() == 1);
        if (!geometry_overlay->beams.empty()) {
            const BeamFootprint& beam = geometry_overlay->beams.front();
            CHECK(near(beam.center.x, 1.5));
            CHECK(near(beam.center.y, -0.5));
            CHECK(near(beam.major_radius, 4.0));
            CHECK(near(beam.minor_radius, 4.0));
            CHECK(near(normalized_distance_squared(beam, {1.5, -0.5}), 0.0));
        } else {
            CHECK(false);
            CHECK(false);
            CHECK(false);
            CHECK(false);
            CHECK(false);
        }
    } else {
        CHECK(false);
        CHECK(false);
        CHECK(false);
        CHECK(false);
        CHECK(false);
        CHECK(false);
    }

    Scene tilted_scene = geometry_scene;
    tilted_scene.fixtures.front().pan_degrees = 90.0;
    tilted_scene.fixtures.front().tilt_degrees = 30.0;
    tilted_scene.fixtures.front().zoom_degrees = 20.0;
    const auto tilted_overlay = build_overlay(tilted_scene, &error);
    CHECK(tilted_overlay.has_value());
    if (tilted_overlay.has_value() && !tilted_overlay->beams.empty()) {
        const BeamFootprint& beam = tilted_overlay->beams.front();
        CHECK(beam.center.y > tilted_scene.fixtures.front().y);
        CHECK(near(beam.center.x, tilted_scene.fixtures.front().x));
        CHECK(beam.major_radius > beam.minor_radius);
    } else {
        CHECK(false);
        CHECK(false);
        CHECK(false);
    }

    Scene overlap_scene;
    overlap_scene.grid = {-2.0, -2.0, 2.0, 2.0, 3, 3};
    overlap_scene.falloff_power = 1.0;
    overlap_scene.hotspot_threshold = 0.9;
    overlap_scene.fixtures = {
        make_fixture(7, 0.0, 0.0, 2.0, 0.0, 0.0, 90.0, 0.75),
        make_fixture(3, 0.0, 0.0, 2.0, 0.0, 0.0, 90.0, 0.75)
    };

    const auto overlap_overlay = build_overlay(overlap_scene, &error);
    CHECK(overlap_overlay.has_value());
    if (overlap_overlay.has_value()) {
        CHECK(overlap_overlay->beams.size() == 2);
        CHECK(overlap_overlay->beams[0].fixture_id == 3);
        CHECK(overlap_overlay->beams[1].fixture_id == 7);
        CHECK(overlap_overlay->intensity_grid.size() == 9);
        CHECK(overlap_overlay->hotspots.size() == 1);
        if (overlap_overlay->intensity_grid.size() == 9) {
            const GridSample& center = overlap_overlay->intensity_grid[4];
            CHECK(near(center.position.x, 0.0));
            CHECK(near(center.position.y, 0.0));
            CHECK(near(center.intensity, 1.0));
            CHECK(center.contributor_count == 2);
        } else {
            CHECK(false);
            CHECK(false);
            CHECK(false);
            CHECK(false);
        }
    } else {
        CHECK(false);
        CHECK(false);
        CHECK(false);
        CHECK(false);
        CHECK(false);
        CHECK(false);
        CHECK(false);
        CHECK(false);
        CHECK(false);
        CHECK(false);
    }

    Scene toggled_scene = overlap_scene;
    toggled_scene.layers = {false, false, false, true};
    const auto toggled_overlay = build_overlay(toggled_scene, &error);
    CHECK(toggled_overlay.has_value());
    if (toggled_overlay.has_value()) {
        CHECK(toggled_overlay->fixture_markers.empty());
        CHECK(toggled_overlay->beams.empty());
        CHECK(toggled_overlay->intensity_grid.empty());
        CHECK(toggled_overlay->hotspots.size() == 1);
    } else {
        CHECK(false);
        CHECK(false);
        CHECK(false);
        CHECK(false);
    }

    Scene codec_scene = tilted_scene;
    codec_scene.fixtures.push_back(
        make_fixture(19, -3.0, 2.0, 5.5, 225.0, -15.0, 35.0, 0.4));
    const std::string encoded = encode(codec_scene);
    const auto decoded = decode(encoded, &error);
    CHECK(decoded.has_value());
    if (decoded.has_value()) {
        CHECK(encode(*decoded) == encoded);
        CHECK(decoded->fixtures.size() == 2);
        CHECK(near(decoded->fixtures[1].pan_degrees, 225.0));
    } else {
        CHECK(false);
        CHECK(false);
        CHECK(false);
    }

    CHECK(!decode(encoded + "EXTRA\n", &error).has_value());

    Scene duplicate_scene = overlap_scene;
    duplicate_scene.fixtures[1].id = duplicate_scene.fixtures[0].id;
    CHECK(!validate(duplicate_scene, &error));

    Scene invalid_angle_scene = overlap_scene;
    invalid_angle_scene.fixtures[0].tilt_degrees = 80.0;
    invalid_angle_scene.fixtures[0].zoom_degrees = 20.0;
    CHECK(!validate(invalid_angle_scene, &error));

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
        return 0;
    }

    std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks << '\n';
    return 1;
}

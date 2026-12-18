#include "lumen/beam2d/beam2d.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace lumen::beam2d {
namespace {

constexpr double kPi = 3.141592653589793238462643383279502884;
constexpr double kDegreesToRadians = kPi / 180.0;
constexpr std::size_t kMaxFixtures = 1024;
constexpr std::size_t kMaxGridCells = 262144;
constexpr std::size_t kMaxGridDimension = 4096;
constexpr std::size_t kMaxGridFixtureEvaluations = 50000000;

void set_error(std::string* error, std::string_view message) {
    if (error != nullptr) {
        error->assign(message.data(), message.size());
    }
}

bool finite_abs_at_most(double value, double limit) {
    return std::isfinite(value) && std::abs(value) <= limit;
}

BeamFootprint make_footprint(const Fixture& fixture) {
    const double pan = std::remainder(fixture.pan_degrees, 360.0)
        * kDegreesToRadians;
    const double tilt = fixture.tilt_degrees * kDegreesToRadians;
    const double half_angle = fixture.zoom_degrees * 0.5
        * kDegreesToRadians;

    const double sin_tilt = std::sin(tilt);
    const double cos_tilt = std::cos(tilt);
    const double sin_half = std::sin(half_angle);
    const double cos_half = std::cos(half_angle);
    const double denominator = cos_half * cos_half - sin_tilt * sin_tilt;
    const double center_offset = fixture.height * sin_tilt * cos_tilt
        / denominator;

    BeamFootprint beam;
    beam.fixture_id = fixture.id;
    beam.center = {
        fixture.x + center_offset * std::cos(pan),
        fixture.y + center_offset * std::sin(pan)
    };
    beam.major_radius = fixture.height * sin_half * cos_half / denominator;
    beam.minor_radius = fixture.height * sin_half / std::sqrt(denominator);
    beam.rotation_radians = pan;
    return beam;
}

} // namespace

bool validate(const Scene& scene, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }

    if (scene.fixtures.size() > kMaxFixtures) {
        set_error(error, "too many fixtures");
        return false;
    }

    const GridSpec& grid = scene.grid;
    if (!finite_abs_at_most(grid.min_x, 1.0e9)
        || !finite_abs_at_most(grid.min_y, 1.0e9)
        || !finite_abs_at_most(grid.max_x, 1.0e9)
        || !finite_abs_at_most(grid.max_y, 1.0e9)
        || !(grid.min_x < grid.max_x)
        || !(grid.min_y < grid.max_y)) {
        set_error(error, "grid bounds must be finite, ordered, and within limits");
        return false;
    }

    if (grid.columns < 2 || grid.rows < 2
        || grid.columns > kMaxGridDimension
        || grid.rows > kMaxGridDimension) {
        set_error(error, "grid dimensions are outside supported limits");
        return false;
    }

    const std::size_t cell_count = grid.columns * grid.rows;
    if (cell_count > kMaxGridCells) {
        set_error(error, "grid has too many cells");
        return false;
    }

    if (!std::isfinite(scene.falloff_power)
        || scene.falloff_power <= 0.0
        || scene.falloff_power > 16.0) {
        set_error(error, "falloff power must be in (0, 16]");
        return false;
    }

    if (!std::isfinite(scene.hotspot_threshold)
        || scene.hotspot_threshold < 0.0
        || scene.hotspot_threshold > 1.0) {
        set_error(error, "hotspot threshold must be in [0, 1]");
        return false;
    }

    std::unordered_set<std::uint32_t> ids;
    ids.reserve(scene.fixtures.size());

    for (const Fixture& fixture : scene.fixtures) {
        if (!ids.insert(fixture.id).second) {
            set_error(error, "fixture identifiers must be unique");
            return false;
        }
        if (!finite_abs_at_most(fixture.x, 1.0e9)
            || !finite_abs_at_most(fixture.y, 1.0e9)) {
            set_error(error, "fixture position is outside supported limits");
            return false;
        }
        if (!std::isfinite(fixture.height)
            || fixture.height <= 0.0
            || fixture.height > 1.0e6) {
            set_error(error, "fixture height must be in (0, 1000000]");
            return false;
        }
        if (!finite_abs_at_most(fixture.pan_degrees, 1.0e9)) {
            set_error(error, "fixture pan is outside supported limits");
            return false;
        }
        if (!std::isfinite(fixture.tilt_degrees)
            || !std::isfinite(fixture.zoom_degrees)
            || fixture.zoom_degrees < 1.0e-6
            || std::abs(fixture.tilt_degrees) >= 89.0
            || std::abs(fixture.tilt_degrees)
                + fixture.zoom_degrees * 0.5 >= 89.0) {
            set_error(error, "beam must point down with a finite footprint");
            return false;
        }
        if (!std::isfinite(fixture.intensity)
            || fixture.intensity < 0.0
            || fixture.intensity > 1.0) {
            set_error(error, "fixture intensity must be in [0, 1]");
            return false;
        }
    }

    if ((scene.layers.intensity || scene.layers.hotspots)
        && !scene.fixtures.empty()
        && cell_count > kMaxGridFixtureEvaluations / scene.fixtures.size()) {
        set_error(error, "grid sampling workload exceeds supported limits");
        return false;
    }

    return true;
}

double normalized_distance_squared(
    const BeamFootprint& beam,
    Point position) noexcept {
    if (!std::isfinite(beam.center.x)
        || !std::isfinite(beam.center.y)
        || !std::isfinite(beam.major_radius)
        || !std::isfinite(beam.minor_radius)
        || !std::isfinite(beam.rotation_radians)
        || !std::isfinite(position.x)
        || !std::isfinite(position.y)
        || beam.major_radius <= 0.0
        || beam.minor_radius <= 0.0) {
        return std::numeric_limits<double>::infinity();
    }

    const double dx = position.x - beam.center.x;
    const double dy = position.y - beam.center.y;
    const double cosine = std::cos(beam.rotation_radians);
    const double sine = std::sin(beam.rotation_radians);
    const double along = dx * cosine + dy * sine;
    const double across = -dx * sine + dy * cosine;
    const double major = along / beam.major_radius;
    const double minor = across / beam.minor_radius;
    return major * major + minor * minor;
}

std::optional<Overlay> build_overlay(
    const Scene& scene,
    std::string* error) {
    if (!validate(scene, error)) {
        return std::nullopt;
    }

    Overlay overlay;
    overlay.grid = scene.grid;
    overlay.layers = scene.layers;

    std::vector<const Fixture*> ordered_fixtures;
    ordered_fixtures.reserve(scene.fixtures.size());
    for (const Fixture& fixture : scene.fixtures) {
        ordered_fixtures.push_back(&fixture);
    }
    std::sort(
        ordered_fixtures.begin(),
        ordered_fixtures.end(),
        [](const Fixture* left, const Fixture* right) {
            return left->id < right->id;
        });

    std::vector<BeamFootprint> all_beams;
    all_beams.reserve(ordered_fixtures.size());

    for (const Fixture* fixture : ordered_fixtures) {
        if (scene.layers.fixtures) {
            overlay.fixture_markers.push_back({
                fixture->id,
                {fixture->x, fixture->y}
            });
        }

        all_beams.push_back(make_footprint(*fixture));
        if (scene.layers.beams) {
            overlay.beams.push_back(all_beams.back());
        }
    }

    if (scene.layers.intensity || scene.layers.hotspots) {
        const std::size_t cell_count =
            scene.grid.columns * scene.grid.rows;
        if (scene.layers.intensity) {
            overlay.intensity_grid.reserve(cell_count);
        }

        const double x_span = scene.grid.max_x - scene.grid.min_x;
        const double y_span = scene.grid.max_y - scene.grid.min_y;
        const double x_divisor =
            static_cast<double>(scene.grid.columns - 1);
        const double y_divisor =
            static_cast<double>(scene.grid.rows - 1);

        for (std::size_t row = 0; row < scene.grid.rows; ++row) {
            const double y = scene.grid.min_y
                + y_span * static_cast<double>(row) / y_divisor;

            for (std::size_t column = 0;
                 column < scene.grid.columns;
                 ++column) {
                const double x = scene.grid.min_x
                    + x_span * static_cast<double>(column) / x_divisor;
                double total_intensity = 0.0;
                std::uint32_t contributors = 0;

                for (std::size_t index = 0;
                     index < ordered_fixtures.size();
                     ++index) {
                    const Fixture& fixture = *ordered_fixtures[index];
                    if (fixture.intensity <= 0.0) {
                        continue;
                    }

                    const double distance_squared =
                        normalized_distance_squared(
                            all_beams[index], {x, y});
                    if (distance_squared >= 1.0) {
                        continue;
                    }

                    const double remaining =
                        std::max(0.0, 1.0 - distance_squared);
                    const double contribution = fixture.intensity
                        * std::pow(remaining, scene.falloff_power);
                    if (contribution > 0.0) {
                        total_intensity += contribution;
                        ++contributors;
                    }
                }

                const double intensity =
                    std::clamp(total_intensity, 0.0, 1.0);
                const Point position{x, y};

                if (scene.layers.intensity) {
                    overlay.intensity_grid.push_back({
                        position,
                        intensity,
                        contributors
                    });
                }

                if (scene.layers.hotspots
                    && contributors >= 2
                    && intensity >= scene.hotspot_threshold) {
                    overlay.hotspots.push_back({
                        position,
                        intensity,
                        contributors
                    });
                }
            }
        }
    }

    if (error != nullptr) {
        error->clear();
    }
    return overlay;
}

std::string encode(const Scene& scene) {
    std::string error;
    if (!validate(scene, &error)) {
        throw std::invalid_argument(error);
    }

    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << std::setprecision(std::numeric_limits<double>::max_digits10);

    output << "LUMEN_BEAM2D 1\n";
    output << "LAYERS "
           << static_cast<unsigned int>(scene.layers.fixtures) << ' '
           << static_cast<unsigned int>(scene.layers.beams) << ' '
           << static_cast<unsigned int>(scene.layers.intensity) << ' '
           << static_cast<unsigned int>(scene.layers.hotspots) << '\n';
    output << "GRID "
           << scene.grid.min_x << ' '
           << scene.grid.min_y << ' '
           << scene.grid.max_x << ' '
           << scene.grid.max_y << ' '
           << scene.grid.columns << ' '
           << scene.grid.rows << '\n';
    output << "SETTINGS "
           << scene.falloff_power << ' '
           << scene.hotspot_threshold << '\n';
    output << "FIXTURES " << scene.fixtures.size() << '\n';

    for (const Fixture& fixture : scene.fixtures) {
        output << "FIXTURE "
               << fixture.id << ' '
               << fixture.x << ' '
               << fixture.y << ' '
               << fixture.height << ' '
               << fixture.pan_degrees << ' '
               << fixture.tilt_degrees << ' '
               << fixture.zoom_degrees << ' '
               << fixture.intensity << '\n';
    }

    return output.str();
}

std::optional<Scene> decode(
    std::string_view data,
    std::string* error) {
    if (error != nullptr) {
        error->clear();
    }

    std::istringstream input{std::string(data)};
    input.imbue(std::locale::classic());

    std::string tag;
    unsigned int version = 0;
    if (!(input >> tag >> version)
        || tag != "LUMEN_BEAM2D"
        || version != 1) {
        set_error(error, "unsupported or malformed beam2d header");
        return std::nullopt;
    }

    Scene scene;
    unsigned int fixtures_layer = 0;
    unsigned int beams_layer = 0;
    unsigned int intensity_layer = 0;
    unsigned int hotspots_layer = 0;

    if (!(input >> tag
          >> fixtures_layer
          >> beams_layer
          >> intensity_layer
          >> hotspots_layer)
        || tag != "LAYERS"
        || fixtures_layer > 1
        || beams_layer > 1
        || intensity_layer > 1
        || hotspots_layer > 1) {
        set_error(error, "malformed layer settings");
        return std::nullopt;
    }

    scene.layers = {
        fixtures_layer != 0,
        beams_layer != 0,
        intensity_layer != 0,
        hotspots_layer != 0
    };

    std::uint64_t columns = 0;
    std::uint64_t rows = 0;
    if (!(input >> tag
          >> scene.grid.min_x
          >> scene.grid.min_y
          >> scene.grid.max_x
          >> scene.grid.max_y
          >> columns
          >> rows)
        || tag != "GRID"
        || columns > kMaxGridDimension
        || rows > kMaxGridDimension
        || columns > std::numeric_limits<std::size_t>::max()
        || rows > std::numeric_limits<std::size_t>::max()) {
        set_error(error, "malformed grid settings");
        return std::nullopt;
    }
    scene.grid.columns = static_cast<std::size_t>(columns);
    scene.grid.rows = static_cast<std::size_t>(rows);

    if (!(input >> tag
          >> scene.falloff_power
          >> scene.hotspot_threshold)
        || tag != "SETTINGS") {
        set_error(error, "malformed overlay settings");
        return std::nullopt;
    }

    std::uint64_t fixture_count = 0;
    if (!(input >> tag >> fixture_count)
        || tag != "FIXTURES"
        || fixture_count > kMaxFixtures) {
        set_error(error, "malformed fixture count");
        return std::nullopt;
    }

    scene.fixtures.reserve(static_cast<std::size_t>(fixture_count));
    for (std::uint64_t index = 0; index < fixture_count; ++index) {
        Fixture fixture;
        if (!(input >> tag
              >> fixture.id
              >> fixture.x
              >> fixture.y
              >> fixture.height
              >> fixture.pan_degrees
              >> fixture.tilt_degrees
              >> fixture.zoom_degrees
              >> fixture.intensity)
            || tag != "FIXTURE") {
            set_error(error, "malformed fixture record");
            return std::nullopt;
        }
        scene.fixtures.push_back(fixture);
    }

    std::string trailing;
    if (input >> trailing) {
        set_error(error, "unexpected trailing data");
        return std::nullopt;
    }

    if (!validate(scene, error)) {
        return std::nullopt;
    }
    return scene;
}

} // namespace lumen::beam2d

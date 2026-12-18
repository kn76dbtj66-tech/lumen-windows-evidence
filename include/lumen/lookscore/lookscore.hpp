#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace lumen::lookscore {

// Pure, deterministic virtual-view scoring. Intensities and RGB channels use
// [0, 1]. This API only returns advice; it never changes a look or actuates output.
struct Vec3 {
    double x{0.0};
    double y{0.0};
    double z{0.0};
};

struct Color {
    double r{1.0};
    double g{1.0};
    double b{1.0};
};

struct Fixture {
    std::string id;
    Vec3 position;
    Vec3 target;
    Color color;
    double intensity{0.0};
    double safety_cap{1.0};
    double beam_angle_degrees{25.0};
    bool enabled{true};
};

struct Viewpoint {
    Vec3 position{0.0, 2.0, 10.0};
    Vec3 look_at{0.0, 0.0, 0.0};
    Vec3 up{0.0, 1.0, 0.0};
    double horizontal_fov_degrees{90.0};
    double vertical_fov_degrees{60.0};
    double max_distance{100.0};
};

struct Options {
    std::size_t coverage_columns{7};
    std::size_t coverage_rows{5};
    double preferred_intensity{0.55};
    std::size_t maximum_suggestions{5};
};

struct FixtureContribution {
    std::string fixture_id;
    bool visible{false};
    double visibility{0.0};
    double screen_x{0.0};  // normalized to [-1, 1]
    double screen_y{0.0};  // normalized to [-1, 1]
    double evaluated_intensity{0.0};  // after the fixture's safety cap
    double energy_share_percent{0.0};
    double contribution_points{0.0};  // proportional allocation of total score
};

struct Suggestion {
    std::size_t rank{0};
    std::string fixture_id;
    std::string reason;
    double priority{0.0};  // [0, 1], higher ranks first
    double current_intensity{0.0};
    double recommended_intensity_cap{0.0};  // always <= current and safety cap
};

struct Score {
    bool has_data{false};
    double total{0.0};
    double composition{0.0};
    double coverage{0.0};
    double visibility{0.0};
    double color_harmony{0.0};
    double color_contrast{0.0};
    double intensity_balance{0.0};
    std::vector<FixtureContribution> fixtures;
    std::vector<Suggestion> suggestions;
};

// Every component and total is in [0, 100]. Inputs are treated as values, not
// commands. Suggestions only recommend lower intensity caps and are advisory.
[[nodiscard]] Score score(const std::vector<Fixture>& fixtures,
                          const Viewpoint& viewpoint,
                          const Options& options = {});

}  // namespace lumen::lookscore

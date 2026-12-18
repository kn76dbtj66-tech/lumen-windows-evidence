#include "lumen/lookscore/lookscore.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>

namespace lumen::lookscore {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kEpsilon = 1.0e-9;

struct Projection {
    bool in_view{false};
    double visibility{0.0};
    double x{0.0};
    double y{0.0};
};

struct EvaluatedFixture {
    const Fixture* source{nullptr};
    double raw_intensity{0.0};
    double cap{0.0};
    double intensity{0.0};
    double luminance{0.0};
    double saturation{0.0};
    double hue{0.0};
    Projection projection;
};

[[nodiscard]] double finite_or(double value, double fallback) {
    return std::isfinite(value) ? value : fallback;
}

[[nodiscard]] double clamp01(double value) {
    return std::clamp(finite_or(value, 0.0), 0.0, 1.0);
}

[[nodiscard]] Vec3 clean(Vec3 value) {
    return {finite_or(value.x, 0.0), finite_or(value.y, 0.0),
            finite_or(value.z, 0.0)};
}

[[nodiscard]] Vec3 subtract(Vec3 a, Vec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

[[nodiscard]] Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z,
            a.x * b.y - a.y * b.x};
}

[[nodiscard]] double dot(Vec3 a, Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

[[nodiscard]] double length(Vec3 value) {
    return std::sqrt(std::max(0.0, dot(value, value)));
}

[[nodiscard]] Vec3 normalized(Vec3 value, Vec3 fallback) {
    const double magnitude = length(value);
    if (magnitude <= kEpsilon) {
        return fallback;
    }
    return {value.x / magnitude, value.y / magnitude, value.z / magnitude};
}

[[nodiscard]] double radians(double degrees) {
    return degrees * kPi / 180.0;
}

[[nodiscard]] double safe_fov(double degrees, double fallback) {
    return std::clamp(finite_or(degrees, fallback), 1.0, 179.0);
}

[[nodiscard]] Projection project_target(const Fixture& fixture,
                                        const Viewpoint& viewpoint,
                                        Vec3 right, Vec3 up, Vec3 forward,
                                        double tan_half_h,
                                        double tan_half_v,
                                        double max_distance) {
    Projection result;
    const Vec3 camera = clean(viewpoint.position);
    const Vec3 target = clean(fixture.target);
    const Vec3 relative = subtract(target, camera);
    const double distance = length(relative);
    const double depth = dot(relative, forward);

    if (distance <= kEpsilon || depth <= kEpsilon ||
        distance > max_distance) {
        return result;
    }

    result.x = dot(relative, right) / (depth * tan_half_h);
    result.y = dot(relative, up) / (depth * tan_half_v);
    if (!std::isfinite(result.x) || !std::isfinite(result.y)) {
        result.x = 0.0;
        result.y = 0.0;
        return result;
    }

    result.in_view = std::abs(result.x) <= 1.0 && std::abs(result.y) <= 1.0;
    if (!result.in_view) {
        return result;
    }

    const double edge_margin =
        std::min(1.0 - std::abs(result.x), 1.0 - std::abs(result.y));
    const double edge_factor = clamp01(0.65 + 0.7 * edge_margin);
    const double distance_factor =
        clamp01(1.0 - 0.3 * distance / max_distance);

    const Vec3 from_target_to_fixture =
        normalized(subtract(clean(fixture.position), target), forward);
    const Vec3 from_target_to_viewer =
        normalized(subtract(camera, target), forward);
    const double angle_factor =
        0.45 + 0.55 * std::abs(dot(from_target_to_fixture,
                                   from_target_to_viewer));

    result.visibility = clamp01(edge_factor * distance_factor * angle_factor);
    return result;
}

[[nodiscard]] double hue_distance(double a, double b) {
    const double difference = std::abs(a - b);
    return std::min(difference, 360.0 - difference);
}

void set_color_metrics(EvaluatedFixture& item, Color color) {
    const double r = clamp01(color.r);
    const double g = clamp01(color.g);
    const double b = clamp01(color.b);
    const double maximum = std::max({r, g, b});
    const double minimum = std::min({r, g, b});
    const double delta = maximum - minimum;

    item.luminance = 0.2126 * r + 0.7152 * g + 0.0722 * b;
    item.saturation = maximum <= kEpsilon ? 0.0 : delta / maximum;
    if (delta <= kEpsilon) {
        item.hue = 0.0;
    } else if (maximum == r) {
        item.hue = 60.0 * std::fmod((g - b) / delta + 6.0, 6.0);
    } else if (maximum == g) {
        item.hue = 60.0 * ((b - r) / delta + 2.0);
    } else {
        item.hue = 60.0 * ((r - g) / delta + 4.0);
    }
}

[[nodiscard]] double composition_score(
    const std::vector<EvaluatedFixture>& items, double total_visible_energy) {
    if (total_visible_energy <= kEpsilon) {
        return 0.0;
    }

    double weighted_x = 0.0;
    double weighted_y = 0.0;
    double min_x = 1.0;
    double max_x = -1.0;
    double min_y = 1.0;
    double max_y = -1.0;

    for (const auto& item : items) {
        const double weight = item.intensity * item.projection.visibility;
        if (weight <= 0.0) {
            continue;
        }
        weighted_x += weight * item.projection.x;
        weighted_y += weight * item.projection.y;
        min_x = std::min(min_x, item.projection.x);
        max_x = std::max(max_x, item.projection.x);
        min_y = std::min(min_y, item.projection.y);
        max_y = std::max(max_y, item.projection.y);
    }

    const double center_x = weighted_x / total_visible_energy;
    const double center_y = weighted_y / total_visible_energy;
    const double center_quality =
        std::exp(-1.8 * (center_x * center_x + center_y * center_y));
    const double extent = 0.5 * ((max_x - min_x) + (max_y - min_y));
    const double spread_quality = std::exp(-2.0 * std::abs(extent - 0.45));
    return 100.0 * clamp01(0.6 * center_quality + 0.4 * spread_quality);
}

[[nodiscard]] double coverage_score(
    const std::vector<EvaluatedFixture>& items,
    std::size_t columns, std::size_t rows, double tan_half_h,
    double tan_half_v, double visible_energy, double total_energy) {
    if (columns == 0 || rows == 0 || total_energy <= kEpsilon) {
        return 0.0;
    }

    const double cell_count =
        static_cast<double>(columns) * static_cast<double>(rows);
    double occupied_sum = 0.0;

    for (std::size_t row = 0; row < rows; ++row) {
        const double y = -1.0 + 2.0 * (static_cast<double>(row) + 0.5) /
                                    static_cast<double>(rows);
        for (std::size_t column = 0; column < columns; ++column) {
            const double x = -1.0 + 2.0 * (static_cast<double>(column) + 0.5) /
                                        static_cast<double>(columns);
            double influence = 0.0;
            for (const auto& item : items) {
                if (!item.projection.in_view || item.intensity <= 0.0) {
                    continue;
                }
                const double beam =
                    std::clamp(finite_or(item.source->beam_angle_degrees, 25.0),
                               1.0, 179.0);
                const double angular_radius =
                    std::tan(radians(beam * 0.5)) /
                    std::sqrt(tan_half_h * tan_half_v);
                const double sigma = std::clamp(angular_radius, 0.025, 0.65);
                const double dx = x - item.projection.x;
                const double dy = y - item.projection.y;
                const double distance_squared = dx * dx + dy * dy;
                const double energy =
                    item.intensity * item.projection.visibility;
                influence += energy *
                             std::exp(-distance_squared /
                                      (2.0 * sigma * sigma));
            }
            occupied_sum += 1.0 - std::exp(-influence);
        }
    }

    const double grid_coverage = occupied_sum / cell_count;
    const double visible_fraction = clamp01(visible_energy / total_energy);
    return 100.0 * clamp01(0.75 * grid_coverage + 0.25 * visible_fraction);
}

void score_colors(const std::vector<EvaluatedFixture>& items, Score& result) {
    double total_pair_weight = 0.0;
    double harmony_sum = 0.0;
    double contrast_sum = 0.0;

    for (std::size_t i = 0; i < items.size(); ++i) {
        const double energy_i =
            items[i].intensity * items[i].projection.visibility;
        if (energy_i <= 0.0) {
            continue;
        }
        for (std::size_t j = i + 1; j < items.size(); ++j) {
            const double energy_j =
                items[j].intensity * items[j].projection.visibility;
            const double pair_weight = energy_i * energy_j;
            if (pair_weight <= 0.0) {
                continue;
            }

            const double hue_mix =
                std::min(items[i].saturation, items[j].saturation);
            const double hue_gap = hue_distance(items[i].hue, items[j].hue);
            const double analogous = std::exp(-hue_gap / 75.0);
            const double complementary =
                0.85 * std::exp(-std::abs(hue_gap - 180.0) / 45.0);
            const double hue_harmony = std::max(analogous, complementary);
            const double luminance_gap =
                std::abs(items[i].luminance - items[j].luminance);

            const double harmony =
                hue_mix * hue_harmony + (1.0 - hue_mix) *
                                            (1.0 - 0.4 * luminance_gap);
            const double contrast =
                hue_mix * (hue_gap / 180.0) +
                (1.0 - hue_mix) * luminance_gap;

            harmony_sum += pair_weight * clamp01(harmony);
            contrast_sum += pair_weight * clamp01(contrast);
            total_pair_weight += pair_weight;
        }
    }

    if (total_pair_weight <= kEpsilon) {
        result.color_harmony = 50.0;
        result.color_contrast = 50.0;
        return;
    }

    result.color_harmony = 100.0 * clamp01(harmony_sum / total_pair_weight);
    result.color_contrast = 100.0 * clamp01(contrast_sum / total_pair_weight);
}

[[nodiscard]] double intensity_balance_score(
    const std::vector<EvaluatedFixture>& items, double preferred) {
    double sum = 0.0;
    double squared_sum = 0.0;
    double clipped_count = 0.0;
    double count = 0.0;

    for (const auto& item : items) {
        if (item.source == nullptr || !item.source->enabled) {
            continue;
        }
        const double value = item.intensity;
        sum += value;
        squared_sum += value * value;
        clipped_count += value >= 0.99 ? 1.0 : 0.0;
        count += 1.0;
    }

    if (count <= 0.0) {
        return 0.0;
    }

    const double mean = sum / count;
    const double variance =
        std::max(0.0, squared_sum / count - mean * mean);
    const double deviation = std::sqrt(variance);
    const double level_quality = clamp01(mean / preferred);
    const double uniformity = 1.0 - clamp01(deviation / 0.5);
    const double headroom = 1.0 - 0.35 * (clipped_count / count);
    return 100.0 *
           clamp01((0.55 * level_quality + 0.45 * uniformity) * headroom);
}

void make_suggestions(const std::vector<EvaluatedFixture>& items,
                     const Options& options, Score& result) {
    for (const auto& item : items) {
        if (item.source == nullptr || !item.source->enabled ||
            item.raw_intensity <= 0.0) {
            continue;
        }

        const double cap_pressure =
            item.raw_intensity > item.cap + kEpsilon ? 1.0 : 0.0;
        const double visibility_pressure =
            1.0 - item.projection.visibility;
        const double intensity_pressure =
            clamp01((item.intensity - options.preferred_intensity) /
                    std::max(0.01, 1.0 - options.preferred_intensity));
        const double priority =
            std::max({cap_pressure, visibility_pressure, intensity_pressure});
        if (priority <= 0.18 || item.raw_intensity < 0.1) {
            continue;
        }

        double recommendation = item.raw_intensity;
        std::string reason;
        if (item.raw_intensity > item.cap + kEpsilon) {
            recommendation = item.cap;
            reason = "Tighten the fixture intensity to its existing safety cap.";
        } else {
            recommendation = item.raw_intensity * (1.0 - 0.15 * priority);
            reason = item.projection.visibility < 0.5
                         ? "Reduce intensity for a target with low virtual-view visibility."
                         : "Reduce intensity to ease imbalance or excess brightness.";
        }

        recommendation = std::clamp(recommendation, 0.0,
                                    std::min(item.raw_intensity, item.cap));
        if (recommendation >= item.raw_intensity - kEpsilon) {
            continue;
        }

        result.suggestions.push_back(
            {0, item.source->id, std::move(reason), clamp01(priority),
             item.raw_intensity, recommendation});
    }

    std::stable_sort(result.suggestions.begin(), result.suggestions.end(),
                     [](const Suggestion& a, const Suggestion& b) {
                         if (a.priority != b.priority) {
                             return a.priority > b.priority;
                         }
                         return a.fixture_id < b.fixture_id;
                     });

    if (result.suggestions.size() > options.maximum_suggestions) {
        result.suggestions.resize(options.maximum_suggestions);
    }
    for (std::size_t index = 0; index < result.suggestions.size(); ++index) {
        result.suggestions[index].rank = index + 1;
    }
}

}  // namespace

Score score(const std::vector<Fixture>& fixtures, const Viewpoint& viewpoint,
            const Options& options) {
    Score result;
    result.fixtures.reserve(fixtures.size());

    const Vec3 camera = clean(viewpoint.position);
    const Vec3 forward = normalized(subtract(clean(viewpoint.look_at), camera),
                                    {0.0, 0.0, -1.0});
    Vec3 right = normalized(cross(forward, clean(viewpoint.up)), {1.0, 0.0, 0.0});
    if (std::abs(dot(right, forward)) > 0.99) {
        right = normalized(cross(forward, {0.0, 0.0, 1.0}), {1.0, 0.0, 0.0});
    }
    const Vec3 up = normalized(cross(right, forward), {0.0, 1.0, 0.0});

    const double horizontal_fov =
        safe_fov(viewpoint.horizontal_fov_degrees, 90.0);
    const double vertical_fov =
        safe_fov(viewpoint.vertical_fov_degrees, 60.0);
    const double tan_half_h = std::max(kEpsilon, std::tan(radians(horizontal_fov * 0.5)));
    const double tan_half_v = std::max(kEpsilon, std::tan(radians(vertical_fov * 0.5)));
    const double max_distance =
        std::max(0.01, finite_or(viewpoint.max_distance, 100.0));
    const double preferred =
        std::clamp(finite_or(options.preferred_intensity, 0.55), 0.01, 0.99);

    std::vector<EvaluatedFixture> evaluated;
    evaluated.reserve(fixtures.size());
    double total_energy = 0.0;
    double visible_energy = 0.0;

    for (const auto& fixture : fixtures) {
        EvaluatedFixture item;
        item.source = &fixture;
        item.raw_intensity =
            std::max(0.0, finite_or(fixture.intensity, 0.0));
        item.cap = clamp01(fixture.safety_cap);
        item.intensity = fixture.enabled
                             ? std::min({item.raw_intensity, item.cap, 1.0})
                             : 0.0;
        item.projection = project_target(fixture, viewpoint, right, up, forward,
                                         tan_half_h, tan_half_v, max_distance);
        set_color_metrics(item, fixture.color);

        total_energy += item.intensity;
        visible_energy += item.intensity * item.projection.visibility;
        evaluated.push_back(item);
    }

    result.has_data = total_energy > kEpsilon;
    if (!result.has_data) {
        result.fixtures.resize(fixtures.size());
        for (std::size_t i = 0; i < fixtures.size(); ++i) {
            result.fixtures[i].fixture_id = fixtures[i].id;
        }
        return result;
    }

    result.composition = composition_score(evaluated, visible_energy);
    result.coverage =
        coverage_score(evaluated, options.coverage_columns,
                       options.coverage_rows, tan_half_h, tan_half_v,
                       visible_energy, total_energy);
    result.visibility = 100.0 * clamp01(visible_energy / total_energy);
    score_colors(evaluated, result);
    result.intensity_balance = intensity_balance_score(evaluated, preferred);

    result.total = 0.20 * result.composition + 0.20 * result.coverage +
                  0.20 * result.visibility + 0.15 * result.color_harmony +
                  0.10 * result.color_contrast +
                  0.15 * result.intensity_balance;

    for (const auto& item : evaluated) {
        FixtureContribution contribution;
        contribution.fixture_id = item.source->id;
        contribution.visible = item.projection.in_view;
        contribution.visibility = item.projection.visibility;
        contribution.screen_x = item.projection.x;
        contribution.screen_y = item.projection.y;
        contribution.evaluated_intensity = item.intensity;
        const double energy = item.intensity * item.projection.visibility;
        contribution.energy_share_percent =
            visible_energy > kEpsilon ? 100.0 * energy / visible_energy : 0.0;
        contribution.contribution_points =
            result.total * contribution.energy_share_percent / 100.0;
        result.fixtures.push_back(std::move(contribution));
    }

    make_suggestions(evaluated, Options{options.coverage_columns,
                                        options.coverage_rows, preferred,
                                        options.maximum_suggestions},
                     result);
    return result;
}

}  // namespace lumen::lookscore

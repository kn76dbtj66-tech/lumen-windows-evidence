#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::venue {

enum class Zone : std::uint8_t {
    stage = 0,
    audience = 1,
    foh = 2
};

enum class ScenePreset : std::uint8_t {
    intermission = 0,
    preset = 1,
    show = 2
};

struct DaylightPoint {
    int minute_of_day{0};
    double level{0.0};
};

struct HouseLightGroup {
    std::string id;
    Zone zone{Zone::stage};
    double level{0.0};
    double egress_minimum{0.0};

    // Indexed by ScenePreset: intermission, preset, show.
    std::array<double, 3> scene_levels{{0.0, 0.0, 0.0}};
};

class Venue {
public:
    bool add_group(const HouseLightGroup& group);
    bool set_group_level(std::string_view id, double level);
    bool apply_scene(ScenePreset scene);

    bool set_daylight_schedule(std::vector<DaylightPoint> schedule);
    double ambient_daylight(int minute_of_day) const noexcept;

    // Raises every group to full. Clearing the override never dims lights.
    void emergency_house_full() noexcept;
    void clear_emergency() noexcept;
    bool emergency_active() const noexcept;

    const std::vector<HouseLightGroup>& groups() const noexcept;
    const std::vector<DaylightPoint>& daylight_schedule() const noexcept;

    // Canonical, dependency-free LUMEN_VENUE version 1 text format.
    std::string encode() const;

    // On failure, out is left unchanged.
    static bool decode(std::string_view encoded, Venue& out);

    static std::string_view zone_name(Zone zone) noexcept;

private:
    std::vector<HouseLightGroup> groups_;
    std::vector<DaylightPoint> daylight_schedule_;
    bool emergency_active_{false};
};

} // namespace lumen::venue

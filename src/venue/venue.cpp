#include "lumen/venue/venue.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <utility>

namespace lumen::venue {
namespace {

constexpr std::size_t kMaxGroups = 4096;
constexpr std::size_t kMinutesPerDay = 1440;

bool valid_level(double value) noexcept {
    return std::isfinite(value) && value >= 0.0 && value <= 1.0;
}

double normalized_zero(double value) noexcept {
    return value == 0.0 ? 0.0 : value;
}

bool valid_zone(Zone zone) noexcept {
    switch (zone) {
    case Zone::stage:
    case Zone::audience:
    case Zone::foh:
        return true;
    }
    return false;
}

bool valid_id(std::string_view id) noexcept {
    if (id.empty() || id.size() > 128) {
        return false;
    }

    for (const char raw : id) {
        const auto value = static_cast<unsigned char>(raw);
        if (value < 0x20U || value == 0x7fU) {
            return false;
        }
    }
    return true;
}

bool valid_group(const HouseLightGroup& group) noexcept {
    if (!valid_id(group.id) || !valid_zone(group.zone) ||
        !valid_level(group.level) || !valid_level(group.egress_minimum) ||
        group.level < group.egress_minimum) {
        return false;
    }

    for (const double level : group.scene_levels) {
        if (!valid_level(level) || level < group.egress_minimum) {
            return false;
        }
    }
    return true;
}

int scene_index(ScenePreset scene) noexcept {
    switch (scene) {
    case ScenePreset::intermission:
        return 0;
    case ScenePreset::preset:
        return 1;
    case ScenePreset::show:
        return 2;
    }
    return -1;
}

char hex_digit(unsigned int value) noexcept {
    constexpr char digits[] = "0123456789abcdef";
    return digits[value & 0x0fU];
}

std::string encode_id(std::string_view id) {
    std::string result;
    result.reserve(id.size() * 2);
    for (const char raw : id) {
        const auto value = static_cast<unsigned char>(raw);
        result.push_back(hex_digit(value >> 4U));
        result.push_back(hex_digit(value));
    }
    return result;
}

int hex_value(char value) noexcept {
    if (value >= '0' && value <= '9') {
        return value - '0';
    }
    if (value >= 'a' && value <= 'f') {
        return value - 'a' + 10;
    }
    if (value >= 'A' && value <= 'F') {
        return value - 'A' + 10;
    }
    return -1;
}

bool decode_id(std::string_view encoded, std::string& id) {
    if (encoded.empty() || encoded.size() > 256 || encoded.size() % 2 != 0) {
        return false;
    }

    std::string result;
    result.reserve(encoded.size() / 2);
    for (std::size_t index = 0; index < encoded.size(); index += 2) {
        const int high = hex_value(encoded[index]);
        const int low = hex_value(encoded[index + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        result.push_back(static_cast<char>((high << 4) | low));
    }

    if (!valid_id(result)) {
        return false;
    }
    id = std::move(result);
    return true;
}

bool parse_zone(int value, Zone& zone) noexcept {
    switch (value) {
    case 0:
        zone = Zone::stage;
        return true;
    case 1:
        zone = Zone::audience;
        return true;
    case 2:
        zone = Zone::foh;
        return true;
    default:
        return false;
    }
}

} // namespace

bool Venue::add_group(const HouseLightGroup& group) {
    if (groups_.size() >= kMaxGroups || !valid_group(group)) {
        return false;
    }

    const auto duplicate = std::find_if(
        groups_.begin(), groups_.end(),
        [&group](const HouseLightGroup& existing) {
            return existing.id == group.id;
        });
    if (duplicate != groups_.end()) {
        return false;
    }

    HouseLightGroup normalized = group;
    normalized.level = normalized_zero(normalized.level);
    normalized.egress_minimum = normalized_zero(normalized.egress_minimum);
    for (double& level : normalized.scene_levels) {
        level = normalized_zero(level);
    }
    if (emergency_active_) {
        normalized.level = 1.0;
    }

    groups_.push_back(std::move(normalized));
    return true;
}

bool Venue::set_group_level(std::string_view id, double level) {
    if (!valid_level(level)) {
        return false;
    }
    if (emergency_active_ && level < 1.0) {
        return false;
    }

    const auto group = std::find_if(
        groups_.begin(), groups_.end(),
        [id](const HouseLightGroup& candidate) {
            return candidate.id == id;
        });
    if (group == groups_.end() || level < group->egress_minimum) {
        return false;
    }

    group->level = normalized_zero(level);
    return true;
}

bool Venue::apply_scene(ScenePreset scene) {
    const int index = scene_index(scene);
    if (index < 0) {
        return false;
    }

    for (HouseLightGroup& group : groups_) {
        const double requested = group.scene_levels[static_cast<std::size_t>(index)];
        group.level = emergency_active_ ? 1.0 : requested;
        if (group.level < group.egress_minimum) {
            group.level = group.egress_minimum;
        }
    }
    return true;
}

bool Venue::set_daylight_schedule(std::vector<DaylightPoint> schedule) {
    if (schedule.size() > kMinutesPerDay) {
        return false;
    }

    int previous_minute = -1;
    for (DaylightPoint& point : schedule) {
        if (point.minute_of_day < 0 ||
            point.minute_of_day >= static_cast<int>(kMinutesPerDay) ||
            point.minute_of_day <= previous_minute ||
            !valid_level(point.level)) {
            return false;
        }
        point.level = normalized_zero(point.level);
        previous_minute = point.minute_of_day;
    }

    daylight_schedule_ = std::move(schedule);
    return true;
}

double Venue::ambient_daylight(int minute_of_day) const noexcept {
    if (daylight_schedule_.empty()) {
        return 0.0;
    }
    if (daylight_schedule_.size() == 1) {
        return daylight_schedule_.front().level;
    }

    int minute = minute_of_day % static_cast<int>(kMinutesPerDay);
    if (minute < 0) {
        minute += static_cast<int>(kMinutesPerDay);
    }

    const auto right = std::lower_bound(
        daylight_schedule_.begin(), daylight_schedule_.end(), minute,
        [](const DaylightPoint& point, int target) {
            return point.minute_of_day < target;
        });

    if (right != daylight_schedule_.end() &&
        right->minute_of_day == minute) {
        return right->level;
    }

    const DaylightPoint* left_point = nullptr;
    const DaylightPoint* right_point = nullptr;
    int left_minute = 0;
    int right_minute = 0;
    int target_minute = minute;

    if (right == daylight_schedule_.begin()) {
        left_point = &daylight_schedule_.back();
        right_point = &daylight_schedule_.front();
        left_minute = left_point->minute_of_day -
                      static_cast<int>(kMinutesPerDay);
        right_minute = right_point->minute_of_day;
    } else if (right == daylight_schedule_.end()) {
        left_point = &daylight_schedule_.back();
        right_point = &daylight_schedule_.front();
        left_minute = left_point->minute_of_day;
        right_minute = right_point->minute_of_day +
                       static_cast<int>(kMinutesPerDay);
        if (target_minute < left_minute) {
            target_minute += static_cast<int>(kMinutesPerDay);
        }
    } else {
        left_point = &*(right - 1);
        right_point = &*right;
        left_minute = left_point->minute_of_day;
        right_minute = right_point->minute_of_day;
    }

    const double fraction =
        static_cast<double>(target_minute - left_minute) /
        static_cast<double>(right_minute - left_minute);
    return left_point->level +
           fraction * (right_point->level - left_point->level);
}

void Venue::emergency_house_full() noexcept {
    emergency_active_ = true;
    for (HouseLightGroup& group : groups_) {
        group.level = 1.0;
    }
}

void Venue::clear_emergency() noexcept {
    emergency_active_ = false;
}

bool Venue::emergency_active() const noexcept {
    return emergency_active_;
}

const std::vector<HouseLightGroup>& Venue::groups() const noexcept {
    return groups_;
}

const std::vector<DaylightPoint>& Venue::daylight_schedule() const noexcept {
    return daylight_schedule_;
}

std::string Venue::encode() const {
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << std::setprecision(std::numeric_limits<double>::max_digits10);

    output << "LUMEN_VENUE 1\n";
    output << "EMERGENCY " << (emergency_active_ ? 1 : 0) << '\n';
    output << "GROUPS " << groups_.size() << '\n';
    for (const HouseLightGroup& group : groups_) {
        output << static_cast<int>(group.zone) << ' '
               << encode_id(group.id) << ' '
               << group.level << ' '
               << group.egress_minimum;
        for (const double level : group.scene_levels) {
            output << ' ' << level;
        }
        output << '\n';
    }

    output << "DAYLIGHT " << daylight_schedule_.size() << '\n';
    for (const DaylightPoint& point : daylight_schedule_) {
        output << point.minute_of_day << ' ' << point.level << '\n';
    }
    output << "END\n";
    return output.str();
}

bool Venue::decode(std::string_view encoded, Venue& out) {
    std::istringstream input{std::string(encoded)};
    input.imbue(std::locale::classic());

    std::string marker;
    int version = 0;
    if (!(input >> marker >> version) ||
        marker != "LUMEN_VENUE" || version != 1) {
        return false;
    }

    int emergency_value = 0;
    std::size_t group_count = 0;
    if (!(input >> marker >> emergency_value) ||
        marker != "EMERGENCY" ||
        (emergency_value != 0 && emergency_value != 1)) {
        return false;
    }
    if (!(input >> marker >> group_count) ||
        marker != "GROUPS" || group_count > kMaxGroups) {
        return false;
    }

    Venue candidate;
    for (std::size_t index = 0; index < group_count; ++index) {
        int zone_value = 0;
        std::string encoded_group_id;
        HouseLightGroup group;
        if (!(input >> zone_value >> encoded_group_id >>
              group.level >> group.egress_minimum >>
              group.scene_levels[0] >> group.scene_levels[1] >>
              group.scene_levels[2])) {
            return false;
        }
        if (!parse_zone(zone_value, group.zone) ||
            !decode_id(encoded_group_id, group.id) ||
            !candidate.add_group(group)) {
            return false;
        }
    }

    std::size_t daylight_count = 0;
    if (!(input >> marker >> daylight_count) ||
        marker != "DAYLIGHT" || daylight_count > kMinutesPerDay) {
        return false;
    }

    std::vector<DaylightPoint> schedule;
    schedule.reserve(daylight_count);
    for (std::size_t index = 0; index < daylight_count; ++index) {
        DaylightPoint point;
        if (!(input >> point.minute_of_day >> point.level)) {
            return false;
        }
        schedule.push_back(point);
    }
    if (!candidate.set_daylight_schedule(std::move(schedule))) {
        return false;
    }

    if (!(input >> marker) || marker != "END") {
        return false;
    }
    std::string trailing_token;
    if (input >> trailing_token) {
        return false;
    }

    if (emergency_value == 1) {
        for (const HouseLightGroup& group : candidate.groups_) {
            if (group.level != 1.0) {
                return false;
            }
        }
        candidate.emergency_house_full();
    }

    out = std::move(candidate);
    return true;
}

std::string_view Venue::zone_name(Zone zone) noexcept {
    switch (zone) {
    case Zone::stage:
        return "stage";
    case Zone::audience:
        return "audience";
    case Zone::foh:
        return "foh";
    }
    return "unknown";
}

} // namespace lumen::venue

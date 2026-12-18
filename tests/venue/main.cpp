#include "lumen/venue/venue.hpp"

#include <iostream>
#include <string>
#include <vector>

namespace {

int checks = 0;
int passed = 0;

#define CHECK(expression)                                                   \
    do {                                                                    \
        ++checks;                                                           \
        if (expression) {                                                   \
            ++passed;                                                       \
        } else {                                                            \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression       \
                      << '\n';                                              \
        }                                                                   \
    } while (false)

} // namespace

int main() {
    using lumen::venue::DaylightPoint;
    using lumen::venue::HouseLightGroup;
    using lumen::venue::ScenePreset;
    using lumen::venue::Venue;
    using lumen::venue::Zone;

    Venue venue;
    CHECK(venue.groups().empty());
    CHECK(Venue::zone_name(Zone::stage) == "stage");
    CHECK(Venue::zone_name(Zone::audience) == "audience");
    CHECK(Venue::zone_name(Zone::foh) == "foh");
    CHECK(venue.ambient_daylight(360) == 0.0);

    HouseLightGroup stage{
        "stage-main", Zone::stage, 0.4, 0.2, {{0.6, 0.4, 0.2}}};
    HouseLightGroup audience{
        "audience-main", Zone::audience, 0.3, 0.1, {{0.4, 0.2, 0.1}}};

    CHECK(venue.add_group(stage));
    CHECK(venue.add_group(audience));
    CHECK(!venue.add_group(stage));
    CHECK(!venue.set_group_level("stage-main", 0.1));
    CHECK(!venue.set_group_level("missing", 0.5));
    CHECK(venue.set_group_level("stage-main", 0.45));
    CHECK(venue.groups()[0].level == 0.45);

    const std::vector<DaylightPoint> daylight{
        {0, 0.0}, {720, 0.6}, {1200, 0.2}};
    CHECK(venue.set_daylight_schedule(daylight));
    CHECK(venue.ambient_daylight(0) == 0.0);
    CHECK(venue.ambient_daylight(360) == 0.3);
    CHECK(venue.ambient_daylight(960) == 0.4);
    CHECK(venue.ambient_daylight(1320) == 0.1);
    CHECK(venue.ambient_daylight(-120) == 0.1); // coordinator fix: wraps to 1320

    const std::vector<DaylightPoint> invalid_daylight{
        {100, 0.2}, {100, 0.5}};
    CHECK(!venue.set_daylight_schedule(invalid_daylight));
    CHECK(venue.ambient_daylight(360) == 0.3);

    CHECK(venue.apply_scene(ScenePreset::show));
    CHECK(venue.groups()[0].level == 0.2);
    CHECK(venue.groups()[1].level == 0.1);
    CHECK(venue.groups()[0].level >= venue.groups()[0].egress_minimum);
    CHECK(venue.apply_scene(ScenePreset::intermission));
    CHECK(venue.groups()[0].level == 0.6);

    venue.emergency_house_full();
    CHECK(venue.emergency_active());
    CHECK(venue.groups()[0].level == 1.0);
    CHECK(venue.groups()[1].level == 1.0);
    CHECK(!venue.set_group_level("stage-main", 0.9));
    CHECK(venue.set_group_level("stage-main", 1.0));
    CHECK(venue.apply_scene(ScenePreset::show));
    CHECK(venue.groups()[0].level == 1.0);

    venue.clear_emergency();
    CHECK(!venue.emergency_active());
    CHECK(venue.groups()[0].level == 1.0);
    CHECK(venue.apply_scene(ScenePreset::preset));
    CHECK(venue.groups()[0].level == 0.4);

    const std::string encoded = venue.encode();
    Venue decoded;
    CHECK(Venue::decode(encoded, decoded));
    CHECK(decoded.encode() == encoded);
    CHECK(decoded.groups().size() == 2);
    CHECK(decoded.daylight_schedule().size() == 3);

    venue.emergency_house_full();
    const std::string emergency_encoded = venue.encode();
    Venue emergency_decoded;
    CHECK(Venue::decode(emergency_encoded, emergency_decoded));
    CHECK(emergency_decoded.emergency_active());
    CHECK(emergency_decoded.groups()[0].level == 1.0);

    const std::string malformed = encoded + "unexpected\n";
    CHECK(!Venue::decode(malformed, emergency_decoded));
    CHECK(emergency_decoded.encode() == emergency_encoded);

    std::string bad_version = encoded;
    bad_version.replace(12, 1, "2");
    CHECK(!Venue::decode(bad_version, decoded));

    if (passed == checks) {
        std::cout << "CHECK PASS " << passed << '/' << checks << '\n';
        return 0;
    }

    std::cout << "CHECK FAIL " << passed << '/' << checks << '\n';
    return 1;
}

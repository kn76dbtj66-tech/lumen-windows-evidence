#include "lumen/venuedata/venuedata.hpp"

#include <iostream>
#include <string>
#include <utility>

using namespace lumen::venuedata;

namespace {

Venue sample_venue() {
    Venue venue;
    venue.id = "hall-a";
    venue.name = "Grand Chief Hall";
    venue.profile.name = "Photon% Profile";
    venue.profile.coordinate_system = "right-handed-z-up";
    venue.profile.units_per_meter = 1.0;
    venue.profile.mirrored_x = true;
    venue.width_m = 24.0;
    venue.depth_m = 18.0;
    venue.height_m = 12.0;
    venue.notes = "Line one\nPipe | and percent %";
    venue.zones.push_back(
        {"stage-1", "Main Stage", "performance", 4.0, 2.0, 0.0, 16.0, 8.0, 8.0});
    return venue;
}

}  // namespace

int main() {
    int total = 0;
    int passed = 0;
    const auto check = [&total, &passed](bool condition, const char* label) {
        ++total;
        if (condition) {
            ++passed;
        } else {
            std::cerr << "FAIL: " << label << '\n';
        }
    };

    Venue venue = sample_venue();
    std::string error;
    check(validate(venue, &error), "valid venue");

    const auto profile_text = encode_profile(venue.profile, &error);
    check(profile_text.has_value(), "encode profile");
    VenueProfile decoded_profile;
    check(profile_text && decode_profile(*profile_text, decoded_profile, &error),
          "decode profile");
    check(decoded_profile == venue.profile, "profile round trip");

    VenueProfile unchanged_profile{"Keep", "local-z-up", 2.0, false};
    const auto old_profile = unchanged_profile;
    check(!decode_profile("invalid", unchanged_profile, &error) &&
              unchanged_profile == old_profile,
          "profile decode is transactional");

    const auto venue_text = export_venue(venue, &error);
    check(venue_text.has_value(), "export venue");
    Venue imported;
    check(venue_text && import_venue(*venue_text, imported, &error), "import venue");
    check(imported == venue, "venue round trip");

    Venue unchanged_venue = sample_venue();
    const auto old_venue = unchanged_venue;
    check(!import_venue("invalid", unchanged_venue, &error) &&
              unchanged_venue == old_venue,
          "venue import is transactional");

    Venue invalid = venue;
    invalid.zones.front().x_m = 23.0;
    check(!validate(invalid, &error), "reject out-of-bounds zone");

    VenueRegistry registry;
    check(registry.add(venue, &error), "registry add");
    Venue second = sample_venue();
    second.id = "hall-b";
    second.name = "Workshop";
    second.width_m = 40.0;
    second.zones.front().width_m = 16.0;
    check(registry.add(second, &error), "registry second add");
    check(!registry.add(venue, &error), "reject duplicate venue id");
    check(registry.size() == 2, "registry size");
    check(registry.find("hall-a") != nullptr, "registry find");

    SearchOptions query;
    query.query = "CHIEF";
    const auto matches = registry.search(query);
    check(matches.size() == 1 && matches.front().id == "hall-a",
          "case-insensitive search");

    SearchOptions dimensions;
    dimensions.width_m.minimum = 20.0;
    dimensions.sort_by = SortField::Width;
    dimensions.descending = true;
    const auto sorted = registry.search(dimensions);
    check(sorted.size() == 2 && sorted[0].id == "hall-b" &&
              sorted[1].id == "hall-a",
          "range filter and descending sort");

    SearchOptions impossible;
    impossible.height_m.minimum = 20.0;
    check(registry.search(impossible).empty(), "dimension filter");
    check(registry.erase("hall-b") && registry.size() == 1, "registry erase");

    TemplateLibrary templates;
    const auto presets = built_in_presets();
    check(presets.size() == 3, "built-in preset count");
    bool added_all = true;
    for (const auto& preset : presets) {
        added_all = templates.add(preset, &error) && added_all;
    }
    check(added_all && templates.size() == 3, "register presets");
    const auto instantiated =
        templates.instantiate("theatre", "hall-new", "New Hall", &error);
    check(instantiated.has_value(), "instantiate template");
    check(instantiated && instantiated->id == "hall-new" &&
              instantiated->name == "New Hall" &&
              instantiated->zones.size() == 2,
          "template identity and geometry");

    if (passed == total) {
        std::cout << "CHECK PASS " << passed << '/' << total << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << passed << '/' << total << '\n';
    return 1;
}

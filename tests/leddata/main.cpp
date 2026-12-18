#include "lumen/leddata/leddata.hpp"

#include <algorithm>
#include <iostream>
#include <string>
#include <string_view>

using namespace lumen::leddata;

int main()
{
    int checks = 0;
    int failures = 0;
#define CHECK(condition)                                                     \
    do {                                                                     \
        ++checks;                                                            \
        if (!(condition)) {                                                  \
            ++failures;                                                      \
            std::cerr << "CHECK FAIL: " << #condition << '\n';               \
        }                                                                    \
    } while (false)

    const Wall west{
        "west", "Main Hall % West", 1920U, 1080U, 3000.0, 1700.0, "Nova"};
    const Wall east{
        "east", "Main Hall East", 1280U, 720U, 2000.0, 1125.0, "Brompton"};
    const Wall lobby{
        "lobby", "Lobby", 640U, 480U, 1200.0, 900.0, "Nova"};

    std::string error;
    CHECK(validate(west, &error));
    CHECK(error.empty());

    Wall invalid_wall = west;
    invalid_wall.pixel_width = 0U;
    CHECK(!validate(invalid_wall, &error));
    CHECK(!error.empty());

    WallRegistry registry;
    CHECK(registry.upsert(west, &error));
    CHECK(registry.upsert(east, &error));
    CHECK(registry.upsert(lobby, &error));
    CHECK(registry.find("west") != nullptr);
    CHECK(registry.list().size() == 3U);

    WallFilter filter;
    filter.text = "hAlL";
    filter.min_pixel_width = 1000U;
    const auto ascending = registry.search(filter, WallSort::pixel_width);
    CHECK(ascending.size() == 2U);
    CHECK(ascending[0].id == "east");
    CHECK(ascending[1].id == "west");

    const auto descending = registry.search(filter, WallSort::pixel_width, true);
    CHECK(descending.size() == 2U);
    CHECK(descending[0].id == "west");
    CHECK(descending[1].id == "east");

    const std::string_view erase_id = "lobby";
    CHECK(registry.erase(erase_id));
    CHECK(registry.find(erase_id) == nullptr);
    CHECK(!registry.erase("missing"));

    Profile profile;
    profile.id = "show-01";
    profile.name = "Studio % Wall";
    profile.refresh_hz = 60U;
    profile.bit_depth = 10U;
    profile.brightness = 0.75;
    profile.color_space = "Rec.2020";
    profile.walls = {east, west};
    CHECK(validate(profile, &error));

    const auto encoded = encode_profile(profile, &error);
    CHECK(encoded.has_value());
    CHECK(error.empty());

    Profile reordered = profile;
    std::reverse(reordered.walls.begin(), reordered.walls.end());
    const auto encoded_reordered = export_profile(reordered, &error);
    CHECK(encoded_reordered.has_value());
    if (encoded && encoded_reordered) {
        CHECK(*encoded == *encoded_reordered);
    }

    if (encoded) {
        const auto decoded = decode_profile(*encoded, &error);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->id == profile.id);
            CHECK(decoded->name == profile.name);
            CHECK(decoded->walls.size() == 2U);
            CHECK(decoded->walls[0].id == "east");
            CHECK(decoded->walls[1].id == "west");
            const auto imported = import_profile(*encoded, &error);
            CHECK(imported.has_value());
            if (imported) {
                CHECK(imported->brightness == profile.brightness);
                CHECK(imported->walls[1].name == west.name);
            }
        }
    }

    CHECK(!decode_profile("not a profile", &error).has_value());
    CHECK(!error.empty());

    TemplateRegistry templates;
    CHECK(templates.list().size() == 3U);
    CHECK(templates.find("indoor-sdr").has_value());
    const auto hdr = templates.instantiate(
        "broadcast-hdr", "venue-a", "Venue A", &error);
    CHECK(hdr.has_value());
    if (hdr) {
        CHECK(hdr->bit_depth == 10U);
        CHECK(hdr->color_space == "Rec.2020");
        CHECK(hdr->refresh_hz == 60U);
    }
    CHECK(!templates.instantiate(
        "missing", "id", "Name", &error).has_value());

    ProfileTemplate custom;
    custom.id = "custom";
    custom.name = "Custom";
    custom.defaults.refresh_hz = 120U;
    CHECK(templates.upsert(custom, &error));
    CHECK(templates.find("custom").has_value());
    CHECK(templates.erase(std::string_view("custom")));
    CHECK(!templates.find("custom").has_value());

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks << '\n';
    return 1;
#undef CHECK
}

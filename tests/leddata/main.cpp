#include "lumen/leddata/leddata.hpp"
#include "lumen/leddata/leddata_c.h"

#include <cstring>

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

    // C ABI handle behind the LeddataPanel bridge (Nova UI-core).
    CHECK(lumen_leddata_upsert_wall(nullptr, "x", "X", 1, 1, 1, 1, "") == 0);
    CHECK(lumen_leddata_state_json(nullptr, nullptr, 0) == 0);
    lumen_leddata* h = lumen_leddata_create();
    CHECK(h != nullptr);
    static char buf[262144];
    auto state = [&]() {
        return lumen_leddata_state_json(h, buf, int(sizeof(buf)))
            ? std::string(buf) : std::string();
    };
    auto has = [](const std::string& text, const char* sub) {
        return text.find(sub) != std::string::npos;
    };
    std::string st = state();
    CHECK(has(st, "\"wallCount\":1") && has(st, "\"templateCount\":3"));
    CHECK(has(st, "\"id\":\"main-wall\"") && has(st, "\"codecOk\":true"));
    CHECK(has(st, "\"txOff\":true"));
    CHECK(lumen_leddata_upsert_wall(
              h, "side-wall", "Side Wall", 1280, 720, 4000, 2250, "demo") == 1);
    CHECK(has(state(), "\"wallCount\":2"));
    // Invalid intents rejected by the core, state untouched.
    CHECK(lumen_leddata_upsert_wall(h, "bad", "Bad", 0, 720, 1, 1, "") == 0);
    CHECK(lumen_leddata_upsert_wall(h, "", "Bad", 10, 10, 1, 1, "") == 0);
    CHECK(std::strlen(lumen_leddata_last_error(h)) > 0);
    CHECK(has(state(), "\"wallCount\":2"));
    // Search/sort view from the core registry.
    CHECK(lumen_leddata_search(h, "side", 2, 0) == 1);
    st = state();
    CHECK(has(st, "\"shownWalls\":1") && has(st, "\"id\":\"side-wall\""));
    CHECK(lumen_leddata_search(h, "", 9, 0) == 0);
    CHECK(lumen_leddata_search(h, "", 0, 0) == 1);
    // Template instantiate + profile edit, core-validated.
    CHECK(lumen_leddata_instantiate_template(
              h, "broadcast-hdr", "show", "Broadcast HDR") == 1);
    st = state();
    CHECK(has(st, "\"bitDepth\":10") && has(st, "Rec.2020"));
    CHECK(has(st, "\"wallCount\":2"));  // registry walls kept
    CHECK(lumen_leddata_instantiate_template(h, "missing", "s", "S") == 0);
    CHECK(lumen_leddata_set_profile(h, 120, 12, 55, "sRGB") == 1);
    CHECK(has(state(), "\"refreshHz\":120"));
    CHECK(lumen_leddata_set_profile(h, 0, 12, 55, "sRGB") == 0);
    CHECK(lumen_leddata_set_profile(h, 120, 9, 55, "sRGB") == 0);
    CHECK(lumen_leddata_set_profile(h, 120, 12, 101, "sRGB") == 0);
    CHECK(has(state(), "\"refreshHz\":120"));
    // Snapshot round-trip (undo currency); failed decode keeps state.
    static char snap[262144];
    CHECK(lumen_leddata_encode(h, snap, int(sizeof(snap))) == 1);
    CHECK(lumen_leddata_erase_wall(h, "side-wall") == 1);
    CHECK(has(state(), "\"wallCount\":1"));
    CHECK(lumen_leddata_erase_wall(h, "side-wall") == 0);
    CHECK(lumen_leddata_decode(h, snap) == 1);
    st = state();
    CHECK(has(st, "\"wallCount\":2") && has(st, "\"refreshHz\":120"));
    CHECK(lumen_leddata_decode(h, "garbage") == 0);
    CHECK(has(state(), "\"wallCount\":2"));
    lumen_leddata_destroy(h);
    lumen_leddata_destroy(nullptr);

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks << '\n';
    return 1;
#undef CHECK
}

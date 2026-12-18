#include "lumen/playdata/playdata.hpp"

#include <iostream>
#include <string>

using namespace lumen::playdata;

int main() {
    int checks = 0;
    int passed = 0;

#define CHECK(condition) \
    do { \
        ++checks; \
        if (condition) { \
            ++passed; \
        } else { \
            std::cerr << "FAIL " << #condition << '\n'; \
        } \
    } while (false)

    Registry registry;
    CHECK(registry.upsert(
        {"fx-2", "Back", "profile-a", "", true, {{"mode", "cool"}}}));
    CHECK(registry.upsert(
        {"fx-1", "Front", "profile-a", "", true, {{"mode", "warm"}}}));
    CHECK(registry.upsert(
        {"fx-3", "Side", "profile-b", "", false, {{"mode", "warm"}}}));
    CHECK(registry.size() == 3);

    ExecutorQuery query;
    query.text = "WARM";
    query.profile_id = "profile-a";
    const auto found = search_executors(registry, query, ExecutorSort::Name);
    CHECK(found.size() == 1);
    CHECK(found.front().id == "fx-1");

    const auto descending = search_executors(
        registry, {}, ExecutorSort::Name, false);
    CHECK(descending.size() == 3);
    CHECK(descending.front().name == "Side");

    PresetLibrary presets;
    const Preset preset{
        "studio", "Studio look", "profile-b", {{"mode", "stage"}, {"level", "42"}}};
    CHECK(presets.upsert(preset));
    Executor target = *registry.find("fx-2");
    CHECK(apply_preset(target, preset));
    CHECK(target.profile_id == "profile-b");
    CHECK(target.preset_id == "studio");
    CHECK(target.values.at("mode") == "stage");
    CHECK(target.values.at("level") == "42");

    const Preset captured = capture_preset("snapshot", "Snapshot", target);
    CHECK(captured.values == target.values);
    CHECK(presets.upsert(captured));
    PresetQuery preset_query;
    preset_query.text = "STAGE";
    const auto matching_presets = search_presets(presets, preset_query);
    CHECK(matching_presets.size() == 2);  // studio + captured snapshot
    CHECK(matching_presets.front().id == "snapshot");

    Surface surface{registry, presets};
    const auto encoded = encode_surface(surface);
    CHECK(encoded);
    const auto decoded = decode_surface(*encoded.value);
    CHECK(decoded);
    CHECK(decoded.value->executors.size() == 3);
    CHECK(decoded.value->presets.size() == 2);
    const auto encoded_again = encode_surface(*decoded.value);
    CHECK(encoded_again);
    CHECK(*encoded_again.value == *encoded.value);

    const Profile profile{
        "profile-a", {{"channels", "16"}, {"label", "line one\nline=two"}}};
    const auto profile_text = encode_profile(profile);
    CHECK(profile_text);
    const auto profile_copy = decode_profile(*profile_text.value);
    CHECK(profile_copy);
    CHECK(profile_copy.value->id == profile.id);
    CHECK(profile_copy.value->values == profile.values);
    CHECK(!decode_profile("LUMEN_PROFILE 1\nbad\n"));

    CHECK(registry.erase("fx-3"));
    CHECK(registry.find("fx-3") == nullptr);
    CHECK(!registry.upsert({"", "Invalid", "", "", true, {}}));

#undef CHECK

    if (passed == checks) {
        std::cout << "CHECK PASS " << passed << "/" << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << passed << "/" << checks << '\n';
    return 1;
}

#include "lumen/touchpi/touchpi.hpp"

#include <cmath>
#include <iostream>
#include <string>

using namespace lumen::touchpi;

#define CHECK(...) do { \
    ++total; \
    if ((__VA_ARGS__)) { \
        ++passed; \
    } else { \
        std::cerr << "CHECK failed at line " << __LINE__ << '\n'; \
    } \
} while (false)

namespace {

Profile fixture() {
    Profile profile = Registry::make_template("deck", "Deck|One");
    profile.description = "line one\nline two%";
    profile.tags = {"zeta", "alpha"};
    profile.controls = {
        {"z", "Stop", {100.0, 20.0, 64.0, 64.0}, 44.0, 44.0,
         "Stop playback", true},
        {"a", "Play|Pause", {20.0, 20.0, 64.0, 64.0}, 44.0, 44.0,
         "Toggle playback", true}
    };
    profile.gestures = {
        {"z-bind", "z", Gesture::LongPress, "hold", true},
        {"a-bind", "a", Gesture::Tap, "activate", true}
    };
    profile.calibration = {2.0, -1.0, 1.5, 0.5};
    return profile;
}

} // namespace

int main() {
    int total = 0;
    int passed = 0;

    const Profile profile = fixture();
    const std::string encoded = Registry::encode(profile);
    CHECK(encoded.starts_with("LTP1\n"));
    CHECK(encoded.find("Deck%7COne") != std::string::npos);
    CHECK(encoded.find("line one%0Aline two%25") != std::string::npos);
    CHECK(encoded.find("Play%7CPause") != std::string::npos);
    CHECK(encoded.find("C|a|") < encoded.find("C|z|"));
    CHECK(encoded.find("G|a-bind|") < encoded.find("G|z-bind|"));

    std::string error;
    const auto decoded = Registry::decode(encoded, &error);
    CHECK(decoded.has_value());
    CHECK(error.empty());
    CHECK(Registry::encode(*decoded) == encoded);
    CHECK(decoded->controls.front().id == "a");
    CHECK(decoded->gestures.front().id == "a-bind");

    Registry registry;
    CHECK(registry.upsert(profile));
    CHECK(registry.find("deck") != nullptr);
    CHECK(registry.all().size() == 1);
    CHECK(registry.search("pause").size() == 1);
    CHECK(registry.search("missing").empty());

    ProfileFilter criteria;
    criteria.accessible_only = true;
    criteria.minimum_controls = 2;
    CHECK(registry.filter(criteria).size() == 1);
    criteria.enabled_only = true;
    CHECK(registry.filter(criteria).size() == 1);

    const auto exported = registry.export_profile("deck");
    CHECK(exported.has_value());
    CHECK(*exported == encoded);
    CHECK(!registry.export_profile("absent").has_value());

    Profile replacement = profile;
    replacement.name = "Updated";
    const std::string replacement_data = Registry::encode(replacement);
    CHECK(registry.import_profile(replacement_data, ImportMode::KeepExisting, &error));
    CHECK(registry.find("deck")->name == "Deck|One");
    CHECK(registry.import_profile(replacement_data, ImportMode::ReplaceExisting, &error));
    CHECK(registry.find("deck")->name == "Updated");
    CHECK(!registry.import_profile("bad", ImportMode::ReplaceExisting, &error));
    CHECK(!error.empty());

    const Point calibrated = profile.calibration.apply({2.0, 4.0});
    CHECK(std::abs(calibrated.x - 5.0) < 1e-9);
    CHECK(std::abs(calibrated.y - 1.0) < 1e-9);

    Profile small = Registry::make_template("small", "Small");
    small.controls.push_back({"tiny", "Tiny", {0.0, 0.0, 30.0, 30.0},
                              44.0, 44.0, "", true});
    const auto issues = validate(small);
    CHECK(!issues.empty());
    CHECK(!is_accessible(small));
    small.controls.front().bounds.width = 48.0;
    small.controls.front().bounds.height = 48.0;
    small.controls.front().accessible_name = "Tiny control";
    CHECK(is_accessible(small));
    CHECK(validate(small).empty());

    const auto presets = Registry::presets();
    CHECK(presets.size() == 3);
    CHECK(is_accessible(Registry::make_preset(Preset::Accessible), 44.0));
    const Profile custom = Registry::make_template();
    CHECK(custom.controls.empty());
    CHECK(!is_accessible(custom));

    Registry ordered;
    CHECK(ordered.upsert(Registry::make_preset(Preset::Standard)));
    CHECK(ordered.upsert(Registry::make_preset(Preset::Compact)));
    const auto by_name = ordered.all(SortBy::Name);
    CHECK(by_name.size() == 2);
    CHECK(by_name.front().name == "Compact");
    CHECK(ordered.erase("preset-compact"));
    CHECK(ordered.find("preset-compact") == nullptr);

    if (passed == total) {
        std::cout << "CHECK PASS " << passed << '/' << total << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << passed << '/' << total << '\n';
    return 1;
}

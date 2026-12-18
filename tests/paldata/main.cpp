#include "lumen/paldata/paldata.hpp"

#include <iostream>
#include <string>

using namespace lumen::paldata;

namespace {

int checks = 0;
int passed = 0;

#define CHECK(expression)                                                      \
    do {                                                                       \
        ++checks;                                                              \
        if (expression) {                                                      \
            ++passed;                                                          \
        } else {                                                               \
            std::cerr << "CHECK FAIL " << __LINE__ << ": " #expression "\n";  \
        }                                                                      \
    } while (false)

Palette sample_palette() {
    return Palette{
        "amber",
        "Amber Glow",
        {"evening", "warm"},
        {{0, 0x241020FFu}, {5000, 0xD95242FFu}, {10000, 0xFFE080FFu}},
        {Interpolation::Linear, ColorSpace::SRgb, false}};
}

} // namespace

int main() {
    const Profile profile{Interpolation::Step, ColorSpace::Linear, true};
    const auto encoded_profile = encode_profile(profile);
    CHECK(encoded_profile.has_value());
    CHECK(decode_profile(*encoded_profile) == profile);
    CHECK(!decode_profile("LPF1-FF-00000000").has_value());
    CHECK(!encode_profile(
               Profile{static_cast<Interpolation>(9), ColorSpace::SRgb, false})
               .has_value());

    const Palette amber = sample_palette();
    const auto exported = export_palette(amber);
    CHECK(exported.has_value());
    CHECK(exported->find("LUMEN-PALDATA/1\n") == 0);
    const auto imported = import_palette(*exported);
    CHECK(imported.has_value());
    CHECK(*imported == amber);
    CHECK(export_palette(*imported) == exported);
    CHECK(!import_palette("not palette data").has_value());

    Registry registry;
    CHECK(registry.insert(amber));
    CHECK(!registry.insert(amber));
    CHECK(registry.get("amber") == amber);
    CHECK(!registry.get("missing").has_value());

    const auto ocean = instantiate_preset("ocean", "ocean-blue");
    CHECK(ocean.has_value());
    CHECK(registry.insert(*ocean));
    CHECK(!instantiate_preset("unknown", "new-id").has_value());

    const auto by_text =
        registry.search(Filter{"GLOW", {}, SortBy::Name, false});
    CHECK(by_text.size() == 1 && by_text.front().id == "amber");
    const auto by_tag =
        registry.search(Filter{"", {"WARM"}, SortBy::Id, false});
    CHECK(by_tag.size() == 1 && by_tag.front().id == "amber");
    const auto descending =
        registry.search(Filter{"", {}, SortBy::Id, true});
    CHECK(descending.size() == 2 && descending.front().id == "ocean-blue");

    const auto batch = export_palettes({*ocean, amber});
    CHECK(batch.has_value());
    const auto batch_import = import_palettes(*batch);
    CHECK(batch_import.has_value() && batch_import->size() == 2);
    CHECK(batch_import->front().id == "amber");
    CHECK(!import_palettes(*exported + *exported).has_value());

    Registry restored;
    CHECK(restored.import_data(*batch));
    CHECK(restored.all().size() == 2);
    CHECK(restored.export_data() == batch);
    CHECK(!restored.import_data(*exported));
    CHECK(restored.all().size() == 2);

    Palette replacement = amber;
    replacement.name = "Amber Revised";
    CHECK(registry.replace(replacement));
    CHECK(registry.get("amber")->name == "Amber Revised");
    CHECK(registry.erase("amber"));
    CHECK(!registry.erase("amber"));

    const auto presets = built_in_presets();
    CHECK(presets.size() == 3);
    CHECK(validate(presets.front().palette));

    std::cout << "CHECK PASS " << passed << "/" << checks << '\n';
    return passed == checks ? 0 : 1;
}

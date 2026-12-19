#include "lumen/attrdata/attrdata.hpp"
#include "lumen/attrdata/attrdata_c.h"

#include <algorithm>
#include <iostream>
#include <string>

using namespace lumen::attrdata;

namespace {

int checks = 0;
int failures = 0;

void check(bool passed, const char* expression) {
    ++checks;
    if (!passed) {
        ++failures;
        std::cerr << "CHECK FAIL " << expression << '\n';
    }
}

#define CHECK(expression) check(static_cast<bool>(expression), #expression)

} // namespace

int main() {
    Registry registry;
    CHECK(registry.set(Attribute{"dimmer", "Dimmer", "%", 0.75}));
    CHECK(registry.set(Attribute{"color", "Color mix", "", Color{12, 34, 56, 0}}));
    CHECK(registry.set(Attribute{"beam", "Beam position", "deg",
                                 Beam{10.0, -5.0, 2.0, 1.0, 0.5, 0.0}}));
    CHECK(registry.set(Attribute{"depth", "Depth range", "mm",
                                 Depth{10.0, 100.0, 40.0}}));
    CHECK(registry.size() == 4);

    SearchQuery query;
    query.text = "COLOR";
    query.kind = Kind::Color;
    query.sort = SortKey::Label;
    const auto matches = registry.search(query);
    CHECK(matches.size() == 1 && matches.front().id == "color");
    query.text = "range";
    query.kind.reset();
    CHECK(registry.search(query).size() == 1);

    const auto original = registry.all();
    Profile profile{"Studio", original};
    std::string encoded;
    CHECK(encode_profile(profile, encoded));
    std::reverse(profile.attributes.begin(), profile.attributes.end());
    std::string reordered;
    CHECK(encode_profile(profile, reordered));
    CHECK(encoded == reordered);

    Profile decoded;
    CHECK(decode_profile(encoded, decoded));
    CHECK(decoded.name == "Studio");
    CHECK(decoded.attributes == original);

    std::string exported;
    CHECK(export_profile(registry, "Studio", exported));
    Registry imported;
    CHECK(import_profile(exported, imported));
    CHECK(imported.all() == original);

    Profile unchanged{"keep", {}};
    CHECK(!decode_profile("invalid", unchanged));
    CHECK(unchanged.name == "keep");
    CHECK(!import_profile("invalid", imported));
    CHECK(imported.all() == original);

    ColorRegistry colors;
    CHECK(colors.add("Amber", Color{255, 96, 0, 0}));
    CHECK(colors.add("Blue", Color{0, 32, 255, 0}));
    CHECK(!colors.add("Amber", Color{}));
    CHECK(colors.find("Amber") != nullptr);
    CHECK(colors.search("b").size() == 2);
    CHECK(colors.search("", true).front().name == "Blue");

    PresetCatalog presets;
    Preset preset{"stage", "Stage look",
                  {Attribute{"dimmer", "Dimmer", "%", 0.5}}};
    CHECK(presets.save(preset));
    CHECK(presets.search("LOOK").size() == 1);
    CHECK(presets.apply("stage", registry));
    CHECK(std::get<double>(registry.find("dimmer")->value) == 0.5);
    CHECK(!presets.apply("missing", registry));

    TemplateCatalog templates;
    CHECK(templates.save(AttributeTemplate{
        "quiet", "Quiet template",
        {Attribute{"dimmer", "Dimmer", "%", 0.1}}}));
    CHECK(templates.find("quiet") != nullptr);

    CHECK(!registry.set(Attribute{"bad-depth", "Bad", "mm",
                                  Depth{10.0, 2.0, 4.0}}));
    CHECK(registry.find("bad-depth") == nullptr);

    // Stateful C ABI (S09.91 UI-core): seed, validated intents,
    // core search, profile codec import, snapshot roundtrip.
    lumen_attrdata* h = lumen_attrdata_create();
    CHECK(h != nullptr);
    char buf[262144];
    CHECK(lumen_attrdata_state_json(h, buf, sizeof(buf)) == 1);
    const std::string seed_json = buf;
    CHECK(seed_json.find("\"attributeCount\":5") != std::string::npos);
    CHECK(seed_json.find("\"colorCount\":4") != std::string::npos);
    CHECK(seed_json.find("\"codecOk\":true") != std::string::npos);
    CHECK(seed_json.find("\"txOff\":true") != std::string::npos);
    CHECK(lumen_attrdata_set_attribute(h, "gobo", "Gobo", "idx",
                                       "scalar", "3") == 1);
    CHECK(lumen_attrdata_set_attribute(h, "bad", "Bad", "mm",
                                       "depth", "100,50,75") == 0);
    CHECK(std::string(lumen_attrdata_last_error(h)).size() > 0);
    CHECK(lumen_attrdata_set_attribute(h, "bad", "Bad", "",
                                       "color", "256,0,0,0") == 0);
    CHECK(lumen_attrdata_add_color(h, "Magenta", 255, 0, 255, 0) == 1);
    CHECK(lumen_attrdata_add_color(h, "Magenta", 1, 2, 3, 0) == 0);
    CHECK(lumen_attrdata_apply_color(h, "Cyan", "color") == 1);
    CHECK(lumen_attrdata_apply_color(h, "Missing", "color") == 0);
    CHECK(lumen_attrdata_save_preset(h, "warm", "Warm",
                                     "dimmer,color") == 1);
    CHECK(lumen_attrdata_save_preset(h, "warm", "Dup", "dimmer") == 0);
    CHECK(lumen_attrdata_save_preset(h, "bad", "Bad",
                                     "dimmer,missing") == 0);
    CHECK(lumen_attrdata_save_template(h, "q2", "Q2", "dimmer") == 1);
    CHECK(lumen_attrdata_apply_preset(h, "stage") == 1);
    CHECK(lumen_attrdata_apply_template(h, "quiet") == 1);
    CHECK(lumen_attrdata_apply_preset(h, "missing") == 0);
    CHECK(lumen_attrdata_search_attributes(h, "", 1, 1, 0) == 1);
    CHECK(lumen_attrdata_state_json(h, buf, sizeof(buf)) == 1);
    CHECK(std::string(buf).find("\"shownAttributes\":1")
          != std::string::npos);
    CHECK(lumen_attrdata_search_attributes(h, "", -1, 1, 0) == 1);
    CHECK(lumen_attrdata_search_colors(h, "blu", 0) == 1);
    CHECK(lumen_attrdata_search_presets(h, "stage", 0) == 1);
    CHECK(lumen_attrdata_search_colors(h, "", 0) == 1);
    CHECK(lumen_attrdata_search_presets(h, "", 0) == 1);
    // Snapshot encode/decode restores registry+colors+catalogs.
    CHECK(lumen_attrdata_encode(h, buf, sizeof(buf)) == 1);
    const std::string snapshot = buf;
    CHECK(lumen_attrdata_clear_attributes(h) == 1);
    CHECK(lumen_attrdata_remove_color(h, "Magenta") == 1);
    CHECK(lumen_attrdata_decode(h, snapshot.c_str()) == 1);
    CHECK(lumen_attrdata_state_json(h, buf, sizeof(buf)) == 1);
    CHECK(std::string(buf).find("\"attributeCount\":6")
          != std::string::npos);
    CHECK(std::string(buf).find("\"colorCount\":5") != std::string::npos);
    CHECK(lumen_attrdata_decode(h, "garbage") == 0);
    CHECK(lumen_attrdata_state_json(h, buf, sizeof(buf)) == 1);
    CHECK(std::string(buf).find("\"attributeCount\":6")
          != std::string::npos);
    // Profile codec import is atomic.
    CHECK(lumen_attrdata_import_profile(h, "garbage") == 0);
    CHECK(lumen_attrdata_set_profile_name(h, "Serata") == 1);
    CHECK(lumen_attrdata_set_profile_name(h, "  ") == 0);
    CHECK(lumen_attrdata_remove_attribute(h, "gobo") == 1);
    CHECK(lumen_attrdata_remove_attribute(h, "gobo") == 0);
    CHECK(lumen_attrdata_remove_preset(h, "warm") == 1);
    CHECK(lumen_attrdata_remove_template(h, "q2") == 1);
    lumen_attrdata_destroy(h);
    CHECK(lumen_attrdata_set_attribute(nullptr, "x", "X", "",
                                       "scalar", "1") == 0);

    if (failures != 0) {
        return 1;
    }
    std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
    return 0;
}

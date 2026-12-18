#include "lumen/fxdata/fxdata.hpp"

#include <iostream>
#include <string>
#include <utility>

using namespace lumen::fxdata;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            std::cerr << "CHECK FAIL " << checks << ": " << #expression       \
                      << '\n';                                                \
            return 1;                                                         \
        }                                                                     \
    } while (false)

int main() {
    int checks = 0;
    const auto registry = make_builtin_registry();
    CHECK(registry.find("phaser") != nullptr);
    CHECK(registry.search("PHAS", "modulation").size() == 1);
    CHECK(registry.search("", "other").empty());

    auto definitions = registry.all();
    CHECK(definitions.size() == 1);
    definitions = sort_effects(std::move(definitions), EffectSort::Name, false);
    CHECK(definitions.front().id == "phaser");

    auto effect = make_effect(registry, "phaser", "Lead\tphaser");
    CHECK(effect.has_value());
    std::string error;
    CHECK(validate_effect(*effect, registry, &error));

    auto templates = make_builtin_templates();
    CHECK(templates.search("wide", "PHASER").size() == 1);
    const auto* wide = templates.find("wide-sweep");
    CHECK(wide != nullptr);
    CHECK(apply_template(*effect, *wide, registry, &error));
    CHECK(effect->parameters.at("depth") == 1.0);
    CHECK(effect->parameters.at("rate_hz") == 0.35);

    const auto stages_before = effect->parameters.at("stages");
    CHECK(!set_parameter(*effect, registry, "stages", 2.5, &error));
    CHECK(effect->parameters.at("stages") == stages_before);
    CHECK(set_parameter(*effect, registry, "depth", 0.6, &error));
    CHECK(!set_parameter(*effect, registry, "unknown", 0.0, &error));

    const Profile profile{"Night\nShow", {*effect}};
    const auto encoded = export_profile(profile, registry, &error);
    CHECK(encoded.has_value());
    const auto encoded_again = encode_profile(profile, registry, &error);
    CHECK(encoded_again == encoded);

    const auto decoded = import_profile(*encoded, registry, &error);
    CHECK(decoded.has_value());
    CHECK(decoded->name == profile.name);
    CHECK(decoded->effects.size() == 1);
    CHECK(decoded->effects.front().name == effect->name);
    CHECK(decoded->effects.front().parameters == effect->parameters);

    const auto reencoded = encode_profile(*decoded, registry, &error);
    CHECK(reencoded == encoded);
    CHECK(!decode_profile("LFXD\t2\nP\tx\nZ\n", registry, &error));

    std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
    return 0;
}

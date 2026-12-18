#include "lumen/macrodata/macrodata.hpp"

#include <iostream>
#include <string>
#include <string_view>

using namespace lumen::macrodata;

namespace {

int checks = 0;
int passed = 0;

#define CHECK(condition)                                                     \
    do {                                                                     \
        ++checks;                                                            \
        if (condition) {                                                     \
            ++passed;                                                        \
        } else {                                                             \
            std::cerr << "CHECK FAIL " << __LINE__ << ": " #condition "\n"; \
        }                                                                    \
    } while (false)

Profile sample_profile() {
    Trigger beat{"beat-01", "beat", "bar", true};
    Trigger key{"key-02", "key", "space", false};
    Macro alpha{"alpha", "Alpha", "Lead\tline\nnext",
                {"audio", "lead"}, true, {beat, key}};
    Macro zeta{"zeta", "Zeta", "Ambient layer",
               {"ambient", "slow"}, false, {}};
    return {"show-1", "Demo", {alpha, zeta}};
}

} // namespace

int main() {
    Profile profile = sample_profile();
    std::string encoded;

    const Result encoded_result = encode_profile(profile, encoded);
    CHECK(encoded_result.ok);
    CHECK(encoded.find("Lead%09line%0Anext") != std::string::npos);

    std::string encoded_again;
    CHECK(encode_profile(profile, encoded_again).ok);
    CHECK(encoded == encoded_again);

    Profile decoded;
    CHECK(decode_profile(encoded, decoded).ok);
    CHECK(decoded == profile);

    std::string roundtrip;
    CHECK(encode_profile(decoded, roundtrip).ok && roundtrip == encoded);

    const Profile preserved = decoded;
    const Result malformed = decode_profile("BAD\t1\n", decoded);
    CHECK(!malformed.ok);
    CHECK(decoded == preserved);

    Registry registry;
    std::string error;
    CHECK(registry.import_profile(profile, true, &error));
    CHECK(registry.size() == 2);
    CHECK(registry.find("alpha") != nullptr);

    const auto search_results = registry.search("LEAD");
    CHECK(search_results.size() == 1);
    CHECK(search_results[0].id == "alpha");

    Query criteria;
    criteria.text = "lead";
    criteria.tag = "AUDIO";
    criteria.enabled = true;
    criteria.sort_by = SortField::name;
    const auto filtered = registry.query(criteria);
    CHECK(filtered.size() == 1);
    CHECK(filtered[0].id == "alpha");

    auto sorted = registry.all();
    Registry::sort(sorted, SortField::name, false);
    CHECK(sorted.front().id == "zeta");

    Profile conflict = profile;
    conflict.macros[0].name = "Changed";
    CHECK(!registry.import_profile(conflict, false, &error));
    CHECK(registry.find("alpha")->name == "Alpha");

    MacroTemplate macro_template{"flash-template", "Flash",
                                 profile.macros[0]};
    CHECK(registry.add_template(macro_template, &error));

    Macro created;
    CHECK(registry.instantiate_template("flash-template", "flash",
                                        &created, &error));
    CHECK(created.id == "flash");
    const Macro* flash = registry.find("flash");
    CHECK(flash != nullptr && flash->triggers == profile.macros[0].triggers);

    Macro invalid = profile.macros[0];
    invalid.id.clear();
    CHECK(!registry.add(invalid, &error));
    CHECK(registry.size() == 3);

    Profile alpha_profile{"alpha-only", "Alpha only", {profile.macros[0]}};
    Profile zeta_profile{"zeta-only", "Zeta only", {profile.macros[1]}};
    Preset alpha_preset{"alpha-preset", "Alpha", alpha_profile};
    Preset zeta_preset{"zeta-preset", "Zeta", zeta_profile};
    CHECK(registry.add_preset(alpha_preset, &error));
    CHECK(registry.add_preset(zeta_preset, &error));

    CHECK(registry.apply_preset("alpha-preset", true, &error));
    CHECK(registry.size() == 1);
    CHECK(registry.find("alpha") != nullptr);
    CHECK(registry.find("zeta") == nullptr);

    CHECK(registry.apply_preset("zeta-preset", false, &error));
    CHECK(registry.size() == 2);
    CHECK(!registry.apply_preset("alpha-preset", false, &error));
    CHECK(registry.size() == 2);

    const Profile exported = registry.export_profile("export-1", "Export");
    CHECK(exported.id == "export-1" && exported.macros.size() == 2);
    CHECK(exported.macros[0].id == "alpha" &&
          exported.macros[1].id == "zeta");

    const std::string_view erase_id{"alpha"};
    CHECK(registry.erase(erase_id));
    CHECK(registry.find(erase_id) == nullptr);
    CHECK(registry.size() == 1);

    if (passed == checks) {
        std::cout << "CHECK PASS " << passed << "/" << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << passed << "/" << checks << '\n';
    return 1;
}

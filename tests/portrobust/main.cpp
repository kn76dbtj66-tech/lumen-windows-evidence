#include "lumen/portrobust/portrobust.hpp"

#include <cstdlib>
#include <iostream>
#include <string>

using namespace lumen::portrobust;

namespace {

int checks = 0;
int failures = 0;

void check(bool passed, const char* expression) {
    ++checks;
    if (!passed) {
        ++failures;
        std::cerr << "FAIL: " << expression << '\n';
    }
}

#define CHECK(expression) check((expression), #expression)

Profile fixture(std::string id, std::string name) {
    Profile profile;
    profile.id = std::move(id);
    profile.name = std::move(name);
    profile.platform = Platform::linux_os;
    profile.description = "demo profile";
    profile.tags = {"stage", "portable"};
    profile.settings = {
        {"output.transport", "virtual"},
        {"port.mode", "safe"},
    };
    return profile;
}

} // namespace

int main() {
    CHECK(to_string(Platform::macos) == "macos");
    CHECK(parse_platform("raspberry_pi") == Platform::raspberry_pi);
    CHECK(!parse_platform("windows"));

    Profile encoded_profile = fixture("linux.demo", "Demo=One");
    encoded_profile.description = "line\n2";
    encoded_profile.tags = {"z", "alpha"};
    encoded_profile.settings = {{"port.mode", "virtual"}};
    const std::string expected =
        "LPR1\n"
        "id=linux.demo\n"
        "name=Demo\\=One\n"
        "platform=linux\n"
        "description=line\\n2\n"
        "enabled=true\n"
        "tag=alpha\n"
        "tag=z\n"
        "setting=port.mode\tvirtual\n";
    CHECK(encode_profile(encoded_profile) == expected);

    std::string error;
    const auto decoded = decode_profile(expected, &error);
    CHECK(decoded.has_value());
    CHECK(error.empty());
    CHECK(decoded && decoded->id == "linux.demo");
    CHECK(decoded && decoded->tags.front() == "alpha");
    CHECK(decoded && decoded->description == "line\n2");
    CHECK(!decode_profile("wrong\n", &error));
    CHECK(!error.empty());
    CHECK(!decode_profile("LPR1\nid=x\n", &error));
    CHECK(!decode_profile("LPR1\nid=x\\q\n", &error));

    auto invalid = fixture("bad id", "Name");
    CHECK(!validate(invalid).empty());
    CHECK(!decode_profile(encode_profile(invalid), &error));

    const auto base_template =
        instantiate_template("portable-base", Platform::macos);
    const auto diagnostic_template =
        instantiate_template("diagnostic", Platform::raspberry_pi);
    CHECK(base_template && base_template->id == "macos.portable-base");
    CHECK(diagnostic_template &&
          diagnostic_template->settings.at("recovery.checks") == "true");
    CHECK(!instantiate_template("unknown", Platform::linux_os, {}, &error));

    auto preset_profile = fixture("preset", "Preset");
    CHECK(apply_preset(preset_profile, Preset::recovery_ready));
    CHECK(preset_profile.settings.at("output.transport") == "virtual");
    CHECK(preset_profile.settings.at("output.physical_enabled") == "false");
    CHECK(preset_profile.settings.at("recovery.on_start_check") == "true");

    Registry registry;
    CHECK(registry.state() == State::empty);
    CHECK(registry.begin_load());
    CHECK(!registry.begin_load());
    CHECK(registry.state() == State::loading);
    CHECK(registry.finish_load({fixture("hidden-42", "Stage Zebra"),
                                fixture("beta", "Stage Amber")}));
    CHECK(registry.state() == State::ready);
    CHECK(registry.profiles().size() == 2);

    SearchQuery query;
    query.text = "hidden-42";
    CHECK(registry.search(query).empty());
    query.include_id = true;
    CHECK(registry.search(query).size() == 1);
    query = {};
    query.text = "stage";
    query.sort_by = SortBy::name;
    CHECK(registry.search(query).size() == 2);
    CHECK(registry.search(query).front().id == "beta");
    query.platform = Platform::macos;
    CHECK(registry.search(query).empty());
    query.platform.reset();
    query.required_tag = "portable";
    query.enabled = true;
    CHECK(registry.search(query).size() == 2);

    const auto exported = registry.export_profile("beta");
    CHECK(exported.has_value());
    CHECK(!registry.export_profile("missing"));

    Registry imports;
    CHECK(imports.add(fixture("shared", "Shared")));
    Profile incoming = fixture("shared", "Shared");
    incoming.tags = {"new-tag"};
    incoming.settings["port.mode"] = "updated";
    CHECK(!imports.import_encoded(encode_profile(incoming),
                                 ImportMode::insert_only, &error));
    CHECK(imports.import_encoded(encode_profile(incoming), ImportMode::merge,
                                 &error));
    const auto* merged = imports.find("shared");
    CHECK(merged != nullptr);
    CHECK(merged && merged->tags.size() == 3);
    CHECK(merged && merged->settings.at("port.mode") == "updated");
    CHECK(merged && merged->settings.at("output.transport") == "virtual");
    CHECK(imports.import_encoded(encode_profile(incoming), ImportMode::replace));
    CHECK(imports.find("shared")->tags.size() == 1);
    CHECK(imports.import_encoded(*exported, ImportMode::insert_only));

    CHECK(registry.begin_load());
    CHECK(registry.cancel_load());
    CHECK(registry.state() == State::cancelled);
    CHECK(registry.recover());
    CHECK(registry.state() == State::ready);
    CHECK(registry.begin_load());
    CHECK(registry.fail_load("fixture failure"));
    CHECK(registry.state() == State::error);
    CHECK(!registry.recovery_check().clean);
    CHECK(registry.recover());
    CHECK(registry.state() == State::ready);

    CHECK(registry.erase("beta"));
    CHECK(!registry.erase("missing"));
    registry.clear();
    CHECK(registry.state() == State::empty);
    CHECK(registry.profiles().empty());

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
        return EXIT_SUCCESS;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks << '\n';
    return EXIT_FAILURE;
}

#include "lumen/instgate/instgate.hpp"

#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

int checks = 0;
int failures = 0;

void check(bool condition, const char* expression, int line) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "CHECK failed at line " << line << ": " << expression
                  << '\n';
    }
}

#define CHECK(expression) check(static_cast<bool>(expression), #expression, __LINE__)

using namespace lumen::instgate;

Package fixture() {
    Package package;
    package.id = "app";
    package.name = "Demo";
    package.version = "1.0";
    package.uninstall.display_name = "Demo";
    package.tags = {"zeta", "alpha"};
    package.sections.push_back({"Setup", {"AppName=Demo"}});
    package.payloads.push_back({"bin/app.exe", 1024, "abc"});
    package.shortcuts.push_back({"Demo", "bin/app.exe", ""});
    return package;
}

bool has_blocker(const Readiness& readiness, std::string_view expected) {
    for (const auto& blocker : readiness.blockers) {
        if (blocker == expected) return true;
    }
    return false;
}

void readiness_checks() {
    Package package = fixture();
    const Readiness unsigned_result = evaluate(package);
    CHECK(!unsigned_result.ready);
    CHECK(has_blocker(unsigned_result, "signing-unsigned"));
    CHECK(!unsigned_result.installer_built);
    CHECK(!unsigned_result.installer_ran);
    CHECK(unsigned_result.status == "CONFIGURATION_BLOCKED_DEMO_ONLY");

    package.signing = SigningState::signed_package;
    const Readiness signed_result = evaluate(package);
    CHECK(signed_result.ready);
    CHECK(signed_result.blockers.empty());
    CHECK(!signed_result.installer_built);
    CHECK(!signed_result.installer_ran);
    CHECK(signed_result.status == "CONFIGURATION_READY_DEMO_ONLY");

    package.payloads.push_back(package.payloads.front());
    const Readiness duplicate_result = evaluate(package);
    CHECK(!duplicate_result.ready);
    CHECK(has_blocker(duplicate_result, "duplicate-payload:bin/app.exe"));
}

void registry_checks() {
    std::vector<Package> fixtures;
    fixtures.push_back(fixture());
    fixtures.push_back(fixtures.front());
    fixtures.back().version = "2.0";
    fixtures.back().publisher = "Photon";
    fixtures.back().tags = {"beta"};

    Registry registry;
    CHECK(registry.add_package(fixtures.front()));
    CHECK(registry.merge_package(fixtures.back()));
    CHECK(!registry.add_package(fixtures.front()));

    const Package* merged = registry.find_package("app");
    CHECK(merged != nullptr);
    CHECK(merged != nullptr && merged->version == "2.0");
    CHECK(merged != nullptr && merged->publisher == "Photon");
    CHECK(merged != nullptr && merged->tags.size() == 3);
    CHECK(merged != nullptr && merged->tags[0] == "alpha");
    CHECK(merged != nullptr && merged->tags[1] == "beta");
    CHECK(merged != nullptr && merged->tags[2] == "zeta");

    CHECK(registry.search("BETA").size() == 1);
    CHECK(registry.search("beta", SearchScope::text).size() == 1);
    CHECK(registry.search("beta", SearchScope::id).empty());
    CHECK(registry.search("app", SearchScope::id).size() == 1);

    Package ready = *merged;
    ready.signing = SigningState::signed_package;
    CHECK(registry.merge_package(ready));
    CHECK(registry.search({}, SearchScope::all, true).size() == 1);
    CHECK(registry.search({}, SearchScope::all, false).empty());

    std::vector<Package> sort_fixtures;
    Package second = fixture();
    second.id = "b";
    second.name = "Shared";
    second.signing = SigningState::signed_package;
    sort_fixtures.push_back(second);
    Package first = second;
    first.id = "a";
    sort_fixtures.push_back(first);

    Registry sortable;
    CHECK(sortable.add_package(sort_fixtures[0]));
    CHECK(sortable.add_package(sort_fixtures[1]));
    const auto by_name = sortable.sorted(SortKey::name);
    CHECK(by_name.size() == 2);
    CHECK(by_name[0].id == "a");
    CHECK(by_name[1].id == "b");
    const auto reverse_name = sortable.sorted(SortKey::name, false);
    CHECK(reverse_name.size() == 2);
    CHECK(reverse_name[0].id == "a");

    const std::string_view erase_id = "a";
    CHECK(sortable.erase_package(erase_id));
    CHECK(sortable.find_package(erase_id) == nullptr);
}

void codec_checks() {
    const Package package = fixture();
    const std::string expected =
        "LUMEN_INSTGATE_PACKAGE_V1\n"
        "id=app\n"
        "name=Demo\n"
        "version=1.0\n"
        "publisher=\n"
        "install_dir=\n"
        "signing=unsigned\n"
        "uninstall.enabled=1\n"
        "uninstall.display_name=Demo\n"
        "uninstall.remove_data=0\n"
        "tag=alpha\n"
        "tag=zeta\n"
        "section=Setup\n"
        "directive=AppName%3DDemo\n"
        "payload=bin%2Fapp.exe\t1024\tabc\n"
        "shortcut=Demo\tbin%2Fapp.exe\t\n";
    CHECK(encode_package(package) == expected);

    std::string error;
    const auto decoded = decode_package(expected, &error);
    CHECK(decoded.has_value());
    CHECK(error.empty());
    CHECK(decoded.has_value() && decoded->id == package.id);
    CHECK(decoded.has_value() && decoded->tags[0] == "alpha");
    CHECK(decoded.has_value() && decoded->tags[1] == "zeta");
    CHECK(decoded.has_value() && encode_package(*decoded) == expected);

    const auto malformed = decode_package(
        "LUMEN_INSTGATE_PACKAGE_V1\nid=%GG\n", &error);
    CHECK(!malformed.has_value());
    const auto duplicate = decode_package(expected + "id=other\n", &error);
    CHECK(!duplicate.has_value());
}

void preset_template_checks() {
    Registry registry;
    Package package = fixture();
    package.signing = SigningState::signed_package;

    Preset preset;
    preset.id = "night";
    preset.name = "Night";
    preset.defaults.install_dir = "{localappdata}\\Photon";
    preset.defaults.tags = {"base"};
    preset.defaults.sections.push_back({"Wizard", {"WizardStyle=modern"}});
    CHECK(registry.add_preset(preset));
    CHECK(!registry.add_preset(preset));
    CHECK(registry.apply_preset(package, "night"));
    CHECK(package.install_dir == "{localappdata}\\Photon");
    CHECK(package.sections.size() == 1);
    CHECK(package.sections[0].name == "Wizard");
    CHECK(package.tags.size() == 3);
    CHECK(!registry.apply_preset(package, "missing"));

    InstallerTemplate value;
    value.id = "starter";
    value.name = "Starter";
    value.defaults = fixture();
    value.defaults.id.clear();
    CHECK(registry.add_template(value));
    const auto instance = registry.instantiate_template("starter", "new-app");
    CHECK(instance.has_value());
    CHECK(instance.has_value() && instance->id == "new-app");
    CHECK(!registry.instantiate_template("missing", "new-app").has_value());

    CHECK(registry.add_package(package));
    const std::string encoded = registry.encode();
    std::string error;
    const auto imported = Registry::decode(encoded, &error);
    CHECK(imported.has_value());
    CHECK(error.empty());
    CHECK(imported.has_value() && imported->packages().size() == 1);
    CHECK(imported.has_value() && imported->presets().size() == 1);
    CHECK(imported.has_value() && imported->templates().size() == 1);
    CHECK(imported.has_value() && imported->encode() == encoded);
}

}  // namespace

int main() {
    readiness_checks();
    registry_checks();
    codec_checks();
    preset_template_checks();
    std::cout << (failures == 0 ? "CHECK PASS " : "CHECK FAIL ")
              << checks - failures << "/" << checks << '\n';
    return failures == 0 ? 0 : 1;
}

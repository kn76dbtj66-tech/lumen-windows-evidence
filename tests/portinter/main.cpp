#include "lumen/portinter/portinter.hpp"

#include <iostream>
#include <string>

using namespace lumen::portinter;

namespace {
int checks = 0;
int failures = 0;

#define CHECK(expression) do { \
    ++checks; \
    if (!(expression)) { \
        ++failures; \
        std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n"; \
    } \
} while (false)

Profile fixture() {
    Profile profile{"fixture", Platform::Linux, "A B", {}, {}, {}};
    profile.bindings = {
        {Device::Mouse, "primary", "None", "canvas", Command::Select},
        {Device::Keyboard, "A", "Primary", "selection", Command::ToggleSelection}
    };
    profile.presets.push_back({"base", "Base", {{"a key", "v\t1"}}});
    profile.templates.push_back({"card", "Card", {{"mode", "demo"}}});
    return profile;
}
} // namespace

int main() {
    auto registry = ProfileRegistry::platform_defaults();
    CHECK(registry.list().size() == 3);
    ProfileQuery pi_query;
    pi_query.platform = Platform::RaspberryPi;
    CHECK(registry.list(pi_query).size() == 1);
    ProfileQuery default_scope;
    default_scope.text = "DEMO";
    CHECK(registry.list(default_scope).empty());
    CHECK(registry.upsert(fixture()).ok);
    CHECK(registry.list(default_scope).size() == 1);

    const auto original = fixture();
    auto copied = original;
    copied.presets[0].values["a key"] = "changed";
    CHECK(original.presets[0].values.at("a key") == "v\t1");

    std::string error;
    const auto encoded = encode_profile(original, &error);
    const std::string expected =
        "LUMEN-PORTINTER/1\n"
        "profile\tfixture\tlinux\tA%20B\n"
        "binding\tkeyboard\tA\tPrimary\tselection\ttoggle_selection\n"
        "binding\tmouse\tprimary\tNone\tcanvas\tselect\n"
        "preset\tbase\tBase\n"
        "preset-value\tbase\ta%20key\tv%091\n"
        "template\tcard\tCard\n"
        "template-value\tcard\tmode\tdemo\n";
    CHECK(encoded == expected);
    CHECK(error.empty());
    const auto decoded = decode_profile(encoded);
    CHECK(static_cast<bool>(decoded));
    CHECK(decoded.profile->bindings.size() == 2);
    CHECK(decoded.profile->presets[0].values.at("a key") == "v\t1");
    CHECK(!static_cast<bool>(decode_profile("bad\n")));

    BindingQuery binding_query;
    binding_query.device = Device::Keyboard;
    CHECK(search_bindings(original, binding_query).size() == 1);
    binding_query.text = "canvas";
    CHECK(search_bindings(original, binding_query).empty());

    ProfileQuery asset_search;
    asset_search.text = "demo";
    asset_search.scope = SearchScope::Assets;
    CHECK(registry.list(asset_search).size() == 1);
    asset_search.scope = SearchScope::Identity;
    CHECK(registry.list(asset_search).empty());

    Profile incoming = original;
    incoming.name = "Updated";
    incoming.bindings[1].command = Command::Select;
    incoming.bindings.push_back(
        {Device::TouchPen, "tap", "None", "canvas", Command::Select});
    incoming.presets[0].values = {{"fresh", "yes"}};
    incoming.presets.push_back({"extra", "Extra", {{"k", "v"}}});
    const auto incoming_text = encode_profile(incoming);
    const auto merged = import_profile(original, incoming_text, ImportMode::Merge);
    CHECK(static_cast<bool>(merged));
    CHECK(merged.profile->name == "Updated");
    CHECK(merged.profile->bindings.size() == 3);
    CHECK(merged.profile->presets.size() == 2);
    CHECK(merged.profile->presets[0].values.count("a key") == 0);
    CHECK(merged.profile->presets[0].values.at("fresh") == "yes");
    CHECK(import_profile(original, incoming_text, ImportMode::Replace)
              .profile->bindings.size() == 3);

    Workspace workspace;
    CHECK(workspace.add_item({"one", {{"color", "blue"}}}).ok);
    CHECK(workspace.add_item({"two", {{"color", "red"}}}).ok);
    CHECK(workspace.add_item({"three", {{"color", "green"}}}).ok);
    CHECK(workspace.select("one").ok);
    CHECK(workspace.select("two", true).ok);
    CHECK(workspace.selected_ids().size() == 2);
    CHECK(workspace.batch_set("group", "batch").ok);
    CHECK(workspace.find_item("one")->fields.at("group") == "batch");
    CHECK(workspace.apply_preset(original, "base").ok);
    CHECK(workspace.find_item("two")->fields.at("a key") == "v\t1");

    const auto duplicates = workspace.batch_duplicate();
    CHECK(duplicates.ok);
    CHECK(duplicates.affected.size() == 2);
    CHECK(workspace.items().size() == 5);
    CHECK(workspace.find_item("one-copy")->fields.at("color") == "blue");
    CHECK(workspace.find_item("one-copy")->fields.at("group") == "batch");
    CHECK(workspace.selected_ids().size() == 2);

    CHECK(workspace.drop_selected("three", DropPosition::Before).ok);
    CHECK(workspace.items()[2].id == "one-copy");
    CHECK(workspace.items()[3].id == "two-copy");
    CHECK(workspace.batch_delete().ok);
    CHECK(workspace.items().size() == 3);
    CHECK(workspace.selected_ids().empty());
    CHECK(workspace.instantiate_template(original, "card", "new-card").ok);
    CHECK(workspace.find_item("new-card")->fields.at("mode") == "demo");

    CHECK(workspace.dispatch(original, Device::Mouse, "primary", "None",
                             "canvas", "one").ok);
    CHECK(workspace.dispatch(original, Device::Keyboard, "A", "Primary",
                             "selection", "two").ok);
    CHECK(workspace.selected_ids().size() == 2);
    CHECK(workspace.dispatch(*registry.find("default-linux"), Device::Keyboard, "Escape", "None",
                             "global").ok);
    CHECK(workspace.selected_ids().empty());
    CHECK(!workspace.dispatch(original, Device::Mouse, "unknown", "None",
                              "canvas", "one").ok);
    CHECK(workspace.select_all().ok);
    CHECK(workspace.drop_selected("one", DropPosition::After).ok == false);
    CHECK(workspace.batch_delete().ok);
    CHECK(workspace.items().empty());

    if (failures == 0)
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
    else
        std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks << '\n';
    return failures == 0 ? 0 : 1;
}

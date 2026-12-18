#include <lumen/qtgate/qtgate.hpp>

#include <algorithm>
#include <iostream>
#include <string>

using namespace lumen::qtgate;

namespace {
int checks = 0;
int failures = 0;

#define CHECK(condition)                                                      \
    do {                                                                      \
        ++checks;                                                             \
        if (!(condition)) {                                                   \
            ++failures;                                                       \
            std::cerr << "CHECK FAIL line " << __LINE__ << ": " #condition   \
                      << '\n';                                                \
        }                                                                     \
    } while (false)

Registry complete_registry() {
    Registry registry = make_windows_template();
    KitRecord kit;
    kit.id = "kit-main";
    kit.name = "Visual Kit";
    kit.qt_version = "6.8.2";
    kit.compiler = "MSVC 2022 64-bit";
    kit.available = true;
    kit.windows_target = true;
    registry.kits.push_back(kit);
    registry.selected_kit = kit.id;

    registry.modules.push_back(
        ModuleRecord{"mod-quick3d", "Quick3D", "6.8.2", true, {}});
    registry.modules.push_back(
        ModuleRecord{"mod-shaders", "ShaderTools", "6.8.2", true, {}});
    registry.plugins.push_back(
        PluginRecord{"plugin-qwindows", "platforms/qwindows", "6.8.2", true, {}});
    registry.artifacts.push_back(
        ArtifactRecord{"artifact-tool", "windeployqt", "6.8.2",
                       "Qt installation", true, {}});
    registry.artifacts.push_back(
        ArtifactRecord{"artifact-core", "Qt6Core.dll", "6.8.2", "windeployqt",
                       true, {}});
    registry.artifacts.push_back(
        ArtifactRecord{"artifact-quick3d", "Qt6Quick3D.dll", "6.8.2",
                       "windeployqt", true, {}});
    return registry;
}

void test_templates_and_readiness() {
    const auto templates = windows_templates();
    CHECK(templates.size() == 1);
    CHECK(templates[0].required_modules.size() == 2);
    CHECK(templates[0].required_modules[0] == "Quick3D");
    CHECK(templates[0].required_modules[1] == "ShaderTools");

    const auto empty_gate = evaluate(make_windows_template());
    CHECK(!empty_gate.ready);
    CHECK(!empty_gate.blockers.empty());
    CHECK(!empty_gate.windows_execution_performed);
    CHECK(empty_gate.note.find("not run on Windows") != std::string::npos);

    const auto full = complete_registry();
    const auto ready_gate = evaluate(full);
    CHECK(ready_gate.ready);
    CHECK(ready_gate.blockers.empty());
    CHECK(!ready_gate.windows_execution_performed);

    auto broken = full;
    broken.kits[0].compiler = "Clang";
    const auto compiler_gate = evaluate(broken);
    CHECK(!compiler_gate.ready);
    CHECK(std::find(compiler_gate.blockers.begin(), compiler_gate.blockers.end(),
                    "Kit compiler is not MSVC.") != compiler_gate.blockers.end());

    broken = full;
    broken.artifacts[1].source = "manual copy";
    const auto artifact_gate = evaluate(broken);
    CHECK(!artifact_gate.ready);
    CHECK(!artifact_gate.windows_execution_performed);
}

void test_merge_and_erase() {
    Registry destination = make_windows_template();
    KitRecord existing;
    existing.id = "kit-main";
    existing.name = "Old label";
    existing.qt_version = "6.8.2";
    existing.compiler = "MSVC";
    existing.available = true;
    destination.kits.push_back(existing);

    KitRecord kit = existing;
    kit.name = "Updated label";
    ModuleRecord module{"mod", "Quick3D", "6.8.2", true, {"render"}};
    PluginRecord plugin{"plug", "platforms/qwindows", "6.8.2", true, {}};
    ArtifactRecord artifact{"art", "Qt6Core.dll", "6.8.2", "windeployqt",
                            true, {}};
    Preset preset{"custom", "Custom", {"Quick3D"}, {"platforms/qwindows"},
                  {"Qt6Core.dll"}};

    Registry incoming;
    incoming.kits.push_back(kit);
    incoming.modules.push_back(module);
    incoming.plugins.push_back(plugin);
    incoming.artifacts.push_back(artifact);
    incoming.presets.push_back(preset);
    incoming.selected_kit = kit.id;
    incoming.selected_preset = preset.id;

    merge(destination, incoming);
    CHECK(destination.kits.size() == 1);
    CHECK(destination.kits[0].name == "Updated label");
    CHECK(destination.kits[0].qt_version == kit.qt_version);
    CHECK(destination.modules.size() == 1);
    CHECK(destination.modules[0] == module);
    CHECK(destination.plugins[0] == plugin);
    CHECK(destination.artifacts[0] == artifact);
    CHECK(destination.presets.back() == preset);
    CHECK(destination.selected_kit == "kit-main");
    CHECK(destination.selected_preset == "custom");

    CHECK(erase(destination, RecordKind::kit, std::string_view("kit-main")));
    CHECK(destination.kits.empty());
    CHECK(!erase(destination, RecordKind::kit, std::string_view("missing")));
}

void test_search() {
    Registry registry;
    KitRecord second;
    second.id = "b-kit";
    second.name = "Visual Kit";
    second.qt_version = "6.8.2";
    second.available = true;
    second.tags = {"windows"};
    KitRecord first = second;
    first.id = "a-kit";
    registry.kits.push_back(second);
    registry.kits.push_back(first);

    registry.modules.push_back(
        ModuleRecord{"render-module", "Renderer", "6.8.2", true, {"Quick3D"}});

    SearchOptions options;
    options.kind = RecordKind::kit;
    const auto sorted = search(registry, options);
    CHECK(sorted.size() == 2);
    CHECK(sorted[0].id == "a-kit");
    CHECK(sorted[1].id == "b-kit");

    options.kind = RecordKind::module;
    options.query = "quick3d";
    const auto tag_match = search(registry, options);
    CHECK(tag_match.size() == 1);
    CHECK(tag_match[0].id == "render-module");

    options.include_tags = false;
    CHECK(search(registry, options).empty());

    options.include_tags = true;
    options.availability = Availability::available;
    CHECK(search(registry, options).size() == 1);
    options.availability = Availability::unavailable;
    CHECK(search(registry, options).empty());
}

void test_codec() {
    Registry registry = make_windows_template();
    registry.selected_kit = "kit-main";

    KitRecord kit;
    kit.id = "kit-main";
    kit.name = "MSVC 2022 64-bit kit";
    kit.qt_version = "6.8.2";
    kit.compiler = "MSVC 2022 64-bit";
    kit.available = true;
    kit.tags = {"zeta", "alpha"};
    registry.kits.push_back(kit);
    registry.modules.push_back(
        ModuleRecord{"m-shader", "ShaderTools", "6.8.2", true, {}});
    registry.modules.push_back(
        ModuleRecord{"m-quick3d", "Quick3D", "6.8.2", true, {"render"}});
    registry.plugins.push_back(
        PluginRecord{"plugin-qwindows", "platforms/qwindows", "6.8.2", true, {}});
    registry.artifacts.push_back(
        ArtifactRecord{"a-tool", "windeployqt", "6.8.2", "Qt installation",
                       true, {}});
    registry.artifacts.push_back(
        ArtifactRecord{"a-quick3d", "Qt6Quick3D.dll", "6.8.2", "windeployqt",
                       true, {}});
    registry.artifacts.push_back(
        ArtifactRecord{"a-core", "Qt6Core.dll", "6.8.2", "windeployqt",
                       true, {}});

    const std::string expected =
        "QG1\n"
        "S|kit-main|windows-quick3d\n"
        "T|windows-quick3d|Windows%20Quick3D%20deployment|Quick3D,ShaderTools|"
        "platforms%2Fqwindows|windeployqt,Qt6Core.dll,Qt6Quick3D.dll\n"
        "K|kit-main|MSVC%202022%2064-bit%20kit|6.8.2|MSVC%202022%2064-bit|"
        "1|1|alpha,zeta\n"
        "M|m-quick3d|Quick3D|6.8.2|1|render\n"
        "M|m-shader|ShaderTools|6.8.2|1|\n"
        "P|plugin-qwindows|platforms%2Fqwindows|6.8.2|1|\n"
        "A|a-core|Qt6Core.dll|6.8.2|windeployqt|1|\n"
        "A|a-quick3d|Qt6Quick3D.dll|6.8.2|windeployqt|1|\n"
        "A|a-tool|windeployqt|6.8.2|Qt%20installation|1|\n";

    const std::string encoded = encode(registry);
    CHECK(encoded == expected);
    const auto decoded = decode(encoded);
    CHECK(decoded.ok());
    if (decoded.ok()) CHECK(encode(*decoded.value) == expected);

    const auto malformed = decode("QG1\nS|%ZZ|windows-quick3d\n");
    CHECK(!malformed.ok());
    CHECK(!decode("unknown\n").ok());
}

}  // namespace

int main() {
    test_templates_and_readiness();
    test_merge_and_erase();
    test_search();
    test_codec();

    if (failures != 0) return 1;
    std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
    return 0;
}

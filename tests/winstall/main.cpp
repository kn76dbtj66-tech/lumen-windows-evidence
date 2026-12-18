#include "lumen/winstall/winstall.hpp"

#include <algorithm>
#include <iostream>
#include <string>

using namespace lumen::winstall;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            ++failures;                                                       \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n";   \
        }                                                                     \
    } while (false)

Manifest sample_manifest() {
    Manifest manifest;
    manifest.product_id = "lumen-demo";
    manifest.product_name = "Lumen Demo";
    manifest.version = "1.0.0";
    manifest.install_directory = "C:/Apps/Lumen";

    manifest.components = {
        {"core", "Core", true},
        {"extras", "Extras", true},
    };
    manifest.files = {
        {"payload/lumen.exe", "bin/lumen.exe", "core", true},
        {"payload/tools.exe", "tools/tools.exe", "extras", false},
    };
    manifest.shortcuts = {
        {"Lumen", "bin/lumen.exe", "", "bin", "core"},
        {"Tools", "tools/tools.exe", "--help", "tools", "extras"},
    };
    return manifest;
}

bool contains_action(const Plan& plan, PlanAction action,
                    const std::string& subject) {
    return std::any_of(plan.steps.begin(), plan.steps.end(),
                       [&](const PlanStep& step) {
                           return step.action == action &&
                                  step.subject == subject;
                       });
}

}  // namespace

int main() {
    auto manifest = sample_manifest();
    std::string error;

    CHECK(validate_manifest(manifest, &error));
    CHECK(error.empty());

    const auto encoded = encode_manifest(manifest);
    auto reordered = manifest;
    std::reverse(reordered.components.begin(), reordered.components.end());
    std::reverse(reordered.files.begin(), reordered.files.end());
    std::reverse(reordered.shortcuts.begin(), reordered.shortcuts.end());
    CHECK(encode_manifest(reordered) == encoded);

    Manifest decoded;
    CHECK(decode_manifest(encoded, decoded, &error));
    CHECK(decoded == manifest);
    CHECK(encode_manifest(decoded) == encoded);

    const std::string malformed = encoded + "F\tbad%XZ\tbin/bad.exe\tcore\t1\n";
    Manifest unchanged = manifest;
    CHECK(!decode_manifest(malformed, unchanged, &error));
    CHECK(unchanged == manifest);

    auto unsafe = manifest;
    unsafe.files[0].destination = "../outside.exe";
    CHECK(!validate_manifest(unsafe, &error));
    CHECK(!make_install_plan(unsafe).valid);

    auto duplicate = manifest;
    duplicate.files.push_back(
        {"payload/other.exe", "BIN/LUMEN.EXE", "core", true});
    CHECK(!validate_manifest(duplicate, &error));

    const auto install = make_install_plan(manifest);
    CHECK(install.valid);
    CHECK(contains_action(install, PlanAction::copy_file,
                          "C:/Apps/Lumen/bin/lumen.exe"));
    CHECK(contains_action(install, PlanAction::create_shortcut, "Tools"));
    CHECK(contains_action(install, PlanAction::register_installation,
                          "lumen-demo"));

    auto desired = manifest;
    desired.version = "1.1.0";
    desired.components[1].selected = false;
    const auto upgrade = make_upgrade_plan(manifest, desired);
    CHECK(upgrade.valid);
    CHECK(contains_action(upgrade, PlanAction::remove_file,
                          "C:/Apps/Lumen/tools/tools.exe"));
    CHECK(contains_action(upgrade, PlanAction::remove_shortcut, "Tools"));
    CHECK(!contains_action(upgrade, PlanAction::remove_file,
                           "C:/Apps/Lumen/bin/lumen.exe"));

    const auto uninstall = make_uninstall_plan(manifest);
    CHECK(uninstall.valid);
    CHECK(contains_action(uninstall, PlanAction::remove_registration,
                          "lumen-demo"));
    CHECK(contains_action(uninstall, PlanAction::remove_file,
                          "C:/Apps/Lumen/tools/tools.exe"));

    auto other_product = desired;
    other_product.product_id = "other";
    CHECK(!make_upgrade_plan(manifest, other_product).valid);

    const auto signing = make_signing_checklist();
    CHECK(signing.model_only);
    CHECK(!signing.real_signing_performed);
    CHECK(std::all_of(signing.tasks.begin(), signing.tasks.end(),
                      [](const SigningTask& task) {
                          return task.status == SigningTaskStatus::pending;
                      }));

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << "\n";
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks << "\n";
    return 1;
}

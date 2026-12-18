#include "lumen/repro/repro.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

lumen::repro::RunInputs sample_inputs() {
    lumen::repro::RunInputs inputs;
    inputs.root_seed = 42U;
    inputs.synthetic_dataset_bytes = "synthetic-dataset-v1:1,2,3";
    inputs.configuration_bytes = "synthetic-config-v1";
    inputs.code_version = "commit-abc123";
    inputs.hyperparameters = {
        {"batch_size", "8"},
        {"learning_rate", "0.001"}
    };
    inputs.stages = {"prepare", "train", "evaluate"};
    inputs.environment = {
        "linux", "x86_64", "clang", "18.1.0", "release"
    };
    return inputs;
}

}  // namespace

int main() {
    int checks = 0;
    int failures = 0;

    const auto check = [&checks, &failures](bool passed, std::string_view name) {
        ++checks;
        if (!passed) {
            ++failures;
            std::cerr << "CHECK FAIL " << name << '\n';
        }
    };

    check(lumen::repro::sha256("") ==
              "e3b0c44298fc1c149afbf4c8996fb924"
              "27ae41e4649b934ca495991b7852b855",
          "sha256 empty input");
    check(lumen::repro::sha256("abc") ==
              "ba7816bf8f01cfea414140de5dae2223"
              "b00361a396177a9cb410ff61f20015ad",
          "sha256 known input");

    const auto inputs = sample_inputs();
    const auto manifest = lumen::repro::build_manifest(inputs);
    const auto repeated = lumen::repro::build_manifest(inputs);

    check(manifest.synthetic_only, "synthetic-only marker");
    check(manifest.dataset_sha256 ==
              lumen::repro::sha256(inputs.synthetic_dataset_bytes),
          "dataset content hash");
    check(manifest.config_sha256 ==
              lumen::repro::sha256(inputs.configuration_bytes),
          "configuration content hash");
    check(manifest.stage_seeds.size() == inputs.stages.size(),
          "one derived seed per stage");
    check(manifest.stage_seeds.at("train") ==
              lumen::repro::derive_stage_seed(inputs.root_seed, "train"),
          "stage seed derivation");
    check(lumen::repro::canonical_json(manifest) ==
              lumen::repro::canonical_json(repeated),
          "same inputs produce same canonical manifest");
    check(lumen::repro::verify_same_manifest(manifest, repeated),
          "same manifest verification");
    check(lumen::repro::ci_gate_report(manifest, repeated).find("PASS") !=
              std::string::npos,
          "CI gate pass report");

    auto changed_dataset = inputs;
    changed_dataset.synthetic_dataset_bytes.push_back('x');
    const auto dataset_manifest = lumen::repro::build_manifest(changed_dataset);
    const auto dataset_differences =
        lumen::repro::diff_manifests(manifest, dataset_manifest);
    check(!dataset_differences.empty() &&
              dataset_differences.front() == "dataset_sha256",
          "dataset mismatch diff");

    auto changed_config = inputs;
    changed_config.configuration_bytes.push_back('x');
    const auto config_manifest = lumen::repro::build_manifest(changed_config);
    const auto config_differences =
        lumen::repro::diff_manifests(manifest, config_manifest);
    check(!config_differences.empty() &&
              config_differences.front() == "config_sha256",
          "configuration mismatch diff");

    check(lumen::repro::artifact_name(manifest) ==
              lumen::repro::artifact_name(repeated),
          "stable artifact name");
    check(lumen::repro::artifact_name(manifest) !=
              lumen::repro::artifact_name(dataset_manifest),
          "different run produces distinct artifact name");

    const std::string serialized = lumen::repro::canonical_json(manifest);
    check(serialized.find(inputs.synthetic_dataset_bytes) == std::string::npos,
          "manifest stores dataset hash rather than dataset bytes");
    check(serialized.find("\"synthetic_only\":true") != std::string::npos,
          "serialized manifest identifies synthetic-only run");

    auto invalid_stages = inputs;
    invalid_stages.stages.emplace_back();
    bool rejected_empty_stage = false;
    try {
        (void)lumen::repro::build_manifest(invalid_stages);
    } catch (const std::invalid_argument&) {
        rejected_empty_stage = true;
    }
    check(rejected_empty_stage, "empty stage rejected");

    std::cout << (failures == 0 ? "CHECK PASS " : "CHECK FAIL ")
              << checks - failures << '/' << checks << '\n';
    return failures == 0 ? 0 : 1;
}

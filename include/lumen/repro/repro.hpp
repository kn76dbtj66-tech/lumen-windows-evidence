#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::repro {

struct Environment {
    std::string operating_system;
    std::string architecture;
    std::string compiler;
    std::string compiler_version;
    std::string build_type;

    friend bool operator==(const Environment&, const Environment&) = default;
};

struct EnvironmentFingerprint {
    Environment details;
    std::string sha256;

    friend bool operator==(const EnvironmentFingerprint&,
                           const EnvironmentFingerprint&) = default;
};

Environment current_environment();
EnvironmentFingerprint fingerprint_environment(const Environment& environment);

struct RunInputs {
    std::uint64_t root_seed = 0;
    std::string synthetic_dataset_bytes;
    std::string configuration_bytes;
    std::string code_version;
    std::map<std::string, std::string> hyperparameters;
    std::vector<std::string> stages;
    Environment environment = current_environment();
};

struct RunManifest {
    std::uint32_t schema_version = 1;
    bool synthetic_only = true;
    std::uint64_t root_seed = 0;
    std::string dataset_sha256;
    std::string config_sha256;
    std::string code_version;
    std::map<std::string, std::string> hyperparameters;
    std::map<std::string, std::uint64_t> stage_seeds;
    EnvironmentFingerprint environment;
};

std::string sha256(std::string_view data);
std::uint64_t derive_stage_seed(std::uint64_t root_seed, std::string_view stage);

RunManifest build_manifest(const RunInputs& inputs);
std::string canonical_json(const RunManifest& manifest);
std::vector<std::string> diff_manifests(const RunManifest& expected,
                                        const RunManifest& actual);
bool verify_same_manifest(const RunManifest& expected, const RunManifest& actual);
std::string ci_gate_report(const RunManifest& expected, const RunManifest& actual);
std::string artifact_name(const RunManifest& manifest);

}  // namespace lumen::repro

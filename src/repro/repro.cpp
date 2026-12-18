#include "lumen/repro/repro.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace lumen::repro {
namespace {

constexpr std::array<std::uint32_t, 64> kRoundConstants = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U,
    0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
    0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U,
    0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
    0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
    0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
    0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
    0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
    0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U,
    0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
    0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U,
    0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
    0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U,
    0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
    0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
    0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U
};

std::uint32_t rotate_right(std::uint32_t value, std::uint32_t amount) {
    return (value >> amount) | (value << (32U - amount));
}

void append_component(std::string& output, std::string_view value) {
    output += std::to_string(value.size());
    output.push_back(':');
    output.append(value.data(), value.size());
}

std::string environment_payload(const Environment& environment) {
    std::string payload;
    append_component(payload, environment.operating_system);
    append_component(payload, environment.architecture);
    append_component(payload, environment.compiler);
    append_component(payload, environment.compiler_version);
    append_component(payload, environment.build_type);
    return payload;
}

void append_json_string(std::string& output, std::string_view value) {
    constexpr char hex[] = "0123456789abcdef";
    output.push_back('"');

    for (const unsigned char byte : value) {
        switch (byte) {
            case '"':
                output += "\\\"";
                break;
            case '\\':
                output += "\\\\";
                break;
            case '\b':
                output += "\\b";
                break;
            case '\f':
                output += "\\f";
                break;
            case '\n':
                output += "\\n";
                break;
            case '\r':
                output += "\\r";
                break;
            case '\t':
                output += "\\t";
                break;
            default:
                if (byte < 0x20U) {
                    output += "\\u00";
                    output.push_back(hex[(byte >> 4U) & 0x0fU]);
                    output.push_back(hex[byte & 0x0fU]);
                } else {
                    output.push_back(static_cast<char>(byte));
                }
                break;
        }
    }

    output.push_back('"');
}

std::string decimal_seed(std::uint64_t seed) {
    return std::to_string(seed);
}

int hex_value(char character) {
    if (character >= '0' && character <= '9') {
        return character - '0';
    }
    if (character >= 'a' && character <= 'f') {
        return character - 'a' + 10;
    }
    return character - 'A' + 10;
}

std::string safe_version(std::string_view version) {
    std::string result;
    result.reserve(32);

    for (const unsigned char character : version) {
        if (result.size() == 32U) {
            break;
        }

        const bool ascii_letter =
            (character >= 'a' && character <= 'z') ||
            (character >= 'A' && character <= 'Z');
        const bool ascii_digit = character >= '0' && character <= '9';
        const bool allowed_punctuation =
            character == '.' || character == '_' || character == '-';

        result.push_back(ascii_letter || ascii_digit || allowed_punctuation
                             ? static_cast<char>(character)
                             : '_');
    }

    return result.empty() ? "unknown" : result;
}

}  // namespace

std::string sha256(std::string_view data) {
    std::vector<std::uint8_t> message;
    message.reserve(data.size() + 72U);
    for (const unsigned char byte : data) {
        message.push_back(byte);
    }

    const std::uint64_t bit_length =
        static_cast<std::uint64_t>(message.size()) * 8U;
    message.push_back(0x80U);
    while ((message.size() % 64U) != 56U) {
        message.push_back(0U);
    }
    for (std::uint32_t index = 0; index < 8U; ++index) {
        const std::uint32_t shift = (7U - index) * 8U;
        message.push_back(
            static_cast<std::uint8_t>((bit_length >> shift) & 0xffU));
    }

    std::array<std::uint32_t, 8> hash = {
        0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
        0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U
    };

    for (std::size_t offset = 0; offset < message.size(); offset += 64U) {
        std::array<std::uint32_t, 64> words{};
        for (std::size_t index = 0; index < 16U; ++index) {
            const std::size_t position = offset + index * 4U;
            words[index] =
                (static_cast<std::uint32_t>(message[position]) << 24U) |
                (static_cast<std::uint32_t>(message[position + 1U]) << 16U) |
                (static_cast<std::uint32_t>(message[position + 2U]) << 8U) |
                static_cast<std::uint32_t>(message[position + 3U]);
        }

        for (std::size_t index = 16U; index < words.size(); ++index) {
            const std::uint32_t x = words[index - 15U];
            const std::uint32_t y = words[index - 2U];
            const std::uint32_t sigma0 =
                rotate_right(x, 7U) ^ rotate_right(x, 18U) ^ (x >> 3U);
            const std::uint32_t sigma1 =
                rotate_right(y, 17U) ^ rotate_right(y, 19U) ^ (y >> 10U);
            words[index] =
                words[index - 16U] + sigma0 + words[index - 7U] + sigma1;
        }

        std::uint32_t a = hash[0];
        std::uint32_t b = hash[1];
        std::uint32_t c = hash[2];
        std::uint32_t d = hash[3];
        std::uint32_t e = hash[4];
        std::uint32_t f = hash[5];
        std::uint32_t g = hash[6];
        std::uint32_t h = hash[7];

        for (std::size_t index = 0; index < words.size(); ++index) {
            const std::uint32_t sum1 =
                rotate_right(e, 6U) ^ rotate_right(e, 11U) ^
                rotate_right(e, 25U);
            const std::uint32_t choose = (e & f) ^ (~e & g);
            const std::uint32_t temp1 =
                h + sum1 + choose + kRoundConstants[index] + words[index];
            const std::uint32_t sum0 =
                rotate_right(a, 2U) ^ rotate_right(a, 13U) ^
                rotate_right(a, 22U);
            const std::uint32_t majority =
                (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t temp2 = sum0 + majority;

            h = g;
            g = f;
            f = e;
            e = d + temp1;
            d = c;
            c = b;
            b = a;
            a = temp1 + temp2;
        }

        hash[0] += a;
        hash[1] += b;
        hash[2] += c;
        hash[3] += d;
        hash[4] += e;
        hash[5] += f;
        hash[6] += g;
        hash[7] += h;
    }

    constexpr char hex[] = "0123456789abcdef";
    std::string result;
    result.reserve(64U);
    for (const std::uint32_t word : hash) {
        for (int shift = 28; shift >= 0; shift -= 4) {
            const std::uint32_t digit =
                (word >> static_cast<std::uint32_t>(shift)) & 0x0fU;
            result.push_back(hex[digit]);
        }
    }
    return result;
}

Environment current_environment() {
    Environment environment;

#if defined(_WIN32)
    environment.operating_system = "windows";
#elif defined(__APPLE__)
    environment.operating_system = "macos";
#elif defined(__linux__)
    environment.operating_system = "linux";
#else
    environment.operating_system = "unknown";
#endif

#if defined(_M_X64) || defined(__x86_64__)
    environment.architecture = "x86_64";
#elif defined(_M_ARM64) || defined(__aarch64__)
    environment.architecture = "aarch64";
#elif defined(_M_IX86) || defined(__i386__)
    environment.architecture = "x86";
#elif defined(__arm__) || defined(_M_ARM)
    environment.architecture = "arm";
#else
    environment.architecture = "unknown";
#endif

#if defined(__clang__)
    environment.compiler = "clang";
    environment.compiler_version =
        std::to_string(__clang_major__) + "." +
        std::to_string(__clang_minor__) + "." +
        std::to_string(__clang_patchlevel__);
#elif defined(_MSC_VER)
    environment.compiler = "msvc";
    environment.compiler_version = std::to_string(_MSC_VER);
#elif defined(__GNUC__)
    environment.compiler = "gcc";
    environment.compiler_version =
        std::to_string(__GNUC__) + "." +
        std::to_string(__GNUC_MINOR__) + "." +
        std::to_string(__GNUC_PATCHLEVEL__);
#else
    environment.compiler = "unknown";
    environment.compiler_version = "unknown";
#endif

#ifdef NDEBUG
    environment.build_type = "release";
#else
    environment.build_type = "debug";
#endif

    return environment;
}

EnvironmentFingerprint fingerprint_environment(const Environment& environment) {
    return EnvironmentFingerprint{environment, sha256(environment_payload(environment))};
}

std::uint64_t derive_stage_seed(std::uint64_t root_seed, std::string_view stage) {
    if (stage.empty()) {
        throw std::invalid_argument("stage name must not be empty");
    }

    std::string payload;
    append_component(payload, "lumen.repro.stage-seed.v1");
    append_component(payload, decimal_seed(root_seed));
    append_component(payload, stage);

    const std::string digest = sha256(payload);
    std::uint64_t result = 0;
    for (std::size_t index = 0; index < 16U; ++index) {
        result = (result << 4U) |
                 static_cast<std::uint64_t>(hex_value(digest[index]));
    }
    return result;
}

RunManifest build_manifest(const RunInputs& inputs) {
    if (inputs.code_version.empty()) {
        throw std::invalid_argument("code version must not be empty");
    }

    for (const auto& [name, value] : inputs.hyperparameters) {
        (void)value;
        if (name.empty()) {
            throw std::invalid_argument("hyperparameter names must not be empty");
        }
    }

    RunManifest manifest;
    manifest.root_seed = inputs.root_seed;
    manifest.dataset_sha256 = sha256(inputs.synthetic_dataset_bytes);
    manifest.config_sha256 = sha256(inputs.configuration_bytes);
    manifest.code_version = inputs.code_version;
    manifest.hyperparameters = inputs.hyperparameters;
    manifest.environment = fingerprint_environment(inputs.environment);

    std::set<std::string> seen_stages;
    for (const std::string& stage : inputs.stages) {
        if (stage.empty()) {
            throw std::invalid_argument("stage name must not be empty");
        }
        if (!seen_stages.insert(stage).second) {
            throw std::invalid_argument("stage names must be unique");
        }
        manifest.stage_seeds.emplace(stage, derive_stage_seed(inputs.root_seed, stage));
    }

    return manifest;
}

std::string canonical_json(const RunManifest& manifest) {
    std::string output;
    output.reserve(512U);

    output += "{\"schema_version\":";
    output += std::to_string(manifest.schema_version);
    output += ",\"synthetic_only\":";
    output += manifest.synthetic_only ? "true" : "false";
    output += ",\"root_seed\":";
    append_json_string(output, decimal_seed(manifest.root_seed));
    output += ",\"dataset_sha256\":";
    append_json_string(output, manifest.dataset_sha256);
    output += ",\"config_sha256\":";
    append_json_string(output, manifest.config_sha256);
    output += ",\"code_version\":";
    append_json_string(output, manifest.code_version);

    output += ",\"hyperparameters\":{";
    bool first = true;
    for (const auto& [name, value] : manifest.hyperparameters) {
        if (!first) {
            output.push_back(',');
        }
        first = false;
        append_json_string(output, name);
        output.push_back(':');
        append_json_string(output, value);
    }
    output.push_back('}');

    output += ",\"stage_seeds\":{";
    first = true;
    for (const auto& [stage, seed] : manifest.stage_seeds) {
        if (!first) {
            output.push_back(',');
        }
        first = false;
        append_json_string(output, stage);
        output.push_back(':');
        append_json_string(output, decimal_seed(seed));
    }
    output.push_back('}');

    output += ",\"environment\":{\"operating_system\":";
    append_json_string(output, manifest.environment.details.operating_system);
    output += ",\"architecture\":";
    append_json_string(output, manifest.environment.details.architecture);
    output += ",\"compiler\":";
    append_json_string(output, manifest.environment.details.compiler);
    output += ",\"compiler_version\":";
    append_json_string(output, manifest.environment.details.compiler_version);
    output += ",\"build_type\":";
    append_json_string(output, manifest.environment.details.build_type);
    output += ",\"sha256\":";
    append_json_string(output, manifest.environment.sha256);
    output += "}}";

    return output;
}

std::vector<std::string> diff_manifests(const RunManifest& expected,
                                        const RunManifest& actual) {
    std::vector<std::string> differences;

    if (expected.schema_version != actual.schema_version) {
        differences.emplace_back("schema_version");
    }
    if (expected.synthetic_only != actual.synthetic_only) {
        differences.emplace_back("synthetic_only");
    }
    if (expected.root_seed != actual.root_seed) {
        differences.emplace_back("root_seed");
    }
    if (expected.dataset_sha256 != actual.dataset_sha256) {
        differences.emplace_back("dataset_sha256");
    }
    if (expected.config_sha256 != actual.config_sha256) {
        differences.emplace_back("config_sha256");
    }
    if (expected.code_version != actual.code_version) {
        differences.emplace_back("code_version");
    }
    if (expected.hyperparameters != actual.hyperparameters) {
        differences.emplace_back("hyperparameters");
    }
    if (expected.stage_seeds != actual.stage_seeds) {
        differences.emplace_back("stage_seeds");
    }

    const Environment& left = expected.environment.details;
    const Environment& right = actual.environment.details;
    if (left.operating_system != right.operating_system) {
        differences.emplace_back("environment.operating_system");
    }
    if (left.architecture != right.architecture) {
        differences.emplace_back("environment.architecture");
    }
    if (left.compiler != right.compiler) {
        differences.emplace_back("environment.compiler");
    }
    if (left.compiler_version != right.compiler_version) {
        differences.emplace_back("environment.compiler_version");
    }
    if (left.build_type != right.build_type) {
        differences.emplace_back("environment.build_type");
    }
    if (expected.environment.sha256 != actual.environment.sha256) {
        differences.emplace_back("environment.sha256");
    }

    return differences;
}

bool verify_same_manifest(const RunManifest& expected, const RunManifest& actual) {
    return diff_manifests(expected, actual).empty();
}

std::string ci_gate_report(const RunManifest& expected, const RunManifest& actual) {
    const std::vector<std::string> differences = diff_manifests(expected, actual);
    if (differences.empty()) {
        return "CI_GATE PASS: reproducibility manifests match.";
    }

    std::string report = "CI_GATE FAIL: ";
    report += std::to_string(differences.size());
    report += " manifest difference(s): ";
    for (std::size_t index = 0; index < differences.size(); ++index) {
        if (index != 0U) {
            report += ", ";
        }
        report += differences[index];
    }
    report.push_back('.');
    return report;
}

std::string artifact_name(const RunManifest& manifest) {
    const std::string digest = sha256(canonical_json(manifest));
    return "lumen-" + safe_version(manifest.code_version) + "-" +
           digest.substr(0, 16U) + ".manifest";
}

}  // namespace lumen::repro

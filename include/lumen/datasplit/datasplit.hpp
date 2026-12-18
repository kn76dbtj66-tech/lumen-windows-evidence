#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::datasplit {

enum class Partition : std::uint8_t {
    train = 0,
    validation = 1,
    test = 2
};

enum class LeakageKind : std::uint8_t {
    show = 0,
    artist = 1
};

struct Sample {
    std::string id;
    std::string situation;
    std::string show;
    std::string artist;
};

struct Ratios {
    double train{0.70};
    double validation{0.15};
    double test{0.15};
};

struct Config {
    std::uint64_t seed{0};
    Ratios ratios{};
};

struct Assignment {
    Sample sample;
    Partition partition{Partition::train};
};

struct Manifest {
    std::uint32_t version{1};
    std::uint64_t seed{0};
    Ratios ratios{};
    std::vector<Assignment> assignments;
};

struct SplitResult {
    bool ok{false};
    Manifest manifest;
    std::string error;
};

struct EncodeResult {
    bool ok{false};
    std::string text;
    std::string error;
};

struct DecodeResult {
    bool ok{false};
    Manifest manifest;
    std::string error;
};

struct LeakageFinding {
    LeakageKind kind{LeakageKind::show};
    std::string value;
    std::vector<std::string> sample_ids;
    // Indexed in train, validation, test order.
    std::array<bool, 3> partitions{};
};

struct LeakageReport {
    std::vector<LeakageFinding> findings;

    [[nodiscard]] bool clean() const noexcept;
};

struct SituationCoverage {
    std::string situation;
    // Indexed in train, validation, test order.
    std::array<std::size_t, 3> counts{};
    std::array<bool, 3> below_minimum{};
};

struct CoverageReport {
    std::size_t sample_count{0};
    std::size_t minimum_per_partition{1};
    std::vector<SituationCoverage> situations;

    [[nodiscard]] bool complete() const noexcept;
};

// Ratios must be finite, non-negative, and sum to 1 within 1e-9.
[[nodiscard]] bool validRatios(const Ratios& ratios,
                               std::string* error = nullptr);

// Assigns samples independently within each situation using largest-remainder
// quotas and a stable hash of seed, situation, and sample ID. Input order and
// standard-library random-number implementations do not affect the result.
[[nodiscard]] SplitResult createSplit(const std::vector<Sample>& samples,
                                      const Config& config = Config{});

[[nodiscard]] bool validateManifest(const Manifest& manifest,
                                    std::string* error = nullptr);

// Version 1 uses a deterministic, line-oriented format with hex-encoded
// string fields, so whitespace and arbitrary string bytes round-trip safely.
[[nodiscard]] EncodeResult encodeManifest(const Manifest& manifest);
[[nodiscard]] DecodeResult decodeManifest(std::string_view encoded);

// Non-empty show and artist values are matched exactly, including case.
[[nodiscard]] LeakageReport detectLeakage(const Manifest& manifest);

// A situation is covered when it has at least minimum_per_partition samples
// in each partition. An empty manifest is never considered complete.
[[nodiscard]] CoverageReport auditCoverage(
    const Manifest& manifest,
    std::size_t minimum_per_partition = 1);

}  // namespace lumen::datasplit

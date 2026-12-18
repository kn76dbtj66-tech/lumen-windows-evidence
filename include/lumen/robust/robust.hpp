#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::robust {

using Bytes = std::vector<std::uint8_t>;
using Coverage = std::vector<std::uint64_t>;

enum class MutationKind : std::uint8_t {
    Noop = 0,
    BitFlip,
    ByteSet,
    Insert,
    Erase,
    Duplicate,
    Swap,
    Truncate
};

struct FuzzCase {
    std::uint64_t seed = 0;
    std::uint64_t index = 0;
    MutationKind mutation = MutationKind::Noop;
    Bytes bytes;

    friend bool operator==(const FuzzCase&, const FuzzCase&) = default;
};

// Each generated case is a deterministic, single mutation of the bounded base.
[[nodiscard]] std::vector<FuzzCase> generate_cases(
    std::span<const std::uint8_t> base,
    std::uint64_t seed,
    std::size_t count,
    std::size_t max_bytes = 4096);

enum class RunState : std::uint8_t {
    NotStarted = 0,
    Returned,
    Crashed,
    TimedOut,
    StillRunning
};

struct RunObservation {
    RunState state = RunState::NotStarted;
    std::uint64_t elapsed_ticks = 0;
};

enum class ClassificationKind : std::uint8_t {
    Pass = 0,
    Crash,
    Hang,
    Inconclusive,
    NotRun
};

struct Classification {
    ClassificationKind kind = ClassificationKind::NotRun;
};

[[nodiscard]] Classification classify(
    const RunObservation& observation,
    std::uint64_t hang_threshold_ticks);

struct CorpusEntry {
    FuzzCase test_case;
    Coverage coverage;
    ClassificationKind classification = ClassificationKind::Pass;

    friend bool operator==(const CorpusEntry&, const CorpusEntry&) = default;
};

// Greedily retains entries covering every input coverage ID and classification.
[[nodiscard]] std::vector<CorpusEntry> minimize_corpus(
    std::span<const CorpusEntry> corpus);

struct RegressionCase {
    std::string id;
    FuzzCase test_case;
    ClassificationKind expected = ClassificationKind::Crash;
    Coverage coverage;
    std::string note;

    friend bool operator==(const RegressionCase&, const RegressionCase&) = default;
};

class RegressionRegistry {
public:
    // Rejects empty or duplicate IDs.
    [[nodiscard]] bool add(RegressionCase entry);
    [[nodiscard]] bool erase(std::string_view id);
    [[nodiscard]] const RegressionCase* find(std::string_view id) const noexcept;

    // Returns a copy sorted by ID for stable display and serialization.
    [[nodiscard]] std::vector<RegressionCase> snapshot() const;

private:
    std::vector<RegressionCase> entries_;
};

struct DecodeLimits {
    std::size_t max_encoded_bytes = std::size_t{128} * 1024U * 1024U;
    std::size_t max_entries = 100000;
    std::size_t max_bytes_per_case = std::size_t{1} * 1024U * 1024U;
    std::size_t max_coverage_per_case = 1000000;
    std::size_t max_total_payload_bytes = std::size_t{64} * 1024U * 1024U;
};

struct DecodeResult {
    std::vector<CorpusEntry> corpus;
    std::string error;

    [[nodiscard]] explicit operator bool() const noexcept {
        return error.empty();
    }
};

// Binary format: "LRC1", then little-endian 64-bit counts and fields.
[[nodiscard]] Bytes encode_corpus(std::span<const CorpusEntry> corpus);
[[nodiscard]] DecodeResult decode_corpus(
    std::span<const std::uint8_t> encoded,
    DecodeLimits limits = {});

} // namespace lumen::robust

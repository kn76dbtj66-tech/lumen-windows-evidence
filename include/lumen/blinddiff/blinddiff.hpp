#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::blinddiff {

struct AttributeKey {
    std::string fixture;
    std::string attribute;

    friend bool operator==(const AttributeKey&, const AttributeKey&) = default;
    friend bool operator<(const AttributeKey& lhs, const AttributeKey& rhs) {
        if (lhs.fixture != rhs.fixture) {
            return lhs.fixture < rhs.fixture;
        }
        return lhs.attribute < rhs.attribute;
    }
};

using ProgrammerState = std::map<AttributeKey, double>;

enum class ChangeKind {
    Added,   // Present in the blind buffer only.
    Removed, // Present in live state only.
    Changed  // Present in both, with different values.
};

struct DiffEntry {
    AttributeKey key;
    ChangeKind kind{};
    std::optional<double> live_value;
    std::optional<double> blind_value;

    friend bool operator==(const DiffEntry&, const DiffEntry&) = default;
};

struct Diff {
    std::vector<DiffEntry> entries;

    friend bool operator==(const Diff&, const Diff&) = default;
};

// Throws std::invalid_argument for empty keys or non-finite values.
Diff compute_diff(const ProgrammerState& live, const ProgrammerState& blind);

// Encodes a canonical LBD1 text diff. Throws std::invalid_argument if entries
// are malformed, duplicated, or not sorted by fixture and attribute.
std::string encode_diff(const Diff& diff);

struct DecodeResult {
    Diff diff;
    std::string error;

    explicit operator bool() const noexcept {
        return error.empty();
    }
};

DecodeResult decode_diff(std::string_view encoded);

enum class MergeStrategy {
    KeepLive,
    KeepBlind,
    PerAttribute
};

enum class Side {
    Live,
    Blind
};

struct MergePolicy {
    MergeStrategy strategy{MergeStrategy::KeepLive};
    std::map<AttributeKey, Side> per_attribute;
};

struct PlannedEntry {
    DiffEntry difference;
    std::optional<Side> resolution;

    // True when a per-attribute conflict has no resolution yet.
    bool conflict{};

    friend bool operator==(const PlannedEntry&, const PlannedEntry&) = default;
};

struct MergePlan {
    std::vector<PlannedEntry> entries;

    friend bool operator==(const MergePlan&, const MergePlan&) = default;
};

MergePlan make_merge_plan(const Diff& diff, const MergePolicy& policy);

struct VirtualApplyResult {
    ProgrammerState state;
    std::vector<AttributeKey> unresolved_conflicts;
};

// Returns a copy with resolved choices applied. This function has no output
// or hardware access; unresolved entries leave the copied state unchanged.
VirtualApplyResult apply_to_virtual(
    const ProgrammerState& base,
    const MergePlan& plan);

} // namespace lumen::blinddiff

#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::appendlog {

using Checksum = std::uint64_t;

struct Entry {
    std::uint64_t seq{0};
    std::uint64_t timestamp{0};
    std::string kind;
    std::string payload;
    Checksum checksum{0};
};

struct Summary {
    std::uint64_t entry_count{0};
    std::uint64_t last_seq{0};
    std::uint64_t last_timestamp{0};
    Checksum head_checksum{0};
    std::string last_kind;
    std::string last_payload;
    std::map<std::string, std::uint64_t> kind_counts;
};

struct CompactionPlan {
    bool needed{false};
    std::size_t entries_to_compact{0};
    std::uint64_t compact_through_seq{0};
    // Zero means the plan retains no entries.
    std::uint64_t retain_from_seq{0};
    // Summary and chain anchor for the prefix being compacted.
    Summary checkpoint;
    Checksum chain_anchor{0};
    std::vector<Entry> retained_entries;
};

class Journal {
public:
    // Timestamps are caller-supplied integers; UTC epoch milliseconds are
    // recommended. Kind must be non-empty. Payload may contain arbitrary bytes.
    const Entry& append(std::uint64_t timestamp,
                        std::string kind,
                        std::string payload);

    [[nodiscard]] Summary replay() const;
    [[nodiscard]] CompactionPlan plan_compaction(
        std::size_t retain_recent) const;
    [[nodiscard]] const std::vector<Entry>& entries() const noexcept;

private:
    std::vector<Entry> entries_;
};

struct DecodeResult {
    Journal journal;
    // True when an invalid or incomplete suffix was discarded.
    bool recovered{false};
    // Length of the valid prefix in the original input. A caller recovering
    // a backing store can truncate it to this offset.
    std::size_t valid_bytes{0};
    std::string error;
};

// Canonical text encoding: one version header followed by newline-terminated
// records. Kind and payload are hex encoded, so arbitrary payload bytes work.
[[nodiscard]] std::string encode(const Journal& journal);

// Decodes complete, checksum-valid records in order. On the first invalid or
// incomplete record, the remaining suffix is discarded.
[[nodiscard]] DecodeResult decode(std::string_view bytes);

}  // namespace lumen::appendlog

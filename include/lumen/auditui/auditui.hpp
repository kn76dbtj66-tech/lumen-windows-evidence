#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::auditui {

inline constexpr std::string_view kGenesisHash =
    "0000000000000000000000000000000000000000000000000000000000000000";

struct AuditEntry {
    std::int64_t time_ms = 0;
    std::string user;
    std::string action;
    std::string target;
    std::string result;
    std::string previous_hash;
    std::string hash;
};

struct Filter {
    std::optional<std::string> user;
    std::optional<std::string> action;
    std::optional<std::int64_t> from_time_ms;
    std::optional<std::int64_t> to_time_ms;
    std::string search;
};

struct PageRequest {
    std::size_t offset = 0;
    std::size_t limit = 50;
};

struct Page {
    std::vector<AuditEntry> entries;
    std::size_t total_matches = 0;
    std::size_t offset = 0;
    std::size_t limit = 0;
    bool has_more = false;
};

enum class VerificationError {
    None,
    PreviousHashMismatch,
    EntryHashMismatch
};

struct VerifyResult {
    bool valid = true;
    std::size_t index = 0;
    VerificationError error = VerificationError::None;
    std::string expected;
    std::string actual;
};

struct RetentionPolicy {
    std::int64_t max_age_ms = 0;
    std::size_t minimum_entries = 0;
};

struct RetentionPlan {
    bool valid = true;
    std::int64_t cutoff_ms = 0;
    std::size_t prefix_count = 0;
    std::size_t retained_count = 0;
    bool requires_checkpoint = false;
    std::string checkpoint_hash = std::string(kGenesisHash);
    std::vector<std::size_t> entry_indices;
    std::string reason;
};

class AuditTrail {
public:
    const AuditEntry& append(AuditEntry entry);

    const std::vector<AuditEntry>& entries() const noexcept;
    std::size_t size() const noexcept;

    Page query(const Filter& filter = {},
               PageRequest page = {}) const;

    // Exports every matching entry, independent of pagination.
    std::string export_csv(const Filter& filter = {},
                           bool include_header = true) const;

    VerifyResult verify() const;

    // A non-genesis initial_hash acts as a trusted checkpoint for a retained
    // suffix of a previously verified chain.
    static VerifyResult verify_entries(
        const std::vector<AuditEntry>& entries,
        std::string_view initial_hash = kGenesisHash);

    // Plans removal of an eligible chain prefix. It does not delete entries.
    RetentionPlan plan_retention(RetentionPolicy policy,
                                 std::int64_t now_ms) const;

private:
    std::vector<AuditEntry> entries_;
};

} // namespace lumen::auditui

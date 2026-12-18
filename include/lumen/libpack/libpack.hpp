#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::libpack {

struct PackManifest {
    std::string name;
    std::string version;
    std::string author;
    std::string license;
    std::size_t fixtures_count{0};

    friend bool operator==(const PackManifest&, const PackManifest&) = default;
};

struct FixtureEntry {
    std::string id;
    std::string payload;
    std::string checksum;

    friend bool operator==(const FixtureEntry&, const FixtureEntry&) = default;
};

struct Pack {
    PackManifest manifest;
    std::vector<FixtureEntry> fixtures;

    friend bool operator==(const Pack&, const Pack&) = default;
};

enum class VersionOrder {
    Less,
    Equal,
    Greater,
    Invalid
};

enum class Operation {
    Install,
    Update,
    Remove,
    Rollback
};

enum class PlanStatus {
    Ready,
    NoChanges,
    InvalidPack,
    InvalidState,
    InvalidRequest,
    NotInstalled,
    AlreadyInstalled,
    VersionNotNewer,
    Conflict,
    NoRollback
};

enum class ChangeKind {
    Add,
    Replace,
    Remove
};

struct FixtureConflict {
    std::string fixture_id;
    std::string first_hash;
    std::string second_hash;
    std::string first_pack;
    std::string second_pack;
};

struct FixtureChange {
    std::string fixture_id;
    ChangeKind kind{ChangeKind::Add};
    std::string before_hash;
    std::string after_hash;
};

struct Plan {
    Operation operation{Operation::Install};
    PlanStatus status{PlanStatus::InvalidRequest};
    std::string message;
    std::vector<FixtureChange> changes;
    std::vector<FixtureConflict> conflicts;

    // Plans carry value snapshots, so callers can inspect or persist them offline.
    std::vector<Pack> state_before;
    std::vector<Pack> state_after;

    [[nodiscard]] bool ready() const noexcept;
};

[[nodiscard]] std::string checksum(std::string_view bytes);
[[nodiscard]] FixtureEntry make_entry(std::string id, std::string payload);
[[nodiscard]] bool verify_entry(const FixtureEntry& entry);
[[nodiscard]] bool validate_pack(const Pack& pack, std::string* reason = nullptr);

// Versions are dot-separated nonnegative integers; missing trailing parts are zero.
[[nodiscard]] VersionOrder compare_versions(std::string_view lhs,
                                            std::string_view rhs);

[[nodiscard]] Plan plan_install(const std::vector<Pack>& installed,
                                const Pack& incoming);
[[nodiscard]] Plan plan_update(const std::vector<Pack>& installed,
                               const Pack& incoming);
[[nodiscard]] Plan plan_remove(const std::vector<Pack>& installed,
                               std::string_view pack_name);
[[nodiscard]] Plan plan_rollback(const Plan& original);

[[nodiscard]] const char* to_string(VersionOrder value) noexcept;
[[nodiscard]] const char* to_string(Operation value) noexcept;
[[nodiscard]] const char* to_string(PlanStatus value) noexcept;
[[nodiscard]] const char* to_string(ChangeKind value) noexcept;

}  // namespace lumen::libpack

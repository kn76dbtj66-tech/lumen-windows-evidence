#include "lumen/libpack/libpack.hpp"

#include <iterator>
#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace lumen::libpack {
namespace {

bool has_non_whitespace(std::string_view value) {
    for (const char character : value) {
        if (character != ' ' && character != '\t' && character != '\n' &&
            character != '\r' && character != '\f' && character != '\v') {
            return true;
        }
    }
    return false;
}

void set_reason(std::string* reason, const std::string& value) {
    if (reason != nullptr) {
        *reason = value;
    }
}

bool parse_version(std::string_view version,
                   std::vector<std::string_view>& parts) {
    parts.clear();
    if (version.empty()) {
        return false;
    }

    std::size_t start = 0;
    for (std::size_t index = 0; index <= version.size(); ++index) {
        if (index != version.size() && version[index] != '.') {
            const char character = version[index];
            if (character < '0' || character > '9') {
                return false;
            }
            continue;
        }

        if (index == start) {
            return false;
        }
        parts.push_back(version.substr(start, index - start));
        start = index + 1;
    }
    return !parts.empty();
}

std::string_view without_leading_zeroes(std::string_view part) {
    while (part.size() > 1 && part.front() == '0') {
        part.remove_prefix(1);
    }
    return part;
}

Pack canonical_pack(Pack pack) {
    std::sort(pack.fixtures.begin(), pack.fixtures.end(),
              [](const FixtureEntry& lhs, const FixtureEntry& rhs) {
                  return lhs.id < rhs.id;
              });
    return pack;
}

bool same_pack(const Pack& lhs, const Pack& rhs) {
    return lhs == rhs;
}

std::vector<FixtureConflict> find_conflicts(const std::vector<Pack>& packs) {
    struct SeenFixture {
        std::string hash;
        std::string pack_name;
    };

    std::map<std::string, SeenFixture> seen;
    std::vector<FixtureConflict> conflicts;

    for (const Pack& pack : packs) {
        for (const FixtureEntry& entry : pack.fixtures) {
            const auto [position, inserted] =
                seen.emplace(entry.id,
                             SeenFixture{entry.checksum, pack.manifest.name});
            if (!inserted && position->second.hash != entry.checksum) {
                conflicts.push_back(FixtureConflict{
                    entry.id,
                    position->second.hash,
                    entry.checksum,
                    position->second.pack_name,
                    pack.manifest.name});
            }
        }
    }

    std::sort(conflicts.begin(), conflicts.end(),
              [](const FixtureConflict& lhs, const FixtureConflict& rhs) {
                  return std::tie(lhs.fixture_id, lhs.first_pack,
                                  lhs.second_pack, lhs.first_hash,
                                  lhs.second_hash) <
                         std::tie(rhs.fixture_id, rhs.first_pack,
                                  rhs.second_pack, rhs.first_hash,
                                  rhs.second_hash);
              });
    return conflicts;
}

bool normalize_state(const std::vector<Pack>& input,
                     std::vector<Pack>& output,
                     std::vector<FixtureConflict>& conflicts,
                     std::string& reason) {
    output = input;
    conflicts.clear();

    for (Pack& pack : output) {
        std::string pack_reason;
        if (!validate_pack(pack, &pack_reason)) {
            reason = "invalid installed pack '" + pack.manifest.name +
                     "': " + pack_reason;
            return false;
        }
        pack = canonical_pack(std::move(pack));
    }

    std::sort(output.begin(), output.end(),
              [](const Pack& lhs, const Pack& rhs) {
                  if (lhs.manifest.name != rhs.manifest.name) {
                      return lhs.manifest.name < rhs.manifest.name;
                  }
                  return lhs.manifest.version < rhs.manifest.version;
              });

    for (std::size_t index = 1; index < output.size(); ++index) {
        if (output[index - 1].manifest.name == output[index].manifest.name) {
            reason = "multiple installed versions of pack '" +
                     output[index].manifest.name + "'";
            return false;
        }
    }

    conflicts = find_conflicts(output);
    if (!conflicts.empty()) {
        reason = "installed packs contain fixture hash conflicts";
        return false;
    }
    reason.clear();
    return true;
}

using FixtureMap = std::map<std::string, std::string>;

FixtureMap aggregate_fixtures(const std::vector<Pack>& packs) {
    FixtureMap fixtures;
    for (const Pack& pack : packs) {
        for (const FixtureEntry& entry : pack.fixtures) {
            fixtures.emplace(entry.id, entry.checksum);
        }
    }
    return fixtures;
}

std::vector<FixtureChange> diff_fixtures(const std::vector<Pack>& before,
                                         const std::vector<Pack>& after) {
    const FixtureMap old_fixtures = aggregate_fixtures(before);
    const FixtureMap new_fixtures = aggregate_fixtures(after);
    std::vector<FixtureChange> changes;

    auto old_position = old_fixtures.begin();
    auto new_position = new_fixtures.begin();

    while (old_position != old_fixtures.end() ||
           new_position != new_fixtures.end()) {
        if (new_position == new_fixtures.end() ||
            (old_position != old_fixtures.end() &&
             old_position->first < new_position->first)) {
            changes.push_back(FixtureChange{old_position->first,
                                            ChangeKind::Remove,
                                            old_position->second,
                                            {}});
            ++old_position;
        } else if (old_position == old_fixtures.end() ||
                   new_position->first < old_position->first) {
            changes.push_back(FixtureChange{new_position->first,
                                            ChangeKind::Add,
                                            {},
                                            new_position->second});
            ++new_position;
        } else {
            if (old_position->second != new_position->second) {
                changes.push_back(FixtureChange{old_position->first,
                                                ChangeKind::Replace,
                                                old_position->second,
                                                new_position->second});
            }
            ++old_position;
            ++new_position;
        }
    }
    return changes;
}

Plan failed_plan(Operation operation, PlanStatus status,
                 const std::string& message,
                 const std::vector<Pack>& before,
                 const std::vector<FixtureConflict>& conflicts) {
    Plan plan;
    plan.operation = operation;
    plan.status = status;
    plan.message = message;
    plan.conflicts = conflicts;
    plan.state_before = before;
    plan.state_after = before;
    return plan;
}

Plan successful_plan(Operation operation, const std::string& message,
                     const std::vector<Pack>& before,
                     const std::vector<Pack>& after) {
    Plan plan;
    plan.operation = operation;
    plan.status = PlanStatus::Ready;
    plan.message = message;
    plan.state_before = before;
    plan.state_after = after;
    plan.changes = diff_fixtures(before, after);
    return plan;
}

}  // namespace

bool Plan::ready() const noexcept {
    return status == PlanStatus::Ready;
}

std::string checksum(std::string_view bytes) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (const char character : bytes) {
        hash ^= static_cast<unsigned char>(character);
        hash *= 1099511628211ULL;
    }

    constexpr char digits[] = "0123456789abcdef";
    char output[16];
    for (std::size_t index = 0; index < 16; ++index) {
        const std::size_t position = 15 - index;
        output[position] = digits[hash & 0x0fU];
        hash >>= 4U;
    }
    return std::string(output, sizeof(output));
}

FixtureEntry make_entry(std::string id, std::string payload) {
    FixtureEntry entry;
    entry.id = std::move(id);
    entry.checksum = checksum(payload);
    entry.payload = std::move(payload);
    return entry;
}

bool verify_entry(const FixtureEntry& entry) {
    return has_non_whitespace(entry.id) &&
           entry.checksum == checksum(entry.payload);
}

bool validate_pack(const Pack& pack, std::string* reason) {
    if (!has_non_whitespace(pack.manifest.name)) {
        set_reason(reason, "pack name is empty");
        return false;
    }
    if (compare_versions(pack.manifest.version, pack.manifest.version) !=
        VersionOrder::Equal) {
        set_reason(reason, "pack version must be dot-separated integers");
        return false;
    }
    if (!has_non_whitespace(pack.manifest.author)) {
        set_reason(reason, "pack author is empty");
        return false;
    }
    if (!has_non_whitespace(pack.manifest.license)) {
        set_reason(reason, "pack license is empty");
        return false;
    }
    if (pack.manifest.fixtures_count != pack.fixtures.size()) {
        set_reason(reason, "manifest fixture count does not match entries");
        return false;
    }

    std::set<std::string> ids;
    for (const FixtureEntry& entry : pack.fixtures) {
        if (!verify_entry(entry)) {
            set_reason(reason, "fixture entry has an empty id or bad checksum");
            return false;
        }
        if (!ids.insert(entry.id).second) {
            set_reason(reason, "duplicate fixture id '" + entry.id + "'");
            return false;
        }
    }

    set_reason(reason, {});
    return true;
}

VersionOrder compare_versions(std::string_view lhs, std::string_view rhs) {
    std::vector<std::string_view> lhs_parts;
    std::vector<std::string_view> rhs_parts;
    if (!parse_version(lhs, lhs_parts) || !parse_version(rhs, rhs_parts)) {
        return VersionOrder::Invalid;
    }

    const std::size_t count = std::max(lhs_parts.size(), rhs_parts.size());
    for (std::size_t index = 0; index < count; ++index) {
        const std::string_view lhs_part =
            index < lhs_parts.size() ? lhs_parts[index] : "0";
        const std::string_view rhs_part =
            index < rhs_parts.size() ? rhs_parts[index] : "0";
        const std::string_view lhs_number = without_leading_zeroes(lhs_part);
        const std::string_view rhs_number = without_leading_zeroes(rhs_part);

        if (lhs_number.size() < rhs_number.size()) {
            return VersionOrder::Less;
        }
        if (lhs_number.size() > rhs_number.size()) {
            return VersionOrder::Greater;
        }
        if (lhs_number < rhs_number) {
            return VersionOrder::Less;
        }
        if (lhs_number > rhs_number) {
            return VersionOrder::Greater;
        }
    }
    return VersionOrder::Equal;
}

Plan plan_install(const std::vector<Pack>& installed, const Pack& incoming) {
    std::vector<Pack> before;
    std::vector<FixtureConflict> state_conflicts;
    std::string reason;
    if (!normalize_state(installed, before, state_conflicts, reason)) {
        return failed_plan(Operation::Install, PlanStatus::InvalidState,
                           reason, before, state_conflicts);
    }

    if (!validate_pack(incoming, &reason)) {
        return failed_plan(Operation::Install, PlanStatus::InvalidPack, reason,
                           before, {});
    }

    const auto existing =
        std::find_if(before.begin(), before.end(), [&](const Pack& pack) {
            return pack.manifest.name == incoming.manifest.name;
        });
    if (existing != before.end()) {
        return failed_plan(Operation::Install, PlanStatus::AlreadyInstalled,
                           "pack is already installed", before, {});
    }

    std::vector<Pack> candidate = before;
    candidate.push_back(canonical_pack(incoming));

    std::vector<Pack> after;
    std::vector<FixtureConflict> conflicts;
    if (!normalize_state(candidate, after, conflicts, reason)) {
        const PlanStatus status = conflicts.empty() ? PlanStatus::InvalidState
                                                    : PlanStatus::Conflict;
        return failed_plan(Operation::Install, status, reason, before,
                           conflicts);
    }
    return successful_plan(Operation::Install, "install is ready", before,
                           after);
}

Plan plan_update(const std::vector<Pack>& installed, const Pack& incoming) {
    std::vector<Pack> before;
    std::vector<FixtureConflict> state_conflicts;
    std::string reason;
    if (!normalize_state(installed, before, state_conflicts, reason)) {
        return failed_plan(Operation::Update, PlanStatus::InvalidState, reason,
                           before, state_conflicts);
    }

    if (!validate_pack(incoming, &reason)) {
        return failed_plan(Operation::Update, PlanStatus::InvalidPack, reason,
                           before, {});
    }

    const auto existing =
        std::find_if(before.begin(), before.end(), [&](const Pack& pack) {
            return pack.manifest.name == incoming.manifest.name;
        });
    if (existing == before.end()) {
        return failed_plan(Operation::Update, PlanStatus::NotInstalled,
                           "pack is not installed", before, {});
    }

    const VersionOrder order =
        compare_versions(incoming.manifest.version, existing->manifest.version);
    if (order == VersionOrder::Invalid || order == VersionOrder::Less) {
        return failed_plan(Operation::Update, PlanStatus::VersionNotNewer,
                           "update version is not newer", before, {});
    }
    if (order == VersionOrder::Equal) {
        const Pack normalized_incoming = canonical_pack(incoming);
        if (same_pack(*existing, normalized_incoming)) {
            Plan plan = failed_plan(Operation::Update, PlanStatus::NoChanges,
                                    "pack is already at this version", before,
                                    {});
            return plan;
        }
        return failed_plan(Operation::Update, PlanStatus::VersionNotNewer,
                           "update version is not newer", before, {});
    }

    std::vector<Pack> candidate = before;
    const std::size_t position =
        static_cast<std::size_t>(std::distance(before.begin(), existing));
    candidate[position] = canonical_pack(incoming);

    std::vector<Pack> after;
    std::vector<FixtureConflict> conflicts;
    if (!normalize_state(candidate, after, conflicts, reason)) {
        const PlanStatus status = conflicts.empty() ? PlanStatus::InvalidState
                                                    : PlanStatus::Conflict;
        return failed_plan(Operation::Update, status, reason, before, conflicts);
    }
    return successful_plan(Operation::Update, "update is ready", before, after);
}

Plan plan_remove(const std::vector<Pack>& installed, std::string_view pack_name) {
    std::vector<Pack> before;
    std::vector<FixtureConflict> state_conflicts;
    std::string reason;
    if (!normalize_state(installed, before, state_conflicts, reason)) {
        return failed_plan(Operation::Remove, PlanStatus::InvalidState, reason,
                           before, state_conflicts);
    }
    if (!has_non_whitespace(pack_name)) {
        return failed_plan(Operation::Remove, PlanStatus::InvalidRequest,
                           "pack name is empty", before, {});
    }

    const auto existing =
        std::find_if(before.begin(), before.end(), [&](const Pack& pack) {
            return pack.manifest.name == pack_name;
        });
    if (existing == before.end()) {
        return failed_plan(Operation::Remove, PlanStatus::NotInstalled,
                           "pack is not installed", before, {});
    }

    std::vector<Pack> after = before;
    const std::size_t position =
        static_cast<std::size_t>(std::distance(before.begin(), existing));
    after.erase(after.begin() + static_cast<std::ptrdiff_t>(position));
    return successful_plan(Operation::Remove, "remove is ready", before, after);
}

Plan plan_rollback(const Plan& original) {
    if (!original.ready()) {
        return failed_plan(Operation::Rollback, PlanStatus::NoRollback,
                           "only a ready plan can be rolled back", {}, {});
    }

    std::vector<Pack> before;
    std::vector<FixtureConflict> conflicts;
    std::string reason;
    if (!normalize_state(original.state_after, before, conflicts, reason)) {
        return failed_plan(Operation::Rollback, PlanStatus::NoRollback,
                           "plan after-state is invalid: " + reason, {}, {});
    }

    std::vector<Pack> after;
    if (!normalize_state(original.state_before, after, conflicts, reason)) {
        return failed_plan(Operation::Rollback, PlanStatus::NoRollback,
                           "plan before-state is invalid: " + reason, before,
                           conflicts);
    }

    return successful_plan(Operation::Rollback, "rollback is ready", before,
                           after);
}

const char* to_string(VersionOrder value) noexcept {
    switch (value) {
        case VersionOrder::Less:
            return "less";
        case VersionOrder::Equal:
            return "equal";
        case VersionOrder::Greater:
            return "greater";
        case VersionOrder::Invalid:
            return "invalid";
    }
    return "invalid";
}

const char* to_string(Operation value) noexcept {
    switch (value) {
        case Operation::Install:
            return "install";
        case Operation::Update:
            return "update";
        case Operation::Remove:
            return "remove";
        case Operation::Rollback:
            return "rollback";
    }
    return "unknown";
}

const char* to_string(PlanStatus value) noexcept {
    switch (value) {
        case PlanStatus::Ready:
            return "ready";
        case PlanStatus::NoChanges:
            return "no changes";
        case PlanStatus::InvalidPack:
            return "invalid pack";
        case PlanStatus::InvalidState:
            return "invalid state";
        case PlanStatus::InvalidRequest:
            return "invalid request";
        case PlanStatus::NotInstalled:
            return "not installed";
        case PlanStatus::AlreadyInstalled:
            return "already installed";
        case PlanStatus::VersionNotNewer:
            return "version not newer";
        case PlanStatus::Conflict:
            return "conflict";
        case PlanStatus::NoRollback:
            return "no rollback";
    }
    return "unknown";
}

const char* to_string(ChangeKind value) noexcept {
    switch (value) {
        case ChangeKind::Add:
            return "add";
        case ChangeKind::Replace:
            return "replace";
        case ChangeKind::Remove:
            return "remove";
    }
    return "unknown";
}

}  // namespace lumen::libpack

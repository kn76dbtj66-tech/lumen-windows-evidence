#include "lumen/libpack/libpack.hpp"

#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace {

int checks = 0;
int passed = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (expression) {                                                     \
            ++passed;                                                         \
        } else {                                                              \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n";  \
        }                                                                     \
    } while (false)

using lumen::libpack::ChangeKind;
using lumen::libpack::FixtureEntry;
using lumen::libpack::Pack;
using lumen::libpack::PackManifest;
using lumen::libpack::Plan;
using lumen::libpack::PlanStatus;
using lumen::libpack::VersionOrder;

Pack make_pack(std::string name, std::string version,
               std::vector<FixtureEntry> fixtures) {
    Pack pack;
    pack.manifest = PackManifest{std::move(name), std::move(version), "LUMEN",
                                 "CC0-1.0", fixtures.size()};
    pack.fixtures = std::move(fixtures);
    return pack;
}

bool has_change(const Plan& plan, const std::string& fixture_id,
                ChangeKind kind) {
    for (const auto& change : plan.changes) {
        if (change.fixture_id == fixture_id && change.kind == kind) {
            return true;
        }
    }
    return false;
}

}  // namespace

int main() {
    using namespace lumen::libpack;

    CHECK(checksum("") == "cbf29ce484222325");
    CHECK(checksum("a") == "af63dc4c8601ec8c");

    FixtureEntry entry = make_entry("fixture.par", "payload-v1");
    CHECK(verify_entry(entry));
    entry.payload = "tampered";
    CHECK(!verify_entry(entry));

    Pack valid = make_pack("starter", "1.0", {make_entry("fixture.par", "one")});
    CHECK(validate_pack(valid));
    Pack bad_count = valid;
    ++bad_count.manifest.fixtures_count;
    CHECK(!validate_pack(bad_count));

    CHECK(compare_versions("1.2", "1.2.0") == VersionOrder::Equal);
    CHECK(compare_versions("1.2.1", "1.2") == VersionOrder::Greater);
    CHECK(compare_versions("2.0", "10.0") == VersionOrder::Less);
    CHECK(compare_versions("1..2", "1.0") == VersionOrder::Invalid);
    CHECK(compare_versions("0002.01", "2.1.0") == VersionOrder::Equal);

    const Pack first =
        make_pack("first", "1.0", {make_entry("shared", "same-data")});
    const Plan install = plan_install({}, first);
    CHECK(install.status == PlanStatus::Ready);
    CHECK(install.changes.size() == 1);
    CHECK(has_change(install, "shared", ChangeKind::Add));

    const Pack same_fixture =
        make_pack("second", "1.0", {make_entry("shared", "same-data")});
    const Plan same_hash_install = plan_install({first}, same_fixture);
    CHECK(same_hash_install.status == PlanStatus::Ready);
    CHECK(same_hash_install.changes.empty());

    const Pack conflicting =
        make_pack("third", "1.0", {make_entry("shared", "different-data")});
    const Plan conflict = plan_install({first}, conflicting);
    CHECK(conflict.status == PlanStatus::Conflict);
    CHECK(conflict.conflicts.size() == 1);
    CHECK(conflict.conflicts.front().fixture_id == "shared");

    const Pack old_pack =
        make_pack("moving", "1.0", {make_entry("head", "old")});
    const Pack new_pack = make_pack(
        "moving", "2.0",
        {make_entry("head", "new"), make_entry("extra", "added")});
    const Plan update = plan_update({old_pack}, new_pack);
    CHECK(update.status == PlanStatus::Ready);
    CHECK(has_change(update, "head", ChangeKind::Replace));
    CHECK(has_change(update, "extra", ChangeKind::Add));

    const Plan rollback = plan_rollback(update);
    CHECK(rollback.status == PlanStatus::Ready);
    CHECK(rollback.state_after.size() == 1);
    CHECK(rollback.state_after.front() == old_pack);
    CHECK(has_change(rollback, "head", ChangeKind::Replace));
    CHECK(has_change(rollback, "extra", ChangeKind::Remove));

    const Plan remove = plan_remove({first}, "first");
    CHECK(remove.status == PlanStatus::Ready);
    CHECK(has_change(remove, "shared", ChangeKind::Remove));
    const Plan remove_rollback = plan_rollback(remove);
    CHECK(remove_rollback.status == PlanStatus::Ready);
    CHECK(remove_rollback.state_after.size() == 1);

    CHECK(plan_update({old_pack}, old_pack).status == PlanStatus::NoChanges);
    CHECK(plan_update({new_pack}, old_pack).status ==
          PlanStatus::VersionNotNewer);
    CHECK(plan_remove({}, "missing").status == PlanStatus::NotInstalled);
    CHECK(plan_rollback(conflict).status == PlanStatus::NoRollback);

    if (passed == checks) {
        std::cout << "CHECK PASS " << passed << '/' << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << passed << '/' << checks << '\n';
    return 1;
}

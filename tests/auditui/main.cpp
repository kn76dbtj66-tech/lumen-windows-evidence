#include "lumen/auditui/auditui.hpp"

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

using lumen::auditui::AuditEntry;
using lumen::auditui::AuditTrail;
using lumen::auditui::Filter;
using lumen::auditui::PageRequest;
using lumen::auditui::RetentionPolicy;
using lumen::auditui::VerificationError;

namespace {

std::size_t checks = 0;
std::size_t passed = 0;

#define CHECK(condition)                                      \
    do {                                                      \
        ++checks;                                             \
        if (condition) {                                      \
            ++passed;                                         \
        } else {                                              \
            std::cerr << "CHECK FAIL " << __LINE__ << ": "   \
                      << #condition << '\n';                  \
        }                                                     \
    } while (false)

void add_entry(AuditTrail& trail, std::int64_t time_ms,
               const std::string& user, const std::string& action,
               const std::string& target, const std::string& result) {
    AuditEntry entry;
    entry.time_ms = time_ms;
    entry.user = user;
    entry.action = action;
    entry.target = target;
    entry.result = result;
    trail.append(std::move(entry));
}

} // namespace

int main() {
    AuditTrail trail;
    CHECK(trail.verify().valid);

    add_entry(trail, 10, "Alice", "set", "Studio Door", "ok");
    add_entry(trail, 20, "Bob", "set", "Studio Door", "ok");
    add_entry(trail, 30, "Alice", "fade", "Stage", "queued");
    add_entry(trail, 40, "Alice", "set", "studio door", "ok");

    CHECK(trail.size() == 4U);
    const auto verified = trail.verify();
    CHECK(verified.valid);
    CHECK(verified.error == VerificationError::None);

    AuditTrail reproducible;
    add_entry(reproducible, 10, "Alice", "set", "Studio Door", "ok");
    CHECK(reproducible.entries()[0].hash == trail.entries()[0].hash);

    Filter filter;
    filter.user = "Alice";
    filter.action = "set";
    filter.from_time_ms = 10;
    filter.to_time_ms = 40;
    filter.search = "DOOR";

    const auto page = trail.query(filter, PageRequest{0U, 10U});
    CHECK(page.total_matches == 2U);
    CHECK(page.entries.size() == 2U);
    CHECK(page.entries[0].time_ms == 10);
    CHECK(page.entries[1].time_ms == 40);
    CHECK(!page.has_more);

    const auto first_page = trail.query(filter, PageRequest{0U, 1U});
    CHECK(first_page.entries.size() == 1U);
    CHECK(first_page.has_more);

    const auto second_page = trail.query(filter, PageRequest{1U, 1U});
    CHECK(second_page.entries.size() == 1U);
    CHECK(second_page.entries[0].time_ms == 40);
    CHECK(!second_page.has_more);

    const auto past_end = trail.query(filter, PageRequest{99U, 5U});
    CHECK(past_end.entries.empty());
    CHECK(past_end.total_matches == 2U);
    CHECK(!past_end.has_more);

    Filter impossible_range;
    impossible_range.from_time_ms = 50;
    impossible_range.to_time_ms = 20;
    CHECK(trail.query(impossible_range).total_matches == 0U);

    auto tampered_entry = trail.entries();
    tampered_entry[0].result = "changed";
    const auto content_failure = AuditTrail::verify_entries(tampered_entry);
    CHECK(!content_failure.valid);
    CHECK(content_failure.index == 0U);
    CHECK(content_failure.error == VerificationError::EntryHashMismatch);

    auto tampered_link = trail.entries();
    tampered_link[1].previous_hash = "broken-link";
    const auto link_failure = AuditTrail::verify_entries(tampered_link);
    CHECK(!link_failure.valid);
    CHECK(link_failure.index == 1U);
    CHECK(link_failure.error == VerificationError::PreviousHashMismatch);

    AuditTrail csv_trail;
    add_entry(csv_trail, 5, "A,User", "show", "Desk, \"A\"", "ok");
    const std::string csv = csv_trail.export_csv();
    CHECK(csv.find("time_ms,user,action,target,result,previous_hash,hash\n") == 0U);
    CHECK(csv.find("\"A,User\"") != std::string::npos);
    CHECK(csv.find("\"\"A\"\"") != std::string::npos);
    CHECK(csv.find(csv_trail.entries()[0].hash) != std::string::npos);
    CHECK(csv_trail.export_csv({}, false).find("time_ms") == std::string::npos);

    AuditTrail retained_trail;
    add_entry(retained_trail, 10, "A", "one", "T1", "ok");
    add_entry(retained_trail, 20, "A", "two", "T2", "ok");
    add_entry(retained_trail, 30, "A", "three", "T3", "ok");

    const auto plan =
        retained_trail.plan_retention(RetentionPolicy{15, 2}, 35);
    CHECK(plan.valid);
    CHECK(plan.cutoff_ms == 20);
    CHECK(plan.prefix_count == 1U);
    CHECK(plan.retained_count == 2U);
    CHECK(plan.requires_checkpoint);
    CHECK(plan.entry_indices.size() == 1U);
    CHECK(plan.entry_indices[0] == 0U);
    CHECK(plan.checkpoint_hash == retained_trail.entries()[0].hash);

    std::vector<AuditEntry> suffix;
    for (std::size_t i = plan.prefix_count;
         i < retained_trail.entries().size(); ++i) {
        suffix.push_back(retained_trail.entries()[i]);
    }
    CHECK(AuditTrail::verify_entries(suffix, plan.checkpoint_hash).valid);

    const auto preserve_all =
        retained_trail.plan_retention(RetentionPolicy{15, 3}, 35);
    CHECK(preserve_all.prefix_count == 0U);
    CHECK(!preserve_all.requires_checkpoint);

    const auto invalid_policy =
        retained_trail.plan_retention(RetentionPolicy{-1, 0}, 35);
    CHECK(!invalid_policy.valid);
    CHECK(invalid_policy.retained_count == 3U);

    if (passed == checks) {
        std::cout << "CHECK PASS " << passed << "/" << checks << '\n';
        return 0;
    }

    std::cout << "CHECK FAIL " << passed << "/" << checks << '\n';
    return 1;
}

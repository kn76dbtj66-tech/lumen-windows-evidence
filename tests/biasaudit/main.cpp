#include "lumen/biasaudit/biasaudit.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {

using lumen::biasaudit::AuditReport;
using lumen::biasaudit::Dataset;
using lumen::biasaudit::DimensionAudit;
using lumen::biasaudit::Gate;
using lumen::biasaudit::Policy;
using lumen::biasaudit::Record;
using lumen::biasaudit::audit;

int checks = 0;
int passed = 0;

#define CHECK(expression)                                                   \
    do {                                                                    \
        ++checks;                                                           \
        if (expression) {                                                   \
            ++passed;                                                       \
        } else {                                                            \
            std::cerr << __FILE__ << ':' << __LINE__                       \
                      << ": CHECK failed: " #expression << '\n';            \
        }                                                                   \
    } while (false)

Record make_record(
    std::string id,
    std::string venue,
    std::string genre,
    std::string section,
    std::string energy,
    double intensity,
    bool strobe_heavy,
    std::vector<double> signature)
{
    return Record{
        std::move(id),
        std::move(venue),
        std::move(genre),
        std::move(section),
        std::move(energy),
        intensity,
        strobe_heavy,
        std::move(signature)
    };
}

Policy balanced_policy()
{
    Policy policy;
    policy.expected_venues = {"north", "south"};
    policy.expected_genres = {"ambient", "techno"};
    policy.expected_sections = {"wash", "beam"};
    policy.expected_energy_bands = {"low", "high"};
    return policy;
}

Dataset balanced_dataset()
{
    Dataset dataset;
    dataset.records.push_back(make_record(
        "r1", "north", "ambient", "wash", "low", 0.40, false, {0.0, 0.0}));
    dataset.records.push_back(make_record(
        "r2", "south", "ambient", "wash", "high", 0.45, false, {0.0, 1.0}));
    dataset.records.push_back(make_record(
        "r3", "north", "techno", "beam", "low", 0.50, false, {1.0, 0.0}));
    dataset.records.push_back(make_record(
        "r4", "south", "techno", "beam", "high", 0.55, false, {1.0, 1.0}));
    return dataset;
}

const DimensionAudit* find_dimension(
    const AuditReport& report,
    const std::string& name)
{
    for (const auto& dimension : report.dimensions) {
        if (dimension.name == name) {
            return &dimension;
        }
    }
    return nullptr;
}

bool has_check(const AuditReport& report, const std::string& code)
{
    for (const auto& check : report.checks) {
        if (check.code == code) {
            return true;
        }
    }
    return false;
}

void test_balanced_dataset_passes()
{
    const AuditReport report = audit(balanced_dataset(), balanced_policy());

    CHECK(report.overall == Gate::pass);
    CHECK(report.synthetic_only);
    CHECK(report.policy_valid);
    CHECK(report.dataset_record_count == 4);
    CHECK(report.dimensions.size() == 4);
    CHECK(report.exact_duplicate_pairs.empty());
    CHECK(report.near_duplicate_pairs.empty());
    CHECK(report.safety.strobe_heavy_count == 0);
    CHECK(report.safety.extreme_intensity_count == 0);

    for (const auto& dimension : report.dimensions) {
        CHECK(dimension.coverage_configured);
        CHECK(dimension.coverage == 1.0);
        CHECK(std::abs(dimension.normalized_entropy - 1.0) < 1e-12);
        CHECK(dimension.min_max_ratio == 1.0);
    }
}

void test_coverage_and_imbalance_metrics()
{
    Dataset dataset;
    dataset.records.push_back(make_record(
        "a1", "a", "g", "s", "e", 0.40, false, {0.0}));
    dataset.records.push_back(make_record(
        "a2", "a", "g", "s", "e", 0.41, false, {1.0}));
    dataset.records.push_back(make_record(
        "b1", "b", "g", "s", "e", 0.42, false, {2.0}));

    Policy policy;
    policy.expected_venues = {"a", "b", "c"};

    const AuditReport report = audit(dataset, policy);
    const DimensionAudit* venue = find_dimension(report, "venue");

    CHECK(venue != nullptr);
    if (venue != nullptr) {
        const double expected_entropy =
            (-(2.0 / 3.0) * std::log2(2.0 / 3.0)
             -(1.0 / 3.0) * std::log2(1.0 / 3.0))
            / std::log2(3.0);

        CHECK(venue->expected_slice_count == 3);
        CHECK(venue->observed_slice_count == 2);
        CHECK(std::abs(venue->coverage - (2.0 / 3.0)) < 1e-12);
        CHECK(std::abs(venue->normalized_entropy - expected_entropy) < 1e-12);
        CHECK(venue->min_max_ratio == 0.0);
        CHECK(venue->missing_expected_slices.size() == 1);
        CHECK(venue->missing_expected_slices.front() == "c");
    }

    CHECK(has_check(report, "coverage.venue"));
    CHECK(has_check(report, "imbalance.venue"));
    CHECK(report.overall == Gate::fail);
}

void test_safety_and_duplicate_detection()
{
    Dataset dataset;
    dataset.records.push_back(make_record(
        "dup-a", "v", "g", "s", "e", 0.40, false, {0.0, 0.0}));
    dataset.records.push_back(make_record(
        "dup-b", "v", "g", "s", "e", 0.40, false, {0.0, 0.0}));
    dataset.records.push_back(make_record(
        "near-a", "v", "g", "s", "e", 0.990, true, {1.0, 1.0}));
    dataset.records.push_back(make_record(
        "near-b", "v", "g", "s", "e", 0.995, true, {1.005, 1.0}));

    const AuditReport report = audit(dataset);

    CHECK(report.exact_duplicate_pairs.size() == 1);
    CHECK(report.exact_duplicate_pairs.front().first_id == "dup-a");
    CHECK(report.exact_duplicate_pairs.front().second_id == "dup-b");
    CHECK(report.near_duplicate_pairs.size() == 1);
    CHECK(report.near_duplicate_pairs.front().first_id == "near-a");
    CHECK(report.near_duplicate_pairs.front().second_id == "near-b");
    CHECK(report.safety.strobe_heavy_count == 2);
    CHECK(std::abs(report.safety.strobe_heavy_share - 0.5) < 1e-12);
    CHECK(report.safety.high_intensity_count == 2);
    CHECK(report.safety.extreme_intensity_count == 2);
    CHECK(std::abs(report.safety.extreme_intensity_share - 0.5) < 1e-12);
    CHECK(report.overall == Gate::fail);
    CHECK(has_check(report, "duplicates.content"));
    CHECK(has_check(report, "safety.strobe_share"));
    CHECK(has_check(report, "safety.extreme_intensity_share"));
}

void test_synthetic_and_record_integrity_gates()
{
    Dataset dataset;
    dataset.synthetic_only = false;
    dataset.records.push_back(make_record(
        "", "v", "", "s", "e", 1.2, false,
        {std::numeric_limits<double>::quiet_NaN()}));
    dataset.records.push_back(make_record(
        "same", "v", "g", "s", "e", 0.5, false, {0.0}));
    dataset.records.push_back(make_record(
        "same", "v", "g", "s", "e", 0.6, false, {1.0}));

    const AuditReport report = audit(dataset);

    CHECK(report.overall == Gate::fail);
    CHECK(!report.synthetic_only);
    CHECK(report.invalid_record_count == 2);
    CHECK(report.duplicate_id_count == 1);
    CHECK(report.safety.intensity_out_of_range_count == 1);
    CHECK(has_check(report, "dataset.synthetic_only"));
    CHECK(has_check(report, "dataset.integrity"));
    CHECK(has_check(report, "safety.intensity_range"));
}

void test_empty_dataset_and_invalid_policy()
{
    const AuditReport empty_report = audit(Dataset{});
    CHECK(empty_report.overall == Gate::fail);
    CHECK(empty_report.dataset_record_count == 0);
    CHECK(has_check(empty_report, "dataset.sample_count"));

    Policy invalid_policy;
    invalid_policy.maximum_strobe_share_fail = 0.05;
    const AuditReport invalid_report = audit(balanced_dataset(), invalid_policy);
    CHECK(!invalid_report.policy_valid);
    CHECK(invalid_report.overall == Gate::fail);
    CHECK(has_check(invalid_report, "policy.valid"));
}

} // namespace

int main()
{
    test_balanced_dataset_passes();
    test_coverage_and_imbalance_metrics();
    test_safety_and_duplicate_detection();
    test_synthetic_and_record_integrity_gates();
    test_empty_dataset_and_invalid_policy();

    if (passed == checks) {
        std::cout << "CHECK PASS " << passed << "/" << checks << '\n';
        return 0;
    }

    std::cout << "CHECK FAIL " << passed << "/" << checks << '\n';
    return 1;
}

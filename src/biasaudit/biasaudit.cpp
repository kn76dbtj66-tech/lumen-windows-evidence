#include "lumen/biasaudit/biasaudit.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace lumen::biasaudit {
namespace {

void add_check(
    AuditReport& report,
    std::string code,
    Gate gate,
    std::string summary,
    std::string remediation)
{
    if (gate == Gate::fail) {
        report.overall = Gate::fail;
    } else if (gate == Gate::warn && report.overall == Gate::pass) {
        report.overall = Gate::warn;
    }

    report.checks.push_back(Check{
        std::move(code),
        gate,
        std::move(summary),
        std::move(remediation)
    });
}

bool in_unit_interval(double value)
{
    return std::isfinite(value) && value >= 0.0 && value <= 1.0;
}

bool valid_policy(const Policy& policy, std::string& reason)
{
    std::vector<std::string> problems;

    if (policy.minimum_records == 0) {
        problems.emplace_back("minimum_records must be at least one");
    }

    const auto check_unit_interval = [&problems](
        double value,
        const char* name) {
        if (!in_unit_interval(value)) {
            problems.emplace_back(
                std::string(name) + " must be finite and in [0, 1]");
        }
    };

    check_unit_interval(policy.minimum_coverage_warn, "minimum_coverage_warn");
    check_unit_interval(policy.minimum_coverage_fail, "minimum_coverage_fail");
    check_unit_interval(policy.minimum_entropy_warn, "minimum_entropy_warn");
    check_unit_interval(policy.minimum_entropy_fail, "minimum_entropy_fail");
    check_unit_interval(policy.minimum_ratio_warn, "minimum_ratio_warn");
    check_unit_interval(policy.minimum_ratio_fail, "minimum_ratio_fail");
    check_unit_interval(
        policy.maximum_strobe_share_warn, "maximum_strobe_share_warn");
    check_unit_interval(
        policy.maximum_strobe_share_fail, "maximum_strobe_share_fail");
    check_unit_interval(
        policy.maximum_extreme_intensity_share_warn,
        "maximum_extreme_intensity_share_warn");
    check_unit_interval(
        policy.maximum_extreme_intensity_share_fail,
        "maximum_extreme_intensity_share_fail");
    check_unit_interval(
        policy.low_intensity_extreme, "low_intensity_extreme");
    check_unit_interval(
        policy.high_intensity_extreme, "high_intensity_extreme");

    if (policy.minimum_coverage_fail > policy.minimum_coverage_warn) {
        problems.emplace_back(
            "coverage fail threshold must not exceed its warn threshold");
    }
    if (policy.minimum_entropy_fail > policy.minimum_entropy_warn) {
        problems.emplace_back(
            "entropy fail threshold must not exceed its warn threshold");
    }
    if (policy.minimum_ratio_fail > policy.minimum_ratio_warn) {
        problems.emplace_back(
            "ratio fail threshold must not exceed its warn threshold");
    }
    if (policy.maximum_strobe_share_fail
        < policy.maximum_strobe_share_warn) {
        problems.emplace_back(
            "strobe fail threshold must not be below its warn threshold");
    }
    if (policy.maximum_extreme_intensity_share_fail
        < policy.maximum_extreme_intensity_share_warn) {
        problems.emplace_back(
            "extreme-intensity fail threshold must not be below its "
            "warn threshold");
    }
    if (policy.low_intensity_extreme > policy.high_intensity_extreme) {
        problems.emplace_back(
            "low intensity threshold must not exceed high intensity threshold");
    }

    if (!std::isfinite(policy.near_duplicate_intensity_tolerance)
        || policy.near_duplicate_intensity_tolerance < 0.0) {
        problems.emplace_back(
            "near_duplicate_intensity_tolerance must be finite and nonnegative");
    }
    if (!std::isfinite(policy.near_duplicate_feature_tolerance)
        || policy.near_duplicate_feature_tolerance < 0.0) {
        problems.emplace_back(
            "near_duplicate_feature_tolerance must be finite and nonnegative");
    }

    const auto check_expected_values = [&problems](
        const std::vector<std::string>& values,
        const char* name) {
        if (std::any_of(values.begin(), values.end(), [](const std::string& value) {
                return value.empty();
            })) {
            problems.emplace_back(
                std::string(name) + " must not contain empty labels");
        }
    };

    check_expected_values(policy.expected_venues, "expected_venues");
    check_expected_values(policy.expected_genres, "expected_genres");
    check_expected_values(policy.expected_sections, "expected_sections");
    check_expected_values(
        policy.expected_energy_bands, "expected_energy_bands");

    if (problems.empty()) {
        reason.clear();
        return true;
    }

    reason = problems.front();
    for (std::size_t i = 1; i < problems.size(); ++i) {
        reason += "; ";
        reason += problems[i];
    }
    return false;
}

template <typename Getter>
DimensionAudit analyse_dimension(
    const std::string& name,
    const std::vector<Record>& records,
    const std::vector<std::string>& expected,
    Getter getter)
{
    DimensionAudit result;
    result.name = name;
    result.coverage_configured = !expected.empty();

    const std::set<std::string> expected_set(expected.begin(), expected.end());
    std::map<std::string, std::size_t> counts;

    for (const auto& value : expected_set) {
        counts.emplace(value, 0);
    }
    for (const auto& record : records) {
        ++counts[getter(record)];
    }

    std::size_t represented_expected = 0;
    for (const auto& value : expected_set) {
        const auto found = counts.find(value);
        if (found != counts.end() && found->second > 0) {
            ++represented_expected;
        } else {
            result.missing_expected_slices.push_back(value);
        }
    }

    for (const auto& entry : counts) {
        if (entry.second > 0) {
            ++result.observed_slice_count;
            if (!expected_set.empty() && expected_set.count(entry.first) == 0) {
                result.unexpected_slices.push_back(entry.first);
            }
        }
        result.slice_counts.push_back(SliceCount{entry.first, entry.second});
    }

    result.expected_slice_count = expected_set.empty()
        ? counts.size()
        : expected_set.size();

    if (expected_set.empty()) {
        result.coverage = records.empty() ? 0.0 : 1.0;
    } else {
        result.coverage = static_cast<double>(represented_expected)
            / static_cast<double>(expected_set.size());
    }

    std::size_t total = 0;
    std::size_t minimum = 0;
    std::size_t maximum = 0;
    bool first_count = true;

    for (const auto& entry : counts) {
        total += entry.second;
        if (first_count) {
            minimum = entry.second;
            maximum = entry.second;
            first_count = false;
        } else {
            minimum = std::min(minimum, entry.second);
            maximum = std::max(maximum, entry.second);
        }
    }

    if (!first_count && maximum > 0) {
        result.min_max_ratio =
            static_cast<double>(minimum) / static_cast<double>(maximum);
    }

    const std::size_t category_count = counts.size();
    if (category_count == 1) {
        result.normalized_entropy = maximum > 0 ? 1.0 : 0.0;
    } else if (category_count > 1 && total > 0) {
        double entropy = 0.0;
        for (const auto& entry : counts) {
            if (entry.second == 0) {
                continue;
            }
            const double probability =
                static_cast<double>(entry.second) / static_cast<double>(total);
            entropy -= probability * std::log2(probability);
        }
        result.normalized_entropy =
            entropy / std::log2(static_cast<double>(category_count));
    }

    return result;
}

Gate minimum_metric_gate(
    double value,
    double warning_threshold,
    double failure_threshold)
{
    if (value < failure_threshold) {
        return Gate::fail;
    }
    if (value < warning_threshold) {
        return Gate::warn;
    }
    return Gate::pass;
}

Gate maximum_metric_gate(
    double value,
    double warning_threshold,
    double failure_threshold)
{
    if (value > failure_threshold) {
        return Gate::fail;
    }
    if (value > warning_threshold) {
        return Gate::warn;
    }
    return Gate::pass;
}

bool same_content(const Record& left, const Record& right)
{
    return left.venue == right.venue
        && left.genre == right.genre
        && left.section == right.section
        && left.energy_band == right.energy_band
        && left.intensity == right.intensity
        && left.strobe_heavy == right.strobe_heavy
        && left.signature == right.signature;
}

bool near_content(
    const Record& left,
    const Record& right,
    double intensity_tolerance,
    double feature_tolerance)
{
    if (left.venue != right.venue
        || left.genre != right.genre
        || left.section != right.section
        || left.energy_band != right.energy_band
        || left.strobe_heavy != right.strobe_heavy
        || left.signature.size() != right.signature.size()) {
        return false;
    }

    if (!std::isfinite(left.intensity) || !std::isfinite(right.intensity)
        || std::abs(left.intensity - right.intensity) > intensity_tolerance) {
        return false;
    }

    for (std::size_t i = 0; i < left.signature.size(); ++i) {
        if (!std::isfinite(left.signature[i])
            || !std::isfinite(right.signature[i])
            || std::abs(left.signature[i] - right.signature[i])
                > feature_tolerance) {
            return false;
        }
    }
    return true;
}

} // namespace

AuditReport audit(const Dataset& dataset, const Policy& policy)
{
    AuditReport report;
    report.synthetic_only = dataset.synthetic_only;
    report.dataset_record_count = dataset.records.size();

    std::string policy_problem;
    report.policy_valid = valid_policy(policy, policy_problem);
    if (!report.policy_valid) {
        add_check(
            report,
            "policy.valid",
            Gate::fail,
            "Audit policy is invalid: " + policy_problem + ".",
            "Correct the policy thresholds, tolerances, and expected slice labels.");
    } else {
        add_check(
            report,
            "policy.valid",
            Gate::pass,
            "Audit policy is valid.",
            "");
    }

    if (dataset.synthetic_only) {
        add_check(
            report,
            "dataset.synthetic_only",
            Gate::pass,
            "Dataset is marked synthetic-only.",
            "");
    } else {
        add_check(
            report,
            "dataset.synthetic_only",
            Gate::fail,
            "Dataset is not marked synthetic-only.",
            "Use synthetic records for this audit.");
    }

    if (dataset.records.empty()) {
        add_check(
            report,
            "dataset.sample_count",
            Gate::fail,
            "Dataset contains no records.",
            "Add synthetic records before running the audit.");
    } else if (dataset.records.size() < policy.minimum_records) {
        add_check(
            report,
            "dataset.sample_count",
            Gate::fail,
            "Dataset has " + std::to_string(dataset.records.size())
                + " records; policy requires at least "
                + std::to_string(policy.minimum_records) + ".",
            "Add synthetic records until the minimum sample count is met.");
    } else {
        add_check(
            report,
            "dataset.sample_count",
            Gate::pass,
            "Dataset sample count meets the configured minimum.",
            "");
    }

    std::set<std::string> seen_ids;
    for (const auto& record : dataset.records) {
        bool invalid = false;

        if (record.id.empty()) {
            invalid = true;
        } else if (!seen_ids.insert(record.id).second) {
            ++report.duplicate_id_count;
            invalid = true;
        }

        if (record.venue.empty()
            || record.genre.empty()
            || record.section.empty()
            || record.energy_band.empty()) {
            invalid = true;
        }

        if (!std::isfinite(record.intensity)
            || record.intensity < 0.0
            || record.intensity > 1.0) {
            invalid = true;
        }

        for (const double feature : record.signature) {
            if (!std::isfinite(feature)) {
                invalid = true;
                break;
            }
        }

        if (invalid) {
            ++report.invalid_record_count;
        }
    }

    if (report.invalid_record_count > 0 || report.duplicate_id_count > 0) {
        add_check(
            report,
            "dataset.integrity",
            Gate::fail,
            std::to_string(report.invalid_record_count)
                + " invalid record(s) and "
                + std::to_string(report.duplicate_id_count)
                + " repeated ID(s) found.",
            "Provide unique nonempty IDs, nonempty slice labels, finite "
            "signatures, and intensity values in [0, 1].");
    } else {
        add_check(
            report,
            "dataset.integrity",
            Gate::pass,
            "Record IDs, labels, signatures, and intensity values are valid.",
            "");
    }

    report.dimensions.push_back(analyse_dimension(
        "venue",
        dataset.records,
        policy.expected_venues,
        [](const Record& record) -> const std::string& {
            return record.venue;
        }));
    report.dimensions.push_back(analyse_dimension(
        "genre",
        dataset.records,
        policy.expected_genres,
        [](const Record& record) -> const std::string& {
            return record.genre;
        }));
    report.dimensions.push_back(analyse_dimension(
        "section",
        dataset.records,
        policy.expected_sections,
        [](const Record& record) -> const std::string& {
            return record.section;
        }));
    report.dimensions.push_back(analyse_dimension(
        "energy",
        dataset.records,
        policy.expected_energy_bands,
        [](const Record& record) -> const std::string& {
            return record.energy_band;
        }));

    if (report.policy_valid) {
        for (const auto& dimension : report.dimensions) {
            Gate coverage_gate = Gate::pass;
            std::string coverage_summary;
            std::string coverage_remediation;

            if (dimension.coverage_configured) {
                coverage_gate = minimum_metric_gate(
                    dimension.coverage,
                    policy.minimum_coverage_warn,
                    policy.minimum_coverage_fail);
                coverage_summary =
                    dimension.name + " represents "
                    + std::to_string(
                        dimension.expected_slice_count
                            - dimension.missing_expected_slices.size())
                    + " of " + std::to_string(dimension.expected_slice_count)
                    + " expected slices.";

                if (!dimension.missing_expected_slices.empty()) {
                    coverage_remediation =
                        "Add synthetic examples for missing expected slices, "
                        "or correct the expected slice list.";
                }
            } else {
                coverage_summary =
                    dimension.name
                    + " has no configured expected slices; observed "
                    + std::to_string(dimension.observed_slice_count)
                    + " distinct slice(s).";
            }

            if (!dimension.unexpected_slices.empty()) {
                if (coverage_gate == Gate::pass) {
                    coverage_gate = Gate::warn;
                }
                if (!coverage_remediation.empty()) {
                    coverage_remediation += " ";
                }
                coverage_remediation +=
                    "Map unexpected labels to canonical slices or add them "
                    "to the expected slice list.";
                coverage_summary += " Unexpected slice labels were found.";
            }

            add_check(
                report,
                "coverage." + dimension.name,
                coverage_gate,
                std::move(coverage_summary),
                std::move(coverage_remediation));

            Gate imbalance_gate = Gate::pass;
            if (dimension.slice_counts.size() >= 2) {
                const Gate entropy_gate = minimum_metric_gate(
                    dimension.normalized_entropy,
                    policy.minimum_entropy_warn,
                    policy.minimum_entropy_fail);
                const Gate ratio_gate = minimum_metric_gate(
                    dimension.min_max_ratio,
                    policy.minimum_ratio_warn,
                    policy.minimum_ratio_fail);

                if (entropy_gate == Gate::fail || ratio_gate == Gate::fail) {
                    imbalance_gate = Gate::fail;
                } else if (entropy_gate == Gate::warn
                    || ratio_gate == Gate::warn) {
                    imbalance_gate = Gate::warn;
                }
            }

            add_check(
                report,
                "imbalance." + dimension.name,
                imbalance_gate,
                dimension.name + " imbalance metrics were computed across "
                    + std::to_string(dimension.slice_counts.size())
                    + " slice(s).",
                imbalance_gate == Gate::pass
                    ? ""
                    : "Add synthetic examples to underrepresented slices; "
                      "review normalized entropy and min/max ratio.");
        }
    }

    const bool valid_intensity_bounds =
        in_unit_interval(policy.low_intensity_extreme)
        && in_unit_interval(policy.high_intensity_extreme)
        && policy.low_intensity_extreme <= policy.high_intensity_extreme;
    const double low_extreme = valid_intensity_bounds
        ? policy.low_intensity_extreme
        : Policy{}.low_intensity_extreme;
    const double high_extreme = valid_intensity_bounds
        ? policy.high_intensity_extreme
        : Policy{}.high_intensity_extreme;

    for (const auto& record : dataset.records) {
        if (record.strobe_heavy) {
            ++report.safety.strobe_heavy_count;
        }

        if (std::isfinite(record.intensity)) {
            if (record.intensity <= low_extreme) {
                ++report.safety.low_intensity_count;
            }
            if (record.intensity >= high_extreme) {
                ++report.safety.high_intensity_count;
            }
            if (record.intensity <= low_extreme
                || record.intensity >= high_extreme) {
                ++report.safety.extreme_intensity_count;
            }
        }

        if (!std::isfinite(record.intensity)
            || record.intensity < 0.0
            || record.intensity > 1.0) {
            ++report.safety.intensity_out_of_range_count;
        }
    }

    const double record_count =
        static_cast<double>(dataset.records.size());
    if (record_count > 0.0) {
        report.safety.strobe_heavy_share =
            static_cast<double>(report.safety.strobe_heavy_count) / record_count;
        report.safety.extreme_intensity_share =
            static_cast<double>(report.safety.extreme_intensity_count)
            / record_count;
    }

    if (report.policy_valid) {
        add_check(
            report,
            "safety.strobe_share",
            maximum_metric_gate(
                report.safety.strobe_heavy_share,
                policy.maximum_strobe_share_warn,
                policy.maximum_strobe_share_fail),
            std::to_string(report.safety.strobe_heavy_count)
                + " of " + std::to_string(dataset.records.size())
                + " records are strobe-heavy.",
            report.safety.strobe_heavy_share
                    > policy.maximum_strobe_share_warn
                ? "Review strobe-heavy samples and reduce their share or "
                  "document a justified target."
                : "");

        add_check(
            report,
            "safety.extreme_intensity_share",
            maximum_metric_gate(
                report.safety.extreme_intensity_share,
                policy.maximum_extreme_intensity_share_warn,
                policy.maximum_extreme_intensity_share_fail),
            std::to_string(report.safety.extreme_intensity_count)
                + " of " + std::to_string(dataset.records.size())
                + " records are at or beyond an intensity extreme.",
            report.safety.extreme_intensity_share
                    > policy.maximum_extreme_intensity_share_warn
                ? "Review low and high intensity extremes and reduce their "
                  "share where appropriate."
                : "");
    }

    if (report.safety.intensity_out_of_range_count > 0) {
        add_check(
            report,
            "safety.intensity_range",
            Gate::fail,
            std::to_string(report.safety.intensity_out_of_range_count)
                + " record(s) have non-finite or out-of-range intensity.",
            "Use finite intensity values in [0, 1].");
    } else {
        add_check(
            report,
            "safety.intensity_range",
            Gate::pass,
            "All intensity values are finite and in [0, 1].",
            "");
    }

    const double intensity_tolerance =
        std::isfinite(policy.near_duplicate_intensity_tolerance)
            && policy.near_duplicate_intensity_tolerance >= 0.0
        ? policy.near_duplicate_intensity_tolerance
        : Policy{}.near_duplicate_intensity_tolerance;
    const double feature_tolerance =
        std::isfinite(policy.near_duplicate_feature_tolerance)
            && policy.near_duplicate_feature_tolerance >= 0.0
        ? policy.near_duplicate_feature_tolerance
        : Policy{}.near_duplicate_feature_tolerance;

    for (std::size_t i = 0; i < dataset.records.size(); ++i) {
        for (std::size_t j = i + 1; j < dataset.records.size(); ++j) {
            const Record& first = dataset.records[i];
            const Record& second = dataset.records[j];
            const DuplicatePair pair{
                i, j, first.id, second.id
            };

            if (same_content(first, second)) {
                report.exact_duplicate_pairs.push_back(pair);
            } else if (near_content(
                           first,
                           second,
                           intensity_tolerance,
                           feature_tolerance)) {
                report.near_duplicate_pairs.push_back(pair);
            }
        }
    }

    if (!report.exact_duplicate_pairs.empty()) {
        add_check(
            report,
            "duplicates.content",
            Gate::fail,
            std::to_string(report.exact_duplicate_pairs.size())
                + " exact duplicate pair(s) and "
                + std::to_string(report.near_duplicate_pairs.size())
                + " near-duplicate pair(s) found.",
            "Remove or consolidate exact duplicates; review near-duplicate "
            "pairs before dataset release.");
    } else if (!report.near_duplicate_pairs.empty()) {
        add_check(
            report,
            "duplicates.content",
            Gate::warn,
            "No exact duplicates; "
                + std::to_string(report.near_duplicate_pairs.size())
                + " near-duplicate pair(s) found.",
            "Review near-duplicate pairs and keep only intentionally distinct "
            "synthetic examples.");
    } else {
        add_check(
            report,
            "duplicates.content",
            Gate::pass,
            "No exact or near-duplicate pairs found.",
            "");
    }

    return report;
}

std::string to_string(Gate gate)
{
    switch (gate) {
    case Gate::pass:
        return "pass";
    case Gate::warn:
        return "warn";
    case Gate::fail:
        return "fail";
    }
    return "fail";
}

} // namespace lumen::biasaudit

#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace lumen::biasaudit {

enum class Gate {
    pass,
    warn,
    fail
};

struct Record {
    std::string id;
    std::string venue;
    std::string genre;
    std::string section;
    std::string energy_band;
    double intensity{0.0};
    bool strobe_heavy{false};
    std::vector<double> signature;
};

struct Dataset {
    bool synthetic_only{true};
    std::vector<Record> records;
};

struct SliceCount {
    std::string value;
    std::size_t count{0};
};

struct DimensionAudit {
    std::string name;
    bool coverage_configured{false};
    std::size_t expected_slice_count{0};
    std::size_t observed_slice_count{0};
    double coverage{0.0};
    double normalized_entropy{0.0};
    double min_max_ratio{0.0};
    std::vector<SliceCount> slice_counts;
    std::vector<std::string> missing_expected_slices;
    std::vector<std::string> unexpected_slices;
};

struct SafetyAudit {
    std::size_t strobe_heavy_count{0};
    double strobe_heavy_share{0.0};
    std::size_t low_intensity_count{0};
    std::size_t high_intensity_count{0};
    std::size_t extreme_intensity_count{0};
    double extreme_intensity_share{0.0};
    std::size_t intensity_out_of_range_count{0};
};

struct DuplicatePair {
    std::size_t first_index{0};
    std::size_t second_index{0};
    std::string first_id;
    std::string second_id;
};

struct Check {
    std::string code;
    Gate gate{Gate::pass};
    std::string summary;
    std::string remediation;
};

struct Policy {
    std::size_t minimum_records{1};

    std::vector<std::string> expected_venues;
    std::vector<std::string> expected_genres;
    std::vector<std::string> expected_sections;
    std::vector<std::string> expected_energy_bands;

    double minimum_coverage_warn{0.90};
    double minimum_coverage_fail{0.70};
    double minimum_entropy_warn{0.65};
    double minimum_entropy_fail{0.35};
    double minimum_ratio_warn{0.50};
    double minimum_ratio_fail{0.20};

    double maximum_strobe_share_warn{0.10};
    double maximum_strobe_share_fail{0.25};
    double maximum_extreme_intensity_share_warn{0.20};
    double maximum_extreme_intensity_share_fail{0.40};

    double low_intensity_extreme{0.05};
    double high_intensity_extreme{0.95};

    double near_duplicate_intensity_tolerance{0.01};
    double near_duplicate_feature_tolerance{0.01};
};

struct AuditReport {
    Gate overall{Gate::pass};
    bool synthetic_only{true};
    bool policy_valid{true};
    std::size_t dataset_record_count{0};
    std::size_t invalid_record_count{0};
    std::size_t duplicate_id_count{0};

    std::vector<DimensionAudit> dimensions;
    SafetyAudit safety;
    std::vector<DuplicatePair> exact_duplicate_pairs;
    std::vector<DuplicatePair> near_duplicate_pairs;
    std::vector<Check> checks;
};

AuditReport audit(const Dataset& dataset, const Policy& policy = Policy{});
std::string to_string(Gate gate);

} // namespace lumen::biasaudit

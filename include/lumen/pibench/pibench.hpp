#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::pibench {

struct Budget {
    double max_latency_ms = 1000.0;
    double max_memory_mb = 4096.0;
    double min_throughput_fps = 0.0;
};

struct Profile {
    std::string id;
    std::string name;
    std::string model;
    std::uint32_t width = 512;
    std::uint32_t height = 512;
    std::uint32_t batch_size = 1;
    std::uint64_t seed = 1;
    Budget budget;
    std::map<std::string, std::string, std::less<>> tags;
};

struct Sample {
    double latency_ms = 0.0;
    double memory_mb = 0.0;
    double throughput_fps = 0.0;

    bool operator==(const Sample&) const = default;
};

struct Run {
    std::string id;
    std::string profile_id;
    std::uint64_t seed = 0;
    std::vector<Sample> samples;
};

struct Measurements {
    std::size_t count = 0;
    double mean_latency_ms = 0.0;
    double peak_memory_mb = 0.0;
    double mean_throughput_fps = 0.0;
};

struct BudgetResult {
    bool passed = false;
    Measurements measurements;
    std::vector<std::string> failures;
};

enum class SearchHitKind { profile, run };
enum class SortKey { name, id, model, budget_status, latency };

struct SearchHit {
    SearchHitKind kind = SearchHitKind::profile;
    std::string id;
    std::string name;
    std::string model;
    std::string profile_id;
    std::optional<bool> budget_passed;
    std::optional<double> latency_ms;
};

struct SearchOptions {
    std::string query;
    std::string model_filter;
    bool profiles = true;
    bool runs = true;
    // When set, search returns matching runs only.
    std::optional<bool> passing;
    SortKey sort = SortKey::name;
    bool descending = false;
};

std::vector<Profile> built_in_templates();
std::optional<Profile> make_template(std::string_view template_id,
                                     std::string id = {});

std::string encode_profile(const Profile& profile,
                           std::string* error = nullptr);
std::optional<Profile> decode_profile(std::string_view encoded,
                                      std::string* error = nullptr);

Measurements measure(const Run& run);
BudgetResult check_budget(const Profile& profile, const Run& run);
std::optional<Run> make_synthetic_run(const Profile& profile,
                                      std::string run_id,
                                      std::size_t sample_count,
                                      std::string* error = nullptr);
std::string render_report(const Profile& profile, const Run& run);

class Registry {
public:
    // Adds a new profile; duplicate IDs are rejected.
    bool add_profile(Profile profile, std::string* error = nullptr);
    bool remove_profile(std::string_view id);
    std::optional<Profile> find_profile(std::string_view id) const;
    std::vector<Profile> list_profiles() const;
    std::size_t profile_count() const noexcept;

    bool add_run(const Run& run, std::string* error = nullptr);
    std::optional<Run> run_synthetic(std::string_view profile_id,
                                     std::string run_id,
                                     std::size_t sample_count,
                                     std::string* error = nullptr);
    std::optional<Run> find_run(std::string_view id) const;
    std::vector<Run> list_runs() const;
    std::size_t run_count() const noexcept;

    std::vector<SearchHit> search(const SearchOptions& options = {}) const;

    std::string export_profiles() const;
    // Imports merge by ID: imported profiles replace matching IDs; other
    // profiles and all existing runs are preserved. Invalid input is atomic.
    bool import_profiles(std::string_view encoded,
                         std::string* error = nullptr);

private:
    std::map<std::string, Profile, std::less<>> profiles_;
    std::map<std::string, Run, std::less<>> runs_;
};

}  // namespace lumen::pibench

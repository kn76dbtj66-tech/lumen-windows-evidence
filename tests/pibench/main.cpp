#include "lumen/pibench/pibench.hpp"

#include <iostream>
#include <string>

using namespace lumen::pibench;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (expression) {                                                     \
            ++passed;                                                         \
        } else {                                                              \
            std::cerr << "CHECK failed at line " << __LINE__ << ": "         \
                      << #expression << '\n';                                 \
        }                                                                     \
    } while (false)

int main() {
    int checks = 0;
    int passed = 0;

    const std::vector<Profile> templates = built_in_templates();
    CHECK(templates.size() == 3);
    CHECK(make_template("pi5-balanced").has_value());
    CHECK(!make_template("missing-template").has_value());

    const std::string encoded_template = encode_profile(templates.front());
    const std::string expected_template =
        "LUMEN_PIBENCH_PROFILE_1\n"
        "id=pi5-balanced\n"
        "name=Pi 5 Balanced\n"
        "model=demo-image-v1\n"
        "width=512\n"
        "height=512\n"
        "batch_size=1\n"
        "seed=17\n"
        "budget.max_latency_ms=80\n"
        "budget.max_memory_mb=1024\n"
        "budget.min_throughput_fps=10\n"
        "tag:profile=template\n"
        "tag:target=pi5\n";
    CHECK(encoded_template == expected_template);

    std::string error;
    const auto decoded_template = decode_profile(encoded_template, &error);
    CHECK(decoded_template.has_value());
    CHECK(error.empty());
    CHECK(decoded_template->id == templates.front().id);
    CHECK(decoded_template->tags.at("target") == "pi5");

    Profile profile = templates.front();
    profile.id = "profile-a";
    Registry registry;
    CHECK(registry.add_profile(profile, &error));
    CHECK(error.empty());
    CHECK(!registry.add_profile(profile));
    CHECK(registry.profile_count() == 1);
    CHECK(registry.find_profile("profile-a").has_value());

    Profile escaped = profile;
    escaped.name = "Demo=One\nSecond";
    const std::string escaped_text = encode_profile(escaped);
    CHECK(escaped_text.find("name=Demo\\=One\\nSecond\n") !=
          std::string::npos);
    const auto escaped_copy = decode_profile(escaped_text);
    CHECK(escaped_copy.has_value());
    CHECK(escaped_copy->name == escaped.name);
    CHECK(encode_profile(*escaped_copy) == escaped_text);
    CHECK(!decode_profile("invalid\n").has_value());

    const auto generated =
        registry.run_synthetic("profile-a", "run-1", 5, &error);
    CHECK(generated.has_value());
    CHECK(error.empty());
    CHECK(registry.run_count() == 1);
    CHECK(generated->samples.size() == 5);

    const auto repeated = make_synthetic_run(profile, "repeat", 5);
    CHECK(repeated.has_value());
    CHECK(generated->samples == repeated->samples);

    const BudgetResult budget = check_budget(profile, *generated);
    CHECK(budget.passed);
    CHECK(budget.measurements.count == 5);
    CHECK(budget.measurements.mean_latency_ms > 0.0);
    CHECK(budget.measurements.peak_memory_mb > 0.0);
    CHECK(budget.measurements.mean_throughput_fps > 0.0);

    const std::string report = render_report(profile, *generated);
    CHECK(report.find("Samples: 5") != std::string::npos);
    CHECK(report.find("Budget result: PASS") != std::string::npos);

    SearchOptions search_options;
    search_options.query = "BALANCED";
    const std::vector<SearchHit> search_hits = registry.search(search_options);
    CHECK(search_hits.size() == 2);
    CHECK(search_hits.front().kind == SearchHitKind::profile);
    CHECK(search_hits.back().kind == SearchHitKind::run);

    search_options.descending = true;
    const std::vector<SearchHit> descending_hits =
        registry.search(search_options);
    CHECK(descending_hits.size() == 2);
    CHECK(descending_hits.front().kind == SearchHitKind::run);

    SearchOptions model_filter;
    model_filter.model_filter = "DEMO-IMAGE-V1";
    CHECK(registry.search(model_filter).size() == 2);

    SearchOptions passing_filter;
    passing_filter.passing = true;
    const std::vector<SearchHit> passing_hits = registry.search(passing_filter);
    CHECK(passing_hits.size() == 1);
    CHECK(passing_hits.front().kind == SearchHitKind::run);
    CHECK(passing_hits.front().budget_passed == true);

    const std::string exported = registry.export_profiles();
    Registry imported;
    Profile old_profile = profile;
    old_profile.name = "Old Name";
    CHECK(imported.add_profile(old_profile));
    Profile preserved = profile;
    preserved.id = "preserved";
    preserved.name = "Preserved Profile";
    CHECK(imported.add_profile(preserved));
    CHECK(imported.import_profiles(exported, &error));
    CHECK(error.empty());
    CHECK(imported.profile_count() == 2);
    CHECK(imported.find_profile("profile-a")->name == profile.name);
    CHECK(imported.find_profile("preserved").has_value());
    CHECK(imported.run_count() == 0);

    CHECK(!imported.import_profiles("not-a-registry\n"));
    CHECK(imported.profile_count() == 2);
    CHECK(!make_synthetic_run(profile, "empty", 0).has_value());
    CHECK(!registry.remove_profile("missing"));
    CHECK(registry.remove_profile("profile-a"));
    CHECK(registry.profile_count() == 0);
    CHECK(registry.run_count() == 0);

    std::cout << "CHECK PASS " << passed << "/" << checks << '\n';
    return passed == checks ? 0 : 1;
}

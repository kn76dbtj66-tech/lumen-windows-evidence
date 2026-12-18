#include "lumen/ccfeat/ccfeat.hpp"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using namespace lumen::ccfeat;

namespace {

int checks = 0;
int passed = 0;

#define CHECK(condition)                                                      \
    do {                                                                      \
        ++checks;                                                             \
        if (condition) {                                                      \
            ++passed;                                                         \
        } else {                                                              \
            std::cerr << "FAIL line " << __LINE__ << ": " << #condition      \
                      << '\n';                                                \
        }                                                                     \
    } while (false)

bool near(double left, double right, double tolerance = 1e-9) {
    return std::abs(left - right) <= tolerance;
}

Video alpha_video() {
    Video video;
    video.id = "alpha";
    video.category = "music";
    video.license = "CC-BY";
    video.tags = {"ambient", "slow"};
    video.tempo_bpm = 120.0;
    video.samples = {
        {0.5, 350.0, 0.75, 0.125, true, false},
        {1.0, 10.0, 0.5, 0.25, false, true},
    };
    return video;
}

Video beta_video() {
    Video video;
    video.id = "beta";
    video.category = "music";
    video.license = "CC0";
    video.tags = {"ambient"};
    video.samples = {{0.5, 90.0, 0.5, 0.25, false, false}};
    return video;
}

Video gamma_video() {
    Video video;
    video.id = "gamma";
    video.category = "visual";
    video.license = "CC0";
    video.tags = {"blue"};
    video.samples = {{0.5, 180.0, 0.25, 0.5, false, false}};
    return video;
}

}  // namespace

int main() {
    const Video alpha = alpha_video();
    const Video beta = beta_video();
    const Video gamma = gamma_video();

    CHECK(valid(alpha));
    const Evaluation summary = evaluate(alpha);
    CHECK(summary.samples == 2);
    CHECK(near(summary.mean_brightness, 0.75));
    CHECK(std::min(std::abs(summary.mean_hue_degrees),
                   std::abs(360.0 - summary.mean_hue_degrees)) < 1e-9);
    CHECK(near(summary.cut_rate_per_minute, 30.0));
    CHECK(near(summary.flash_seconds, 1.0));
    CHECK(summary.tempo_bpm.has_value() && near(*summary.tempo_bpm, 120.0));

    const auto aggregates = aggregate_categories({alpha, beta, gamma});
    CHECK(aggregates.size() == 2);
    const CategoryAggregate& music = aggregates.at("music");
    CHECK(music.videos == 2);
    CHECK(music.samples == 3);
    CHECK(near(music.hours, 3.0 / 3600.0));
    CHECK(near(music.mean_brightness, 2.0 / 3.0));
    CHECK(near(music.mean_cut_rate_per_minute, 20.0));
    CHECK(near(music.mean_flash_seconds, 0.5));
    CHECK(music.mean_tempo_bpm.has_value() &&
          near(*music.mean_tempo_bpm, 120.0));

    CHECK(assign_split("alpha") == assign_split("alpha"));
    CHECK(assign_split("alpha", 0) == Split::validation);
    CHECK(assign_split("alpha", 10000) == Split::train);

    const std::string expected =
        "CC1|alpha|music|CC-BY|120|2|ambient|slow|2|"
        "0.5,350,0.75,0.125,1,0|1,10,0.5,0.25,0,1";
    CHECK(encode(alpha) == expected);

    Video unsorted_tags = alpha;
    unsorted_tags.tags = {"slow", "ambient"};
    CHECK(encode(unsorted_tags) == expected);
    const auto decoded = decode(expected);
    CHECK(decoded.has_value());
    CHECK(decoded.has_value() && *decoded == alpha);

    Video escaped = alpha;
    escaped.category = "music|visual";
    escaped.tags = {"%20"};
    const auto escaped_copy = decode(encode(escaped));
    CHECK(escaped_copy.has_value());
    CHECK(escaped_copy.has_value() &&
          escaped_copy->category == "music|visual");
    CHECK(escaped_copy.has_value() && escaped_copy->tags.size() == 1 &&
          escaped_copy->tags[0] == "%20");
    CHECK(!decode("CC1|a|c|l|-|0|1|broken").has_value());

    Registry source;
    CHECK(source.add(alpha));
    CHECK(source.add(beta));
    CHECK(source.add(gamma));

    Preset preset;
    preset.name = "slow videos";
    preset.options.query = "slow";
    CHECK(source.add_preset(preset));

    TemplateSpec spec;
    spec.name = "music minimum";
    spec.criteria.category = "music";
    spec.criteria.minimum_samples = 2;
    CHECK(source.add_template(spec));

    Registry registry;
    CHECK(registry.merge(source));
    CHECK(registry.size() == 3);
    CHECK(registry.find("alpha") != nullptr);
    CHECK(registry.find("missing") == nullptr);

    const auto stored_preset = registry.get_preset("slow videos");
    CHECK(stored_preset.has_value());
    CHECK(stored_preset.has_value() &&
          registry.search(stored_preset->options).size() == 1);
    CHECK(registry.get_template("music minimum").has_value());

    SearchOptions by_tag;
    by_tag.query = "slow";
    const auto tag_hits = registry.search(by_tag);
    CHECK(tag_hits.size() == 1 && tag_hits.front().id == "alpha");

    SearchOptions filtered_descending;
    filtered_descending.query = "a";
    filtered_descending.category = "music";
    filtered_descending.tag = "ambient";
    filtered_descending.sort = SortField::mean_brightness;
    filtered_descending.descending = true;
    const auto filtered = registry.search(filtered_descending);
    CHECK(filtered.size() == 2);
    CHECK(filtered.size() == 2 && filtered[0].id == "alpha" &&
          filtered[1].id == "beta");

    SearchOptions tie_sort;
    tie_sort.sort = SortField::mean_brightness;
    tie_sort.descending = true;
    const auto sorted = registry.search(tie_sort);
    CHECK(sorted.size() == 3);
    CHECK(sorted.size() == 3 && sorted[0].id == "alpha" &&
          sorted[1].id == "beta" && sorted[2].id == "gamma");

    TemplateCriteria criteria;
    criteria.category = "music";
    criteria.required_tag = "concert";
    criteria.minimum_samples = 2;
    criteria.minimum_mean_brightness = 0.8;
    const TemplateEvaluation template_result =
        evaluate_template(alpha, criteria);
    CHECK(template_result.failed.size() == 2);
    CHECK(template_result.missing.empty());
    CHECK(!template_result.passed());
    CHECK(template_result.failed[0] == "required_tag");
    CHECK(template_result.failed[1] == "minimum_mean_brightness");

    Video sparse = alpha;
    sparse.category.clear();
    sparse.tags.clear();
    sparse.samples.clear();
    sparse.tempo_bpm.reset();
    TemplateCriteria missing_criteria;
    missing_criteria.category = "music";
    missing_criteria.required_tag = "blue";
    missing_criteria.minimum_samples = 1;
    missing_criteria.minimum_mean_brightness = 0.2;
    missing_criteria.require_tempo = true;
    const TemplateEvaluation missing_result =
        evaluate_template(sparse, missing_criteria);
    CHECK(missing_result.missing.size() == 4);
    CHECK(missing_result.failed.size() == 1);
    CHECK(missing_result.failed.front() == "minimum_samples");

    Video conflicting = alpha;
    conflicting.category = "different";
    Registry conflict_registry;
    CHECK(conflict_registry.add(conflicting));
    CHECK(!registry.merge(conflict_registry));
    CHECK(registry.size() == 3);
    CHECK(alpha.category == "music");

    const std::vector<std::string> records = registry.export_records();
    CHECK(records.size() == 3);
    CHECK(records.size() == 3 && records[0] == expected);
    Registry imported;
    CHECK(imported.import_records(records));
    CHECK(imported.size() == 3);
    CHECK(!imported.import_records({records.front()}));
    CHECK(imported.size() == 3);

    Registry atomic_import;
    const std::vector<std::string> malformed{records.front(), "broken"};
    CHECK(!atomic_import.import_records(malformed));
    CHECK(atomic_import.size() == 0);

    if (checks == passed) {
        std::cout << "CHECK PASS " << passed << "/" << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << passed << "/" << checks << '\n';
    return 1;
}

#include "lumen/depthsec/depthsec.hpp"

#include <iostream>
#include <string>
#include <vector>

namespace {

int checks = 0;
int failures = 0;

void check(bool condition, const char* expression)
{
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << expression << '\n';
    }
}

#define CHECK(expression) check(static_cast<bool>(expression), #expression)

using lumen::depthsec::AiHooksState;
using lumen::depthsec::FeatureStatus;
using lumen::depthsec::PerfState;
using lumen::depthsec::Registry;
using lumen::depthsec::Section;

Section ready_section()
{
    Section section;
    section.id = "show";
    section.name = "Main";
    section.scope = "windows1";
    section.feature_counts[FeatureStatus::implemented] = 2;
    section.micro_done = 3;
    section.micro_total = 3;
    section.ai_hooks = AiHooksState::implemented;
    section.perf = PerfState::measured;
    section.depth_complete_count = 2;
    section.windows_evidence = "Windows build 42";
    section.tags = {"mix", "cyan"};
    return section;
}

} // namespace

int main()
{
    using namespace lumen::depthsec;

    auto good = ready_section();
    CHECK(valid_section(good));
    const auto closure = evaluate_closure(good);
    CHECK(closure.ready);
    CHECK(closure.unmet.empty());

    auto no_evidence = good;
    no_evidence.windows_evidence.clear();
    CHECK(!evaluate_closure(no_evidence).ready);
    CHECK(!evaluate_closure(no_evidence).windows_evidence_present);

    auto over_budget = good;
    over_budget.perf = PerfState::over_budget;
    CHECK(!evaluate_closure(over_budget).ready);

    auto shallow = good;
    shallow.depth_complete_count = 1;
    CHECK(!evaluate_closure(shallow).depth_count_ready);

    auto incomplete_micro = good;
    incomplete_micro.micro_done = 2;
    CHECK(!evaluate_closure(incomplete_micro).microfunctionalities_ready);

    auto partial_feature = good;
    partial_feature.feature_counts[FeatureStatus::partial] = 1;
    CHECK(!evaluate_closure(partial_feature).feature_statuses_ready);

    std::string error;
    auto template_section = make_from_template("depth28", "starter", &error);
    CHECK(template_section.has_value());
    CHECK(template_section->micro_total == default_microfunctionalities);
    CHECK(template_section->scope == "windows1");
    CHECK(template_section->windows_evidence.empty());
    CHECK(!evaluate_closure(*template_section).ready);
    CHECK(!make_from_template("unknown", "bad", &error).has_value());

    Section fixture;
    fixture.id = "s1";
    fixture.name = "Mixer A";
    fixture.scope = "windows1";
    fixture.description = "Line|one\n";
    fixture.feature_counts[FeatureStatus::implemented] = 2;
    fixture.micro_done = 2;
    fixture.micro_total = 3;
    fixture.ai_hooks = AiHooksState::partial;
    fixture.perf = PerfState::measured;
    fixture.depth_complete_count = 1;
    fixture.windows_evidence = "build-42";
    fixture.tags = {"z", "a"};

    const auto encoded = encode_section(fixture, &error);
    CHECK(encoded.has_value());
    CHECK(*encoded ==
          "LDS1|s1|Mixer%20A|windows1|Line%7Cone%0A|"
          "p=0,pa=0,i=2,v=0,b=0,m=0|2|3|partial|measured|1|"
          "build-42|a,z");
    const auto decoded = decode_section(*encoded, &error);
    CHECK(decoded.has_value());
    CHECK(decoded->description == fixture.description);
    CHECK(decoded->tags[0] == "a");
    CHECK(decoded->tags[1] == "z");

    auto percent_fixture = fixture;
    percent_fixture.id = "%20";
    const auto percent_encoded = encode_section(percent_fixture);
    CHECK(percent_encoded.has_value());
    const auto percent_decoded = decode_section(*percent_encoded);
    CHECK(percent_decoded.has_value());
    CHECK(percent_decoded->id == "%20");

    CHECK(!decode_section("LDS2|bad").has_value());
    CHECK(!decode_section("LDS1|bad%Q0").has_value());

    Registry registry;
    auto first = good;
    first.id = "b";
    first.name = "Same";
    auto second = good;
    second.id = "a";
    second.name = "Same";
    CHECK(registry.upsert(first));
    CHECK(registry.upsert(second));
    CHECK(registry.size() == 2);
    CHECK(registry.find("a") != nullptr);

    SearchOptions name_sort;
    name_sort.sort_by = SortBy::name;
    const auto sorted = search(registry, name_sort);
    CHECK(sorted.size() == 2);
    CHECK(sorted[0].id == "a");
    CHECK(sorted[1].id == "b");

    SearchOptions tag_search;
    tag_search.filter.text = "CYAN";
    const auto tag_results = search(registry, tag_search);
    CHECK(tag_results.size() == 2);
    tag_search.filter.exact_scope = "other";
    CHECK(search(registry, tag_search).empty());

    SearchOptions ready_filter;
    ready_filter.filter.closure_ready = true;
    CHECK(search(registry, ready_filter).size() == 2);

    std::vector<Section> fixtures;
    auto merge_one = good;
    merge_one.id = "merge";
    merge_one.feature_counts[FeatureStatus::implemented] = 2;
    merge_one.micro_done = 1;
    merge_one.micro_total = 2;
    merge_one.depth_complete_count = 1;
    merge_one.ai_hooks = AiHooksState::partial;
    merge_one.perf = PerfState::unmeasured;
    merge_one.windows_evidence.clear();
    merge_one.tags = {"a"};

    auto merge_two = merge_one;
    merge_two.feature_counts[FeatureStatus::implemented] = 3;
    merge_two.micro_done = 2;
    merge_two.micro_total = 4;
    merge_two.depth_complete_count = 2;
    merge_two.ai_hooks = AiHooksState::implemented;
    merge_two.perf = PerfState::measured;
    merge_two.windows_evidence = "win-run-7";
    merge_two.tags = {"b"};

    fixtures.push_back(merge_one);
    fixtures.push_back(merge_two);

    Registry merged;
    CHECK(merged.merge(fixtures[0]));
    CHECK(merged.merge(fixtures[1]));
    const auto* merged_section = merged.find("merge");
    CHECK(merged_section != nullptr);
    CHECK(merged_section->feature_counts.at(FeatureStatus::implemented) == 3);
    CHECK(merged_section->micro_done == 2);
    CHECK(merged_section->micro_total == 4);
    CHECK(merged_section->depth_complete_count == 2);
    CHECK(merged_section->ai_hooks == AiHooksState::implemented);
    CHECK(merged_section->perf == PerfState::measured);
    CHECK(merged_section->windows_evidence == "win-run-7");
    CHECK(merged_section->tags.size() == 2);
    CHECK(merged.merge(fixtures[1]));
    CHECK(merged.find("merge")->feature_counts.at(
              FeatureStatus::implemented) == 3);

    const auto exported = export_registry(registry);
    Registry imported;
    CHECK(import_registry(imported, exported));
    CHECK(imported.size() == 2);
    CHECK(imported.find("a") != nullptr);
    CHECK(imported.find("b") != nullptr);

    const auto original_size = imported.size();
    CHECK(!import_registry(imported, "LDS1|broken\nbad\n"));
    CHECK(imported.size() == original_size);
    CHECK(imported.erase("a"));
    CHECK(imported.find("a") == nullptr);
    imported.clear();
    CHECK(imported.size() == 0);

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks << '\n';
    return 1;
}

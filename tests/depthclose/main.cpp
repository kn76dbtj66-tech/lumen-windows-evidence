#include "lumen/depthclose/depthclose.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using namespace lumen::depthclose;

namespace {
int checks = 0;
int failures = 0;

void check(bool passed, const char* expression) {
    ++checks;
    if (!passed) {
        ++failures;
        std::cerr << "FAIL: " << expression << '\n';
    }
}

#define CHECK(expression) check(static_cast<bool>(expression), #expression)

Row complete_row(std::string id) {
    Row row;
    row.id = std::move(id);
    row.title = "Complete";
    row.micro = {
        {MicroKind::Interaction, "interaction-1", "Interaction", true},
        {MicroKind::Data, "data-1", "Data", true},
        {MicroKind::Robustness, "robustness-1", "Robustness", true}};
    row.ai = {true, true, true, true, true, true};
    row.perf = {true, true, true, 10.0, 5.0};
    row.evidence = {true, true, true};
    return row;
}

bool has_gap(const std::vector<Gap>& gaps, std::string_view item,
             GapState state) {
    return std::any_of(gaps.begin(), gaps.end(), [&](const Gap& gap) {
        return gap.item == item && gap.state == state;
    });
}

}  // namespace

int main() {
    Row ready = complete_row("ready");
    CHECK(verified_ready(ready));
    CHECK(std::abs(closure(ready) - 100.0) < 1e-9);

    Row failed = complete_row("failed");
    failed.ai.read = false;
    failed.micro[1].complete = false;
    CHECK(!verified_ready(failed));

    Row over_budget = complete_row("over-budget");
    over_budget.perf.measured_ms = 11.0;
    CHECK(!verified_ready(over_budget));

    Tracker evaluation;
    CHECK(evaluation.add_section({"evaluation", "Evaluation", {}, {}}));
    CHECK(evaluation.add_row("evaluation", ready));
    CHECK(evaluation.add_row("evaluation", failed));
    Row missing_group;
    missing_group.id = "missing";
    missing_group.micro.push_back(
        {MicroKind::Interaction, "tap", "Tap", true});
    CHECK(evaluation.add_row("evaluation", missing_group));
    const auto gaps = evaluation.missing_items();
    CHECK(has_gap(gaps, "micro:robustness", GapState::Missing));
    CHECK(has_gap(gaps, "ai:read", GapState::Failed));
    CHECK(has_gap(gaps, "micro:data:data-1", GapState::Failed));
    CHECK(evaluation.section_closure("evaluation") > 0.0);
    CHECK(evaluation.section_closure("evaluation") < 100.0);
    CHECK(evaluation.overall_closure() == evaluation.section_closure("evaluation"));
    CHECK(evaluation.section_closure("absent") == 0.0);

    Tracker canonical;
    Section canonical_section{"s", "Section", {"z", "a"}, {}};
    CHECK(canonical.add_section(canonical_section));
    Row canonical_row;
    canonical_row.id = "r";
    canonical_row.title = "Row";
    canonical_row.tags = {"z", "a"};
    canonical_row.micro.push_back(
        {MicroKind::Interaction, "m", "Tap", true});
    CHECK(canonical.add_row("s", canonical_row));

    const std::string expected =
        "LDC1\n"
        "S\ts\tSection\n"
        "ST\ts\ta\n"
        "ST\ts\tz\n"
        "R\ts\tr\tRow\n"
        "RT\ts\tr\ta\n"
        "RT\ts\tr\tz\n"
        "M\ts\tr\tinteraction\tm\tTap\t1\n"
        "A\ts\tr\t0\t0\t0\t0\t0\t0\n"
        "P\ts\tr\t0\t0\t0\t0\t0\n"
        "E\ts\tr\t0\t0\t0\n";
    CHECK(canonical.encode() == expected);

    const std::string unsorted_fixture =
        "LDC1\n"
        "S\ts\tSection\n"
        "ST\ts\tz\n"
        "ST\ts\ta\n"
        "R\ts\tr\tRow\n"
        "RT\ts\tr\tz\n"
        "RT\ts\tr\ta\n"
        "M\ts\tr\tinteraction\tm\tTap\t1\n"
        "A\ts\tr\t0\t0\t0\t0\t0\t0\n"
        "P\ts\tr\t0\t0\t0\t0\t0\n"
        "E\ts\tr\t0\t0\t0\n";
    Tracker decoded;
    std::string error;
    CHECK(Tracker::decode(unsorted_fixture, decoded, &error));
    CHECK(decoded.encode() == expected);
    CHECK((decoded.sections.at("s").tags == std::vector<std::string>{"a", "z"}));

    const std::string tricky = "actual\ttab\nliteral\\t";
    Tracker escaping;
    CHECK(escaping.add_section({"e", tricky, {}, {}}));
    const std::string escaped = escaping.encode();
    CHECK(escaped.find("S\te\tactual\\ttab\\nliteral\\\\t\n") !=
          std::string::npos);
    Tracker escaped_decoded;
    CHECK(Tracker::decode(escaped, escaped_decoded));
    CHECK(escaped_decoded.sections.at("e").title == tricky);
    CHECK(escaped_decoded.encode() == escaped);

    const std::string before_bad_decode = decoded.encode();
    CHECK(!Tracker::decode("LDC1\nS\ts\tbad\\q\n", decoded, &error));
    CHECK(decoded.encode() == before_bad_decode);
    CHECK(!error.empty());

    Tracker searcher;
    CHECK(searcher.add_section(
        {"scope", "Project", {"ProjectMarker"}, {}}));
    Row row_a = complete_row("a");
    row_a.title = "Pair";
    row_a.tags = {"scope-marker"};
    row_a.ai.read = false;
    Row row_b = complete_row("b");
    row_b.title = "Pair";
    row_b.tags = {"scope-marker"};
    row_b.ai.suggest = false;
    Row row_c = complete_row("c");
    row_c.title = "Pair";
    row_c.tags = {"scope-marker"};
    Row row_d;
    row_d.id = "d";
    row_d.title = "Pair";
    row_d.tags = {"scope-marker"};
    row_d.micro.push_back({MicroKind::Interaction, "tap", "Tap", true});
    CHECK(searcher.add_row("scope", row_a));
    CHECK(searcher.add_row("scope", row_b));
    CHECK(searcher.add_row("scope", row_c));
    CHECK(searcher.add_row("scope", row_d));

    SearchOptions section_tag_search;
    section_tag_search.text = "projectmarker";
    CHECK(searcher.search(section_tag_search).size() == 4);

    SearchOptions descending_filter;
    descending_filter.text = "scope-marker";
    descending_filter.readiness = ReadinessFilter::Incomplete;
    descending_filter.micro_kind = MicroKind::Robustness;
    descending_filter.sort = SortKey::Title;
    descending_filter.descending = true;
    const auto filtered = searcher.search(descending_filter);
    CHECK(filtered.size() == 2);
    CHECK(filtered[0].id == "a");
    CHECK(filtered[1].id == "b");

    SearchOptions descending_ties;
    descending_ties.text = "scope-marker";
    descending_ties.sort = SortKey::Title;
    descending_ties.descending = true;
    const auto tied = searcher.search(descending_ties);
    CHECK(tied.size() == 4);
    CHECK(tied[0].id == "a");
    CHECK(tied[1].id == "b");
    CHECK(tied[2].id == "c");
    CHECK(tied[3].id == "d");

    RowTemplate prototype;
    prototype.id = "base";
    prototype.title = "Base row";
    prototype.tags = {"template-tag"};
    prototype.micro = complete_row("unused").micro;
    prototype.ai = {true, true, true, true, false, true};
    prototype.perf = {true, true, true, 10.0, 4.0};
    prototype.evidence = {true, true, true};
    RowTemplate copied = prototype;
    copied.tags[0] = "changed";
    CHECK(prototype.tags[0] == "template-tag");
    CHECK(copied.tags[0] == "changed");

    Tracker presets;
    CHECK(presets.add_section({"preset-section", "Preset section", {}, {}}));
    CHECK(presets.register_template(prototype));
    CHECK(presets.register_preset({"starter", "Starter", {"base"}}));
    CHECK(presets.register_preset(
        {"broken", "Broken", {"base", "missing-template"}}));
    CHECK(presets.apply_preset("preset-section", "starter"));
    CHECK(presets.sections.at("preset-section").rows.size() == 1);
    CHECK(!presets.sections.at("preset-section").rows.at("base").ai.teach);
    presets.sections.at("preset-section").rows.at("base").tags[0] = "edited";
    CHECK(presets.templates.at("base").tags[0] == "template-tag");
    CHECK(!presets.apply_preset("preset-section", "starter"));
    CHECK(!presets.apply_preset("preset-section", "broken"));
    CHECK(presets.sections.at("preset-section").rows.size() == 1);
    Tracker preset_roundtrip;
    CHECK(Tracker::decode(presets.encode(), preset_roundtrip));
    CHECK(preset_roundtrip.encode() == presets.encode());

    Tracker left;
    CHECK(left.add_section({"merge", "Original section", {"left-tag"}, {}}));
    Row left_row;
    left_row.id = "shared";
    left_row.title = "Original row";
    left_row.tags = {"left-row-tag"};
    left_row.micro = {
        {MicroKind::Interaction, "tap", "", false}};
    CHECK(left.add_row("merge", left_row));

    Tracker right;
    CHECK(right.add_section({"merge", "Incoming section", {"right-tag"}, {}}));
    Row right_row;
    right_row.id = "shared";
    right_row.title = "Incoming row";
    right_row.tags = {"right-row-tag"};
    right_row.micro = {
        {MicroKind::Interaction, "tap", "Tap", true},
        {MicroKind::Data, "save", "Save", true}};
    right_row.ai.read = true;
    CHECK(right.add_row("merge", right_row));

    std::vector<Tracker> fixtures;
    fixtures.push_back(left);
    fixtures.push_back(right);
    Tracker merged = fixtures.front();
    for (std::size_t i = 1; i < fixtures.size(); ++i)
        merged.merge_from(fixtures[i]);

    const Section& merged_section = merged.sections.at("merge");
    const Row& merged_row = merged_section.rows.at("shared");
    CHECK(merged_section.title == "Original section");
    CHECK((merged_section.tags == std::vector<std::string>{"left-tag", "right-tag"}));
    CHECK(merged_row.title == "Original row");
    CHECK(merged_row.micro[0].complete);
    CHECK(merged_row.micro[0].title == "Tap");
    CHECK(merged_row.micro.size() == 2);
    CHECK(merged_row.ai.read);
    CHECK((merged_row.tags ==
           std::vector<std::string>{"left-row-tag", "right-row-tag"}));
    CHECK(has_gap(merged.missing_items(), "micro:robustness",
                  GapState::Missing));

    std::cout << "CHECK PASS " << checks - failures << "/" << checks << '\n';
    return failures == 0 ? 0 : 1;
}

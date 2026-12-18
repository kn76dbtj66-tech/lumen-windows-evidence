#include "lumen/runharvest/runharvest.hpp"

#include <iostream>
#include <string>
#include <vector>

using namespace lumen::runharvest;

namespace {
int checks = 0;
int failures = 0;

#define CHECK(expression) do { \
    ++checks; \
    if (!(expression)) { \
        ++failures; \
        std::cerr << "FAIL line " << __LINE__ << ": " << #expression << '\n'; \
    } \
} while (false)

SuiteResult suite(std::string id, bool passed, FailureKind failure = FailureKind::none) {
    SuiteResult result;
    result.suite_id = std::move(id);
    result.passed = passed;
    result.checks_total = 4;
    result.checks_passed = passed ? 4 : 3;
    result.duration_ms = 7;
    result.failure_kind = failure;
    return result;
}
} // namespace

int main() {
    std::vector<Run> fixtures;

    Run red;
    red.id = "w-red";
    red.platform = Platform::windows;
    red.compiler = Compiler::msvc;
    red.commit = "c1";
    red.started_at = "2026-12-01T10:00:00Z";
    red.finished_at = "2026-12-01T10:01:00Z";
    red.status = RunStatus::failed;
    red.tags = {"needle", "windows"};
    red.suites = {suite("unit", true), suite("lint", false, FailureKind::test)};
    fixtures.push_back(red);

    Run red_later = red;
    red_later.id = "w-red2";
    red_later.started_at = "2026-12-04T10:00:00Z";
    red_later.finished_at = "2026-12-04T10:01:00Z";
    red_later.suites.push_back(suite("build", false, FailureKind::compile));
    fixtures.push_back(red_later);

    Run linux_pass = red;
    linux_pass.id = "l-pass";
    linux_pass.platform = Platform::linux_ci;
    linux_pass.compiler = Compiler::gcc;
    linux_pass.status = RunStatus::passed;
    linux_pass.started_at = "2026-12-02T10:00:00Z";
    linux_pass.tags = {"needle", "release"};
    for (auto& item : linux_pass.suites) item = suite(item.suite_id, true);
    fixtures.push_back(linux_pass);

    Run green_later = linux_pass;
    green_later.id = "win-z";
    green_later.platform = Platform::windows;
    green_later.compiler = Compiler::msvc;
    green_later.started_at = "2026-12-03T10:00:00Z";
    fixtures.push_back(green_later);

    Run green_first = green_later;
    green_first.id = "win-a";
    green_first.started_at = "2026-12-02T09:00:00Z";
    fixtures.push_back(green_first);

    Store store;
    for (const auto& fixture : fixtures) CHECK(store.upsert_run(fixture));
    store.expected_red_suites.insert("lint");

    const Evaluation evaluation = evaluate(store);
    CHECK(evaluation.first_green_windows_run_id.has_value());
    CHECK(evaluation.first_green_windows_run_id.value_or("") == "win-a");
    CHECK(evaluation.red_suites.size() == 3U);
    CHECK(evaluation.flaky_suite_ids.size() == 1U);
    CHECK(evaluation.flaky_suite_ids.front() == "lint");
    bool saw_expected = false;
    bool saw_regression = false;
    for (const auto& item : evaluation.red_suites) {
        if (item.suite_id == "lint" && item.classification == RedClassification::expected_red) {
            saw_expected = true;
        }
        if (item.suite_id == "build" && item.classification == RedClassification::regression) {
            saw_regression = true;
        }
    }
    CHECK(saw_expected);
    CHECK(saw_regression);

    Query query;
    query.text = "needle";
    query.platform = Platform::windows;
    query.status = RunStatus::failed;
    query.sort = SortField::started_at;
    query.descending = true;
    const auto matches = search(store, query);
    CHECK(matches.size() == 2U);
    CHECK(matches.front().id == "w-red2");
    CHECK(matches.back().id == "w-red");

    Preset preset;
    preset.id = "failed-windows";
    preset.name = "Failed Windows";
    preset.query = query;
    CHECK(store.upsert_preset(preset));
    CHECK(search_preset(store, "failed-windows").size() == 2U);
    CHECK(search_preset(store, "missing").empty());

    Query tie_query;
    tie_query.status = RunStatus::queued;
    tie_query.sort = SortField::started_at;
    tie_query.descending = true;
    Run tie_z;
    tie_z.id = "tie-z";
    tie_z.started_at = "same";
    tie_z.status = RunStatus::queued;
    Run tie_a = tie_z;
    tie_a.id = "tie-a";
    CHECK(store.upsert_run(tie_z));
    CHECK(store.upsert_run(tie_a));
    const auto ties = search(store, tie_query);
    CHECK(ties.size() == 2U);
    CHECK(ties.front().id == "tie-a");
    CHECK(ties.back().id == "tie-z");

    RunTemplate run_template;
    run_template.id = "nightly";
    run_template.name = "Nightly";
    run_template.platform = Platform::linux_ci;
    run_template.compiler = Compiler::clang;
    run_template.default_commit = "head";
    run_template.tags = {"nightly", "ci"};
    run_template.suite_ids = {"unit", "lint"};
    CHECK(store.upsert_template(run_template));
    const auto created = instantiate_template(store, "nightly", "new-run", "now");
    CHECK(created.has_value());
    CHECK(created->status == RunStatus::queued);
    CHECK(created->platform == Platform::linux_ci);
    CHECK(created->commit == "head");
    CHECK((created->planned_suites == std::vector<std::string>{"lint", "unit"}));

    Store left;
    Run merge_left;
    merge_left.id = "merge";
    merge_left.commit = "old";
    merge_left.tags = {"alpha"};
    merge_left.suites = {suite("unit", true)};
    CHECK(left.upsert_run(merge_left));

    Store right;
    Run merge_right = merge_left;
    merge_right.commit = "new";
    merge_right.tags = {"beta"};
    merge_right.suites = {suite("lint", false, FailureKind::test)};
    CHECK(right.upsert_run(merge_right));
    left.merge_from(right);
    const Run* merged = left.find_run("merge");
    CHECK(merged != nullptr);
    CHECK(merged->commit == "new");
    CHECK((merged->tags == std::vector<std::string>{"alpha", "beta"}));
    CHECK(merged->suites.size() == 2U);

    Store canonical;
    Run encoded_run;
    encoded_run.id = "r";
    encoded_run.platform = Platform::windows;
    encoded_run.compiler = Compiler::msvc;
    encoded_run.commit = "c";
    encoded_run.started_at = "s";
    encoded_run.finished_at = "f";
    encoded_run.status = RunStatus::failed;
    encoded_run.tags = {"b", "a"};
    SuiteResult encoded_suite = suite("unit", true);
    encoded_suite.tags = {"z", "a"};
    encoded_run.suites = {encoded_suite};
    CHECK(canonical.upsert_run(encoded_run));
    const std::string expected =
        "LUMEN_RUNHARVEST_V1\n"
        "RUN|r|windows|msvc|c|s|f|failed\n"
        "RTAG|r|a\n"
        "RTAG|r|b\n"
        "SUITE|r|unit|1|4|4|7|none\n"
        "STAG|r|unit|a\n"
        "STAG|r|unit|z\n";
    CHECK(encode(canonical) == expected);

    Run escaped = encoded_run;
    escaped.id = "r|1";
    escaped.commit = "c|2\n";
    Store escaped_store;
    CHECK(escaped_store.upsert_run(escaped));
    const std::string escaped_bytes = encode(escaped_store);
    CHECK(escaped_bytes.find("RUN|r%7C1|windows|msvc|c%7C2%0A|") != std::string::npos);

    Store decoded;
    std::string error;
    CHECK(decode(escaped_bytes, decoded, &error));
    CHECK(error.empty());
    CHECK(decoded.find_run("r|1") != nullptr);
    CHECK(decoded.find_run("r|1")->commit == "c|2\n");
    CHECK((decoded.find_run("r|1")->tags == std::vector<std::string>{"a", "b"}));

    const std::string full_bytes = encode(store);
    Store full_decoded;
    CHECK(decode(full_bytes, full_decoded, &error));
    CHECK(full_decoded.runs_by_id.size() == store.runs_by_id.size());
    CHECK(full_decoded.expected_red_suites.contains("lint"));
    CHECK(full_decoded.find_preset("failed-windows") != nullptr);
    CHECK(full_decoded.find_template("nightly") != nullptr);
    CHECK((full_decoded.find_template("nightly")->tags ==
           std::vector<std::string>{"ci", "nightly"}));

    Store unchanged;
    CHECK(unchanged.upsert_run(red));
    CHECK(!decode("bad\n", unchanged, &error));
    CHECK(unchanged.find_run("w-red") != nullptr);

    CHECK(store.erase_run("l-pass"));
    CHECK(store.find_run("l-pass") == nullptr);
    CHECK(store.erase_preset("failed-windows"));
    CHECK(store.erase_template("nightly"));

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << failures << "/" << checks << '\n';
    return 1;
}

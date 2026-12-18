#include "lumen/conveval/conveval.hpp"

#include <iostream>
#include <string>
#include <vector>

namespace {

int checks_run = 0;
int checks_failed = 0;

void check(bool condition, const char* expression, int line) {
    ++checks_run;
    if (!condition) {
        ++checks_failed;
        std::cerr << "FAIL line " << line << ": " << expression << '\n';
    }
}

#define CHECK(condition) check((condition), #condition, __LINE__)

lumen::conveval::Scenario make_scenario() {
    using namespace lumen::conveval;

    Scenario scenario;
    scenario.id = "synthetic-scene-help";

    ScriptedTurn first;
    first.expected.user_text = "How do I open the scene?";
    first.expected.intent = "manual.lookup";
    first.expected.actions = {"manual.search"};
    first.observed.intent = "manual.lookup";
    first.observed.actions = {"manual.search"};
    first.observed.citations = {
        {CitationSource::Manual, "manual:scene-opening"}};

    ScriptedTurn second;
    second.expected.user_text = "Ask the Director to open it.";
    second.expected.intent = "director.route";
    second.expected.actions = {"director.handoff"};
    second.expected.handoff = {true, true, true};
    second.observed.intent = "director.route";
    second.observed.actions = {"director.handoff"};
    second.observed.citations = {
        {CitationSource::ProgramState, "state:active-scene"}};
    second.observed.handoff_requested = true;
    second.observed.handoff_succeeded = true;

    scenario.turns = {first, second};
    scenario.situation_checks = {
        {"active_scene", "demo-scene", "demo-scene"}};
    return scenario;
}

}  // namespace

int main() {
    using namespace lumen::conveval;

    const Scenario good = make_scenario();
    const RunReport baseline = run({good});

    CHECK(baseline.passed);
    CHECK(baseline.scenario_passes == 1);
    CHECK(baseline.scenarios.size() == 1);
    CHECK(baseline.scenarios[0].metrics.turn_count == 2);
    CHECK(baseline.scenarios[0].metrics.intent_matches == 2);
    CHECK(baseline.scenarios[0].metrics.action_matches == 2);
    CHECK(baseline.scenarios[0].metrics.citation_passes == 2);
    CHECK(baseline.scenarios[0].metrics.situation_passes == 1);
    CHECK(baseline.scenarios[0].metrics.handoff_passes == 1);
    CHECK(format_report(baseline).find("PASS") != std::string::npos);

    Scenario broken = good;
    broken.turns[0].observed.intent = "wrong.intent";
    broken.turns[0].observed.actions = {"wrong.action"};
    broken.turns[0].observed.citations.clear();
    broken.turns[1].observed.handoff_succeeded = false;
    broken.situation_checks[0].actual = "stale-scene";

    const RunReport failed_run = run({broken});
    CHECK(!failed_run.passed);
    CHECK(failed_run.scenarios.size() == 1);
    CHECK(!failed_run.scenarios[0].passed);
    CHECK(failed_run.scenarios[0].metrics.intent_matches == 1);
    CHECK(failed_run.scenarios[0].metrics.action_matches == 1);
    CHECK(failed_run.scenarios[0].metrics.citation_passes == 1);
    CHECK(failed_run.scenarios[0].metrics.situation_passes == 0);
    CHECK(failed_run.scenarios[0].metrics.handoff_passes == 0);
    CHECK(format_report(failed_run).find("FAIL") != std::string::npos);

    const RegressionReport regression = compare(baseline, failed_run);
    CHECK(!regression.passed);
    CHECK(regression.compared == 1);
    CHECK(regression.regressions == 1);
    CHECK(regression.removed == 0);
    CHECK(format_regression(regression).find("REGRESSED") !=
          std::string::npos);

    const RegressionReport recovery = compare(failed_run, baseline);
    CHECK(recovery.passed);
    CHECK(recovery.improvements == 1);

    const RunReport empty = run({});
    CHECK(!empty.passed);
    CHECK(!empty.suite_failures.empty());

    if (checks_failed == 0) {
        std::cout << "CHECK PASS " << checks_run << '/' << checks_run << '\n';
        return 0;
    }

    std::cout << "CHECK FAIL " << checks_run - checks_failed << '/'
              << checks_run << '\n';
    return 1;
}

#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace lumen::conveval {

enum class CitationSource {
    Manual,
    ProgramState,
    Other
};

struct Citation {
    CitationSource source{CitationSource::Other};
    std::string reference;
};

struct HandoffExpectation {
    bool checked{false};
    bool requested{false};
    bool require_success{true};
};

struct ExpectedTurn {
    std::string user_text;
    std::string intent;
    std::vector<std::string> actions;
    bool require_citation{true};

    // Empty means any non-empty Manual or ProgramState citation is sufficient.
    // When set, each listed source must appear in the answer's citations.
    std::vector<CitationSource> required_citation_sources;
    HandoffExpectation handoff;
};

struct ObservedTurn {
    std::string intent;
    std::vector<std::string> actions;
    std::vector<Citation> citations;
    bool handoff_requested{false};
    bool handoff_succeeded{false};
};

struct ScriptedTurn {
    ExpectedTurn expected;
    ObservedTurn observed;
};

struct SituationCheck {
    std::string name;
    std::string expected;
    std::string actual;
};

struct Scenario {
    std::string id;
    std::vector<ScriptedTurn> turns;
    std::vector<SituationCheck> situation_checks;
};

struct Metrics {
    std::size_t turn_count{0};

    std::size_t intent_checks{0};
    std::size_t intent_matches{0};

    std::size_t action_checks{0};
    std::size_t action_matches{0};

    std::size_t citation_checks{0};
    std::size_t citation_passes{0};

    std::size_t situation_checks{0};
    std::size_t situation_passes{0};

    std::size_t handoff_checks{0};
    std::size_t handoff_passes{0};

    std::size_t total_checks() const noexcept;
    std::size_t passed_checks() const noexcept;
    double score() const noexcept;
};

struct ScenarioResult {
    std::string id;
    bool passed{false};
    Metrics metrics;
    std::vector<std::string> failures;
};

struct RunReport {
    bool passed{false};
    std::size_t scenario_passes{0};
    std::vector<ScenarioResult> scenarios;
    std::vector<std::string> suite_failures;
};

struct RegressionDelta {
    std::string scenario_id;
    bool in_baseline{false};
    bool in_current{false};
    bool baseline_passed{false};
    bool current_passed{false};
    bool regressed{false};
    bool improved{false};
    double baseline_score{0.0};
    double current_score{0.0};
};

struct RegressionReport {
    bool passed{false};
    std::size_t compared{0};
    std::size_t regressions{0};
    std::size_t improvements{0};
    std::size_t added{0};
    std::size_t removed{0};
    std::vector<RegressionDelta> deltas;
};

// Scores supplied observations against synthetic scripted expectations.
// This harness performs no model inference or external I/O.
RunReport run(const std::vector<Scenario>& scenarios);
RegressionReport compare(const RunReport& baseline, const RunReport& current);
std::string format_report(const RunReport& report);
std::string format_regression(const RegressionReport& report);

}  // namespace lumen::conveval

#include "lumen/conveval/conveval.hpp"

#include <algorithm>
#include <cctype>
#include <iomanip>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace lumen::conveval {
namespace {

bool has_non_whitespace(const std::string& value) {
    return std::any_of(value.begin(), value.end(), [](unsigned char character) {
        return std::isspace(character) == 0;
    });
}

bool is_document_source(CitationSource source) {
    return source == CitationSource::Manual ||
           source == CitationSource::ProgramState;
}

bool has_source(const std::vector<Citation>& citations, CitationSource source) {
    return std::any_of(citations.begin(), citations.end(),
                       [source](const Citation& citation) {
                           return citation.source == source &&
                                  has_non_whitespace(citation.reference);
                       });
}

bool all_actions_named(const std::vector<std::string>& actions) {
    return std::all_of(actions.begin(), actions.end(), has_non_whitespace);
}

bool citations_pass(const ExpectedTurn& expected,
                    const ObservedTurn& observed) {
    if (!expected.require_citation) {
        return true;
    }

    if (observed.citations.empty()) {
        return false;
    }

    bool found_document_source = false;
    for (const Citation& citation : observed.citations) {
        if (!is_document_source(citation.source) ||
            !has_non_whitespace(citation.reference)) {
            return false;
        }
        found_document_source = true;
    }

    if (!found_document_source) {
        return false;
    }

    for (CitationSource required : expected.required_citation_sources) {
        if (!is_document_source(required) ||
            !has_source(observed.citations, required)) {
            return false;
        }
    }
    return true;
}

bool handoff_passes(const HandoffExpectation& expected,
                    const ObservedTurn& observed) {
    if (observed.handoff_succeeded && !observed.handoff_requested) {
        return false;
    }
    if (observed.handoff_requested != expected.requested) {
        return false;
    }
    return !expected.requested || !expected.require_success ||
           observed.handoff_succeeded;
}

std::string ratio(std::size_t numerator, std::size_t denominator) {
    std::ostringstream output;
    output << numerator << '/' << denominator;
    return output.str();
}

const ScenarioResult* find_scenario(const RunReport& report,
                                    const std::string& id) {
    const auto found = std::find_if(
        report.scenarios.begin(), report.scenarios.end(),
        [&id](const ScenarioResult& scenario) { return scenario.id == id; });
    return found == report.scenarios.end() ? nullptr : &*found;
}

void add_failure(ScenarioResult& result, const std::string& message) {
    result.failures.push_back(message);
}

}  // namespace

std::size_t Metrics::total_checks() const noexcept {
    return intent_checks + action_checks + citation_checks + situation_checks +
           handoff_checks;
}

std::size_t Metrics::passed_checks() const noexcept {
    return intent_matches + action_matches + citation_passes +
           situation_passes + handoff_passes;
}

double Metrics::score() const noexcept {
    const std::size_t checks = total_checks();
    if (checks == 0) {
        return 1.0;
    }
    return static_cast<double>(passed_checks()) /
           static_cast<double>(checks);
}

RunReport run(const std::vector<Scenario>& scenarios) {
    RunReport report;
    std::set<std::string> seen_ids;

    if (scenarios.empty()) {
        report.suite_failures.push_back("suite contains no scenarios");
    }

    report.scenarios.reserve(scenarios.size());
    for (const Scenario& scenario : scenarios) {
        ScenarioResult result;
        result.id = scenario.id;

        if (!has_non_whitespace(scenario.id)) {
            add_failure(result, "scenario id is empty");
        } else if (!seen_ids.insert(scenario.id).second) {
            add_failure(result, "duplicate scenario id");
            report.suite_failures.push_back(
                "duplicate scenario id: " + scenario.id);
        }

        if (scenario.turns.empty()) {
            add_failure(result, "scenario contains no turns");
        }

        for (std::size_t index = 0; index < scenario.turns.size(); ++index) {
            const ScriptedTurn& turn = scenario.turns[index];
            const std::string prefix = "turn " + std::to_string(index + 1) + ":";
            ++result.metrics.turn_count;

            ++result.metrics.intent_checks;
            const bool intent_matches =
                has_non_whitespace(turn.expected.intent) &&
                turn.expected.intent == turn.observed.intent;
            if (intent_matches) {
                ++result.metrics.intent_matches;
            } else {
                add_failure(result, prefix + " intent mismatch");
            }

            ++result.metrics.action_checks;
            const bool actions_match =
                all_actions_named(turn.expected.actions) &&
                all_actions_named(turn.observed.actions) &&
                turn.expected.actions == turn.observed.actions;
            if (actions_match) {
                ++result.metrics.action_matches;
            } else {
                add_failure(result, prefix + " actions mismatch");
            }

            if (turn.expected.require_citation) {
                ++result.metrics.citation_checks;
                if (citations_pass(turn.expected, turn.observed)) {
                    ++result.metrics.citation_passes;
                } else {
                    add_failure(result, prefix +
                                            " citation missing or invalid; "
                                            "answers require Manual or "
                                            "ProgramState sources");
                }
            }

            if (turn.expected.handoff.checked) {
                ++result.metrics.handoff_checks;
                if (handoff_passes(turn.expected.handoff, turn.observed)) {
                    ++result.metrics.handoff_passes;
                } else {
                    add_failure(result, prefix +
                                            " Director handoff criteria failed");
                }
            }
        }

        for (std::size_t index = 0; index < scenario.situation_checks.size();
             ++index) {
            const SituationCheck& check = scenario.situation_checks[index];
            ++result.metrics.situation_checks;
            if (has_non_whitespace(check.name) &&
                check.expected == check.actual) {
                ++result.metrics.situation_passes;
            } else {
                add_failure(result, "situation check " +
                                        std::to_string(index + 1) +
                                        " failed: " + check.name);
            }
        }

        result.passed = result.failures.empty();
        if (result.passed) {
            ++report.scenario_passes;
        }
        report.scenarios.push_back(std::move(result));
    }

    report.passed =
        report.suite_failures.empty() &&
        !report.scenarios.empty() &&
        report.scenario_passes == report.scenarios.size();
    return report;
}

RegressionReport compare(const RunReport& baseline, const RunReport& current) {
    RegressionReport report;
    std::set<std::string> matched_current_ids;

    for (const ScenarioResult& before : baseline.scenarios) {
        RegressionDelta delta;
        delta.scenario_id = before.id;
        delta.in_baseline = true;
        delta.baseline_passed = before.passed;
        delta.baseline_score = before.metrics.score();

        const ScenarioResult* after = find_scenario(current, before.id);
        if (after == nullptr) {
            ++report.removed;
            delta.regressed = true;
        } else {
            delta.in_current = true;
            delta.current_passed = after->passed;
            delta.current_score = after->metrics.score();
            matched_current_ids.insert(after->id);
            ++report.compared;

            delta.regressed =
                (before.passed && !after->passed) ||
                (delta.current_score + 1.0e-12 < delta.baseline_score);
            delta.improved =
                (!before.passed && after->passed) ||
                (delta.current_score > delta.baseline_score + 1.0e-12);
        }

        if (delta.regressed) {
            ++report.regressions;
        }
        if (delta.improved) {
            ++report.improvements;
        }
        report.deltas.push_back(std::move(delta));
    }

    for (const ScenarioResult& after : current.scenarios) {
        if (matched_current_ids.find(after.id) != matched_current_ids.end()) {
            continue;
        }

        RegressionDelta delta;
        delta.scenario_id = after.id;
        delta.in_current = true;
        delta.current_passed = after.passed;
        delta.current_score = after.metrics.score();
        ++report.added;
        report.deltas.push_back(std::move(delta));
    }

    report.passed = report.regressions == 0 && report.removed == 0;
    return report;
}

std::string format_report(const RunReport& report) {
    std::ostringstream output;
    output << (report.passed ? "PASS " : "FAIL ") << report.scenario_passes
           << '/' << report.scenarios.size() << " scenarios\n";

    for (const ScenarioResult& scenario : report.scenarios) {
        const Metrics& metrics = scenario.metrics;
        output << (scenario.passed ? "PASS " : "FAIL ")
               << (has_non_whitespace(scenario.id) ? scenario.id : "<unnamed>")
               << " turns=" << metrics.turn_count
               << " intent=" << ratio(metrics.intent_matches,
                                       metrics.intent_checks)
               << " actions=" << ratio(metrics.action_matches,
                                        metrics.action_checks)
               << " citations=" << ratio(metrics.citation_passes,
                                           metrics.citation_checks)
               << " situations=" << ratio(metrics.situation_passes,
                                            metrics.situation_checks)
               << " handoffs=" << ratio(metrics.handoff_passes,
                                          metrics.handoff_checks)
               << " score=" << std::fixed << std::setprecision(1)
               << metrics.score() * 100.0 << "%\n";
        for (const std::string& failure : scenario.failures) {
            output << "  - " << failure << '\n';
        }
    }

    for (const std::string& failure : report.suite_failures) {
        output << "suite: " << failure << '\n';
    }
    return output.str();
}

std::string format_regression(const RegressionReport& report) {
    std::ostringstream output;
    output << (report.passed ? "PASS " : "FAIL ")
           << "regressions=" << report.regressions
           << " improvements=" << report.improvements
           << " added=" << report.added
           << " removed=" << report.removed
           << " compared=" << report.compared << '\n';

    for (const RegressionDelta& delta : report.deltas) {
        const char* status = "UNCHANGED";
        if (delta.regressed) {
            status = "REGRESSED";
        } else if (delta.improved) {
            status = "IMPROVED";
        } else if (!delta.in_baseline) {
            status = "ADDED";
        } else if (!delta.in_current) {
            status = "REMOVED";
        }

        output << status << ' ' << delta.scenario_id;
        if (delta.in_baseline && delta.in_current) {
            output << " score=" << std::fixed << std::setprecision(1)
                   << delta.baseline_score * 100.0 << "%->"
                   << delta.current_score * 100.0 << '%';
        }
        output << '\n';
    }
    return output.str();
}

}  // namespace lumen::conveval

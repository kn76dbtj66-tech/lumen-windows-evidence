// Coordinator C ABI for Luna Max S41.11 conversational eval harness.
#include "lumen/conveval/conveval.hpp"
using namespace lumen::conveval;
static Scenario make(const std::string& id, bool good) {
    Scenario sc; sc.id = id;
    ScriptedTurn t;
    t.expected.user_text = "siamo in teatro, scena lenta";
    t.expected.intent = "director_handoff";
    t.expected.actions = {"set_profile_theatre"};
    t.expected.handoff = {true, true, true};
    t.observed.intent = good ? "director_handoff" : "unknown";
    t.observed.actions = good ? std::vector<std::string>{"set_profile_theatre"}
                              : std::vector<std::string>{};
    if (good) t.observed.citations = {{CitationSource::Manual, "director.md"}};
    t.observed.handoff_requested = good;
    t.observed.handoff_succeeded = good;
    sc.turns.push_back(t);
    sc.situation_checks.push_back({"venue", "theatre", good ? "theatre" : "club"});
    return sc;
}
extern "C" {
int lumen_conveval_demo(double* out, int cap) {
    if (!out || cap < 6) return -1;
    auto good = run({make("theatre-handoff", true), make("club-drop", true)});
    auto bad = run({make("theatre-handoff", false)});
    auto reg = compare(good, bad);
    out[0] = good.passed ? 1 : 0;
    out[1] = static_cast<double>(good.scenario_passes);
    out[2] = good.scenarios.empty() ? 0 : good.scenarios[0].metrics.score();
    out[3] = bad.passed ? 1 : 0;
    out[4] = static_cast<double>(reg.regressions);
    out[5] = reg.passed ? 1 : 0;
    return 6;
}
}

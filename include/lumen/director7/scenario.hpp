#pragma once
// Seeded scenario generation + trace invariant audit: regression
// evidence machinery. generateScenario builds a deterministic,
// valid show timeline (house -> performance sections with speech /
// applause / silence interludes -> post-show) from a seed, so a
// failing show can be replayed exactly. auditTrace checks a recorded
// (base, final) intent trace against the invariants every director
// wave promises — tighten-only, emergency/house never dimmed, no
// strobe in calm/house kinds, no saturated-red strobe, monotonic
// time, optional strobe-seconds ceiling — and reports metrics.
// Synthetic inputs only: passing a scenario is model evidence on
// this target, not live-audio or Windows verification.
#include "lumen/director7/consensus.hpp"
#include <map>

namespace lumen::director7 {

struct ScenarioConfig {
    std::uint64_t seed = 1;
    int ticks = 64;                 // [1, 10000]
    std::int64_t tickMs = 1000;     // (0, 60000]
    bool includeEmergency = false;  // one operator emergency mid-show
    bool valid(std::string* err = nullptr) const;
};

struct ScenarioTick {
    d2::Situation situation;
    d3::Signals3 signals;
    std::int64_t nowMs = 0;
};

// Deterministic: same config -> identical ticks, byte for byte in
// every field that matters. Invalid config -> empty vector.
std::vector<ScenarioTick> generateScenario(const ScenarioConfig& cfg = {});

struct TraceEntry {
    d3::Situation19 kind = d3::Situation19::Unknown;
    d2::Intent base;                // what the previous wave granted
    d2::Intent finalIntent;         // what this wave granted
    std::int64_t nowMs = 0;
    bool granted = true;
};

struct TraceReport {
    int ticks = 0;
    int violations = 0;
    std::map<std::string, int> violationCounts;  // stable codes
    double meanIntensity = 0, peakIntensity = 0;
    double strobeSec = 0;           // granted strobe time (dt-capped)
    double meanDistanceFromBase = 0;
    bool ok() const { return violations == 0; }
    std::string summary() const;    // deterministic one-block report
};

// maxStrobeSec < 0 = no ceiling. dt per entry is the gap to the next
// entry (last entry reuses the previous gap), clamped to [0,10] s;
// ungranted entries contribute no strobe time or intensity metrics.
TraceReport auditTrace(const std::vector<TraceEntry>& trace,
                       double maxStrobeSec = -1.0);

} // namespace lumen::director7

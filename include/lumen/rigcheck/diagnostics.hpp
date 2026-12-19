#pragma once
// LUMEN rig check: per-fixture diagnostics aggregation.
// Folds lamp life, RDM sensor state, RDM responsiveness and patch sanity
// into one health score + issue list, so the checklist and any UI render
// the same verdict. Pure model: inputs are snapshots, nothing is probed.
#include "lumen/rigcheck/lamp_hours.hpp"
#include "lumen/rigcheck/rdm_sensors.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::rigcheck {

enum class Severity { Info, Warning, Blocker };
[[nodiscard]] const char* toString(Severity s);

struct Issue {
    Severity severity = Severity::Info;
    std::string code;     // stable machine code, e.g. "lamp.overdue"
    std::string message;  // human-readable, includes the numbers
    int fixtureId = 0;    // 0 = rig-wide
};

// Snapshot of everything known about one patched fixture at check time.
// Optional fields mean "not measured" and are reported as such, never
// silently treated as healthy.
struct FixtureDiag {
    int fixtureId = 0;
    std::string name;
    std::string profileId;
    int universe = 1;
    int address = 1;                 // 1..512
    int footprint = 0;               // DMX slots, 0 = unknown
    bool patched = true;

    // RDM discovery / responsiveness (virtual or real, caller-supplied).
    bool rdmExpected = false;        // profile declares RDM support
    std::optional<bool> rdmResponding;
    std::optional<std::int64_t> rdmLastSeenEpoch;
    std::string rdmUid;              // "MMMM:DDDDDDDD" display form, may be empty
    std::optional<bool> identifyTested;   // operator confirmed blink/identify
    std::optional<bool> outputTested;     // dimmer/colour sweep seen working
    std::optional<bool> movementTested;   // pan/tilt (movers) seen working
    bool isMover = false;

    std::optional<LampTracker> lamp;      // nullopt = no lamp tracking
    std::optional<LampState> lampState;   // last RDM LAMP_STATE, if read
    const SensorBank* sensors = nullptr;  // not owned; may be null
    std::optional<double> supplyVolts;    // measured/estimated feed voltage
};

struct DiagOptions {
    std::int64_t nowEpoch = 0;
    std::int64_t sensorMaxAgeSeconds = 300;
    std::int64_t rdmMaxAgeSeconds = 900;
    double supplyVoltsMin = 207.0;   // 230 V -10%
    double supplyVoltsMax = 253.0;   // 230 V +10%
};

struct FixtureHealth {
    int fixtureId = 0;
    int score = 100;                 // 0..100, deductions per issue
    std::vector<Issue> issues;
    [[nodiscard]] bool hasBlocker() const;
    [[nodiscard]] const char* grade() const;  // "A".."F" from score/blockers
};

[[nodiscard]] FixtureHealth diagnoseFixture(const FixtureDiag& f,
                                            const DiagOptions& opts = {});

// Whole-rig roll-up: mean/min score, counts, all issues sorted
// blocker-first then by fixture id.
struct RigHealth {
    std::vector<FixtureHealth> fixtures;
    std::vector<Issue> issues;       // flattened, sorted
    double meanScore = 100.0;
    int minScore = 100;
    std::size_t blockers = 0, warnings = 0, infos = 0;
    [[nodiscard]] bool showReady() const { return blockers == 0; }
};
[[nodiscard]] RigHealth diagnoseRig(const std::vector<FixtureDiag>& fixtures,
                                    const DiagOptions& opts = {});

// Patch-level problems diagnoseFixture cannot see alone: address overlaps
// within a universe, duplicate fixture ids, footprint running past 512.
[[nodiscard]] std::vector<Issue> patchIssues(const std::vector<FixtureDiag>& fixtures);

}  // namespace lumen::rigcheck

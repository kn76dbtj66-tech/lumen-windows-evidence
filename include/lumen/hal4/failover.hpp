#pragma once
// LUMEN hal4 -- failover state machine (depth layer over hal/hal2/hal3).
//
// hal2::RoutingMatrix::plan() is a stateless snapshot: "given these
// endpoints, who would carry each universe right now". This module is the
// stateful layer a live desk needs on top: per-universe primary/backup
// groups observed over time, with failure debounce, recovery hold,
// cooldown, flap damping, revertive/non-revertive behaviour, operator pin
// and manual failover -- producing an explainable decision plus an ordered
// advisory step list for the operator/registry to execute.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): advisory only. Nothing here sends a
// frame, opens a device, or enables output. A decision whose carrier has
// output OFF is flagged awaitingEnable; enabling stays an explicit
// per-adapter user action in hal::AdapterRegistry, never a side effect of
// failover. Emergency switches (carrier gone) are never blocked by
// cooldown or flap damping -- damping only suppresses elective switches,
// so the desk is never trapped on a dead adapter. All timestamps are
// caller-supplied milliseconds; no wall clock is read.
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "lumen/hal/hal.hpp"
#include "lumen/hal2/common.hpp"
#include "lumen/hal2/routing.hpp"
#include "lumen/hal4/diagnostics.hpp"

namespace lumen::hal4 {

struct FailoverCandidate {
    std::string adapterId;
    int address = 0;                        // meaning per kind (hal2 routing)
    hal2::RouteRole role = hal2::RouteRole::Primary;
    int priority = 0;                       // tie-break in role; higher wins
    bool routeEnabled = true;               // route switch, NOT output enable
    bool operator==(const FailoverCandidate&) const = default;
};

struct FailoverPolicy {
    std::int64_t failAfterMs = 500;         // carrier bad this long => switch
    bool immediateOnDisconnect = true;      // disconnect skips the debounce
    std::int64_t recoverAfterMs = 5000;     // better candidate stable this long
    std::int64_t cooldownMs = 10000;        // min gap between elective switches
    int maxSwitchesPerWindow = 4;           // flap damping budget
    std::int64_t switchWindowMs = 60000;
    bool revertive = true;                  // return to primary when it recovers
    double minHealthScore = 40.0;           // below => not an eligible carrier
    bool makeBeforeBreak = true;            // promote new before demoting old
    bool operator==(const FailoverPolicy&) const = default;
};
[[nodiscard]] std::vector<hal2::Issue> validatePolicy(const FailoverPolicy& p);
[[nodiscard]] std::vector<hal2::Issue> validateCandidates(
    int logicalUniverse, const std::vector<FailoverCandidate>& candidates);

// What the planner sees of one adapter at one tick. Build from an
// AdapterMonitor assessment + registry state, or fabricate in tests.
struct CandidateObservation {
    std::string adapterId;
    bool connected = false;
    bool outputEnabled = false;             // informational; never flipped here
    HealthState health = HealthState::Unknown;
    double healthScore = 0.0;               // 0..100 (Assessment::score)
    bool operator==(const CandidateObservation&) const = default;
};
[[nodiscard]] CandidateObservation observationFrom(const Assessment& a);

// Advisory execution steps, in order. The registry/operator performs them;
// hal4 only lists them. AwaitOperatorEnable appears whenever the chosen
// carrier's output is OFF (the safe default) -- failover never enables.
enum class PlanStepKind {
    VerifyCandidate,        // confirm carrier still connected/healthy
    AwaitOperatorEnable,    // operator must explicitly enable output
    PromoteCandidate,       // make candidate the active route
    DemotePrevious,         // previous carrier becomes standby
    RequestBlackoutPrevious,// ask registry for a zero frame on the old route
    HoldCurrent,            // no change; keep observing
    AlertOperator,          // no carrier / manual intervention needed
};
[[nodiscard]] const char* planStepKindName(PlanStepKind k);
struct PlanStep {
    PlanStepKind kind = PlanStepKind::HoldCurrent;
    std::string adapterId;                  // subject adapter (may be empty)
    std::string detail;
    bool operator==(const PlanStep&) const = default;
};

enum class FailoverState {
    NoCandidate,    // group has no usable candidates configured
    Active,         // a carrier is selected and eligible
    HoldingBad,     // carrier bad, debounce running, no switch yet
    AllDown,        // candidates exist, none eligible
    Pinned,         // operator pin is the carrier
    Damped,         // elective switch suppressed by cooldown/flap budget
};
[[nodiscard]] const char* failoverStateName(FailoverState s);

struct CandidateVerdict {
    std::string adapterId;
    bool eligible = false;
    std::string reason;                     // why eligible / suppressed
};

struct FailoverDecision {
    int logicalUniverse = 1;
    FailoverState state = FailoverState::NoCandidate;
    std::optional<std::string> activeAdapterId;
    std::optional<std::string> previousAdapterId;
    bool switched = false;                  // carrier changed this tick
    bool emergency = false;                 // switch away from a dead carrier
    bool awaitingEnable = false;            // carrier output OFF
    bool damped = false;                    // elective switch suppressed
    std::string code;                       // stable machine code
    std::string message;
    std::vector<PlanStep> steps;
    std::vector<CandidateVerdict> verdicts; // every candidate, best first
    std::int64_t atMs = 0;
};

struct FailoverEvent {
    std::int64_t atMs = 0;
    int logicalUniverse = 1;
    std::string code;   // initial-selection|switch|emergency-switch|all-down|
                        // recovered|pin-set|pin-cleared|manual-failover|damped
    std::string fromAdapterId;
    std::string toAdapterId;
    std::string message;
    bool operator==(const FailoverEvent&) const = default;
};

// One logical universe, its candidate routes, and the failover state.
class FailoverGroup {
public:
    FailoverGroup(int logicalUniverse, std::vector<FailoverCandidate> candidates,
                  FailoverPolicy policy = {})
        : universe_(logicalUniverse), candidates_(std::move(candidates)),
          policy_(policy) {}

    [[nodiscard]] int logicalUniverse() const { return universe_; }
    [[nodiscard]] const std::vector<FailoverCandidate>& candidates() const {
        return candidates_;
    }
    [[nodiscard]] const FailoverPolicy& policy() const { return policy_; }
    void setPolicy(FailoverPolicy p) { policy_ = p; }
    [[nodiscard]] const std::optional<std::string>& activeAdapterId() const {
        return active_;
    }
    [[nodiscard]] const std::optional<std::string>& pinnedAdapterId() const {
        return pin_;
    }
    [[nodiscard]] std::uint64_t switchCount() const { return switchCount_; }
    [[nodiscard]] const std::vector<FailoverEvent>& events() const { return events_; }
    // True when the group has a backup/mirror beyond the carrier role set,
    // i.e. losing the carrier does not black out the universe.
    [[nodiscard]] bool hasRedundancy() const;

    // Operator pin: prefer this adapter whenever it is eligible. A pinned
    // carrier that dies still emergency-switches away; the pin is kept and
    // reclaimed after the recovery hold. Unknown id => false, no change.
    bool pin(const std::string& adapterId, std::int64_t nowMs);
    void unpin(std::int64_t nowMs);
    // Manual failover request: switch at the next observe() tick to the
    // best eligible non-carrier (or to targetId if given and eligible),
    // bypassing cooldown/damping but never eligibility. Cleared when acted
    // on or when no eligible target exists at that tick.
    bool requestManualFailover(std::int64_t nowMs,
                               const std::string& targetId = "");
    void reset(std::int64_t nowMs);         // forget carrier/history/pin

    // Advance the state machine one tick. Observations are keyed by
    // adapter id; a candidate with no observation is treated as
    // disconnected/unknown (suppressed, reason recorded).
    FailoverDecision observe(
        const std::map<std::string, CandidateObservation>& observations,
        std::int64_t nowMs);
private:
    struct Ranked {
        FailoverCandidate candidate;
        CandidateObservation obs;
        bool eligible = false;
        std::string reason;
    };
    [[nodiscard]] std::vector<Ranked> rank(
        const std::map<std::string, CandidateObservation>& observations) const;
    [[nodiscard]] bool electiveSwitchAllowed(std::int64_t nowMs,
                                             std::string* why) const;
    FailoverDecision decide(FailoverState state, std::string code,
                            std::string message, std::int64_t nowMs,
                            const std::vector<Ranked>& ranked) const;
    void recordSwitch(const std::optional<std::string>& from,
                      const std::string& to, std::int64_t nowMs, bool emergency,
                      const std::string& code, const std::string& message);
    void logEvent(FailoverEvent e);

    int universe_;
    std::vector<FailoverCandidate> candidates_;
    FailoverPolicy policy_;
    std::optional<std::string> active_;
    std::optional<std::string> pin_;
    std::optional<std::string> manualTarget_;
    bool manualRequested_ = false;
    std::int64_t carrierBadSinceMs_ = -1;   // debounce start; -1 = carrier ok
    std::string challengerId_;              // better candidate being timed
    std::int64_t challengerSinceMs_ = -1;
    std::int64_t lastSwitchMs_ = -1;
    std::vector<std::int64_t> switchTimesMs_;
    std::uint64_t switchCount_ = 0;
    bool wasAllDown_ = false;
    std::vector<FailoverEvent> events_;     // bounded, oldest evicted
};

// All universes together: group management, one-tick observation fan-in,
// coverage summary and a text rendering for diagnostics screens.
class FailoverManager {
public:
    bool addGroup(FailoverGroup group, std::string* error = nullptr);
    bool removeGroup(int logicalUniverse);
    [[nodiscard]] FailoverGroup* group(int logicalUniverse);
    [[nodiscard]] std::vector<int> universes() const;   // sorted
    [[nodiscard]] std::size_t size() const { return groups_.size(); }

    // Build groups from a hal2 routing matrix (enabled+disabled routes;
    // mirrors stay candidates but are never chosen as carrier -- they run
    // in parallel under the registry, failover only picks primary/backup).
    static FailoverManager fromRouting(const hal2::RoutingMatrix& matrix,
                                       FailoverPolicy policy = {});

    std::vector<FailoverDecision> observeAll(
        const std::map<std::string, CandidateObservation>& observations,
        std::int64_t nowMs);
    [[nodiscard]] const std::vector<FailoverDecision>& lastDecisions() const {
        return last_;
    }
    [[nodiscard]] std::vector<int> uncoveredUniverses() const;  // AllDown/NoCandidate
    [[nodiscard]] std::vector<int> awaitingEnableUniverses() const;
    [[nodiscard]] std::vector<int> singlePointOfFailureUniverses() const;
    [[nodiscard]] std::vector<FailoverEvent> allEvents() const; // by time
    [[nodiscard]] std::string exportText() const;   // last decisions, 1 line each
private:
    std::map<int, FailoverGroup> groups_;
    std::vector<FailoverDecision> last_;
};

}  // namespace lumen::hal4

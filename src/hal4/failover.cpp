// LUMEN hal4 failover: stateful per-universe carrier selection with
// debounce, recovery hold, cooldown, flap damping, pin and manual
// failover. Advisory only: decisions + ordered steps, never transmit/enable.
#include "lumen/hal4/failover.hpp"

#include <algorithm>
#include <set>

namespace lumen::hal4 {
namespace {

int roleRank(hal2::RouteRole r) {
    switch (r) {
        case hal2::RouteRole::Primary: return 0;
        case hal2::RouteRole::Backup: return 1;
        case hal2::RouteRole::Mirror: return 2;
    }
    return 2;
}
// Strictly better route (role, then priority). Health score deliberately
// does not make a challenger "better": score jitter must not flap routes.
bool routeBetter(const FailoverCandidate& a, const FailoverCandidate& b) {
    if (roleRank(a.role) != roleRank(b.role)) return roleRank(a.role) < roleRank(b.role);
    return a.priority > b.priority;
}
constexpr std::size_t kMaxEvents = 256;

}  // namespace

const char* planStepKindName(PlanStepKind k) {
    switch (k) {
        case PlanStepKind::VerifyCandidate: return "verify-candidate";
        case PlanStepKind::AwaitOperatorEnable: return "await-operator-enable";
        case PlanStepKind::PromoteCandidate: return "promote-candidate";
        case PlanStepKind::DemotePrevious: return "demote-previous";
        case PlanStepKind::RequestBlackoutPrevious: return "request-blackout-previous";
        case PlanStepKind::HoldCurrent: return "hold-current";
        case PlanStepKind::AlertOperator: return "alert-operator";
    }
    return "hold-current";
}
const char* failoverStateName(FailoverState s) {
    switch (s) {
        case FailoverState::NoCandidate: return "no-candidate";
        case FailoverState::Active: return "active";
        case FailoverState::HoldingBad: return "holding-bad";
        case FailoverState::AllDown: return "all-down";
        case FailoverState::Pinned: return "pinned";
        case FailoverState::Damped: return "damped";
    }
    return "no-candidate";
}

std::vector<hal2::Issue> validatePolicy(const FailoverPolicy& p) {
    std::vector<hal2::Issue> out;
    auto err = [&](const char* code, const std::string& msg) {
        out.push_back({hal2::Severity::Error, code, msg, ""});
    };
    if (p.failAfterMs < 0) err("policy-fail-after", "failAfterMs must be >= 0");
    if (p.recoverAfterMs < 0) err("policy-recover-after", "recoverAfterMs must be >= 0");
    if (p.cooldownMs < 0) err("policy-cooldown", "cooldownMs must be >= 0");
    if (p.maxSwitchesPerWindow < 1)
        err("policy-max-switches", "maxSwitchesPerWindow must be >= 1");
    if (p.switchWindowMs <= 0) err("policy-switch-window", "switchWindowMs must be > 0");
    if (p.minHealthScore < 0.0 || p.minHealthScore > 100.0)
        err("policy-min-health", "minHealthScore must be in 0..100");
    return out;
}

std::vector<hal2::Issue> validateCandidates(
    int logicalUniverse, const std::vector<FailoverCandidate>& candidates) {
    std::vector<hal2::Issue> out;
    const std::string ctx = "U" + std::to_string(logicalUniverse);
    auto add = [&](hal2::Severity sev, const char* code, std::string msg) {
        out.push_back({sev, code, std::move(msg), ctx});
    };
    if (logicalUniverse < 1)
        add(hal2::Severity::Error, "failover-universe", "logical universe must be >= 1");
    if (candidates.empty()) {
        add(hal2::Severity::Error, "failover-no-candidates",
            "universe has no failover candidates");
        return out;
    }
    std::set<std::string> seen;
    bool anyPrimary = false, anyCarrier = false;
    for (const auto& c : candidates) {
        if (c.adapterId.empty())
            add(hal2::Severity::Error, "failover-candidate-id", "candidate adapter id is empty");
        else if (!seen.insert(c.adapterId).second)
            add(hal2::Severity::Error, "failover-candidate-duplicate",
                "adapter '" + c.adapterId + "' appears twice for one universe");
        if (c.address < 0)
            add(hal2::Severity::Error, "failover-candidate-address",
                "candidate address must be >= 0");
        if (c.role == hal2::RouteRole::Primary) anyPrimary = true;
        if (c.role != hal2::RouteRole::Mirror) anyCarrier = true;
    }
    if (!anyCarrier)
        add(hal2::Severity::Error, "failover-only-mirrors",
            "mirrors run in parallel and cannot be the failover carrier");
    else if (!anyPrimary)
        add(hal2::Severity::Warning, "failover-no-primary",
            "no primary route; a backup will carry the universe");
    if (candidates.size() == 1)
        add(hal2::Severity::Warning, "failover-single-candidate",
            "single candidate: universe is a single point of failure");
    return out;
}

CandidateObservation observationFrom(const Assessment& a) {
    CandidateObservation o;
    o.adapterId = a.adapterId;
    o.connected = a.connected;
    o.outputEnabled = a.outputEnabled;
    o.health = a.state;
    o.healthScore = a.score;
    return o;
}

bool FailoverGroup::hasRedundancy() const {
    int carriers = 0;
    for (const auto& c : candidates_)
        if (c.role != hal2::RouteRole::Mirror && c.routeEnabled) ++carriers;
    return carriers >= 2;
}

void FailoverGroup::logEvent(FailoverEvent e) {
    events_.push_back(std::move(e));
    while (events_.size() > kMaxEvents) events_.erase(events_.begin());
}

bool FailoverGroup::pin(const std::string& adapterId, std::int64_t nowMs) {
    const bool known = std::any_of(candidates_.begin(), candidates_.end(),
        [&](const FailoverCandidate& c) { return c.adapterId == adapterId; });
    if (!known) return false;
    pin_ = adapterId;
    logEvent({nowMs, universe_, "pin-set", active_.value_or(""), adapterId,
              "operator pinned '" + adapterId + "'"});
    return true;
}
void FailoverGroup::unpin(std::int64_t nowMs) {
    if (!pin_) return;
    logEvent({nowMs, universe_, "pin-cleared", *pin_, active_.value_or(""),
              "operator pin cleared"});
    pin_.reset();
}
bool FailoverGroup::requestManualFailover(std::int64_t /*nowMs*/,
                                          const std::string& targetId) {
    if (!targetId.empty()) {
        const bool known = std::any_of(candidates_.begin(), candidates_.end(),
            [&](const FailoverCandidate& c) { return c.adapterId == targetId; });
        if (!known) return false;
        manualTarget_ = targetId;
    } else {
        manualTarget_.reset();
    }
    manualRequested_ = true;
    return true;
}
void FailoverGroup::reset(std::int64_t /*nowMs*/) {
    active_.reset();
    pin_.reset();
    manualTarget_.reset();
    manualRequested_ = false;
    carrierBadSinceMs_ = -1;
    challengerId_.clear();
    challengerSinceMs_ = -1;
    lastSwitchMs_ = -1;
    switchTimesMs_.clear();
    switchCount_ = 0;
    wasAllDown_ = false;
    events_.clear();
}

std::vector<FailoverGroup::Ranked> FailoverGroup::rank(
    const std::map<std::string, CandidateObservation>& observations) const {
    std::vector<Ranked> out;
    for (const auto& c : candidates_) {
        Ranked r;
        r.candidate = c;
        const auto it = observations.find(c.adapterId);
        if (it != observations.end()) r.obs = it->second;
        else r.obs.adapterId = c.adapterId;
        if (!c.routeEnabled) {
            r.reason = "route disabled";
        } else if (c.role == hal2::RouteRole::Mirror) {
            r.reason = "mirror route runs in parallel, never the carrier";
        } else if (it == observations.end()) {
            r.reason = "no observation (treated as disconnected)";
        } else if (!r.obs.connected) {
            r.reason = "disconnected";
        } else if (r.obs.health == HealthState::Offline ||
                   r.obs.health == HealthState::Critical) {
            r.reason = std::string("health ") + healthStateName(r.obs.health);
        } else if (r.obs.health == HealthState::Unknown) {
            r.reason = "health unknown (no fresh diagnostics)";
        } else if (r.obs.healthScore < policy_.minHealthScore) {
            r.reason = "health score below policy minimum";
        } else {
            r.eligible = true;
            r.reason = r.obs.outputEnabled ? "eligible" : "eligible, output OFF";
        }
        out.push_back(std::move(r));
    }
    std::sort(out.begin(), out.end(), [](const Ranked& a, const Ranked& b) {
        if (a.eligible != b.eligible) return a.eligible > b.eligible;
        if (roleRank(a.candidate.role) != roleRank(b.candidate.role))
            return roleRank(a.candidate.role) < roleRank(b.candidate.role);
        if (a.candidate.priority != b.candidate.priority)
            return a.candidate.priority > b.candidate.priority;
        if (a.obs.healthScore != b.obs.healthScore)
            return a.obs.healthScore > b.obs.healthScore;
        return a.candidate.adapterId < b.candidate.adapterId;
    });
    return out;
}

bool FailoverGroup::electiveSwitchAllowed(std::int64_t nowMs,
                                          std::string* why) const {
    if (lastSwitchMs_ >= 0 && nowMs - lastSwitchMs_ < policy_.cooldownMs) {
        if (why) *why = "cooldown after last switch";
        return false;
    }
    int inWindow = 0;
    for (std::int64_t t : switchTimesMs_)
        if (nowMs - t < policy_.switchWindowMs) ++inWindow;
    if (inWindow >= policy_.maxSwitchesPerWindow) {
        if (why) *why = "flap budget exhausted (" + std::to_string(inWindow) +
                        " switches in window)";
        return false;
    }
    return true;
}

void FailoverGroup::recordSwitch(const std::optional<std::string>& from,
                                 const std::string& to, std::int64_t nowMs,
                                 bool emergency, const std::string& code,
                                 const std::string& message) {
    if (from && *from != to) {
        ++switchCount_;
        switchTimesMs_.push_back(nowMs);
    }
    lastSwitchMs_ = nowMs;
    carrierBadSinceMs_ = -1;
    challengerId_.clear();
    challengerSinceMs_ = -1;
    logEvent({nowMs, universe_, code, from.value_or(""), to, message});
    (void)emergency;
}

FailoverDecision FailoverGroup::decide(FailoverState state, std::string code,
                                       std::string message, std::int64_t nowMs,
                                       const std::vector<Ranked>& ranked) const {
    FailoverDecision d;
    d.logicalUniverse = universe_;
    d.state = state;
    d.activeAdapterId = active_;
    d.code = std::move(code);
    d.message = std::move(message);
    d.atMs = nowMs;
    for (const auto& r : ranked)
        d.verdicts.push_back({r.candidate.adapterId, r.eligible, r.reason});
    if (active_) {
        const auto it = std::find_if(ranked.begin(), ranked.end(),
            [&](const Ranked& r) { return r.candidate.adapterId == *active_; });
        if (it != ranked.end()) d.awaitingEnable = !it->obs.outputEnabled;
    }
    return d;
}

FailoverDecision FailoverGroup::observe(
    const std::map<std::string, CandidateObservation>& observations,
    std::int64_t nowMs) {
    const std::vector<Ranked> ranked = rank(observations);
    auto findRanked = [&](const std::string& id) -> const Ranked* {
        for (const auto& r : ranked)
            if (r.candidate.adapterId == id) return &r;
        return nullptr;
    };
    auto bestEligible = [&](const std::string& excludeId = "") -> const Ranked* {
        // Pin wins over route order whenever it is eligible.
        if (pin_ && *pin_ != excludeId) {
            const Ranked* p = findRanked(*pin_);
            if (p && p->eligible) return p;
        }
        for (const auto& r : ranked)
            if (r.eligible && r.candidate.adapterId != excludeId) return &r;
        return nullptr;
    };
    auto finish = [&](FailoverDecision d, const std::optional<std::string>& previous) {
        d.previousAdapterId = previous;
        // Advisory steps. Failover never enables output: an OFF carrier
        // always gets an explicit await-operator-enable step.
        if (d.activeAdapterId) {
            const std::string& active = *d.activeAdapterId;
            std::vector<PlanStep> promote = {
                {PlanStepKind::VerifyCandidate, active,
                 "confirm carrier is connected and healthy"}};
            if (d.awaitingEnable)
                promote.push_back({PlanStepKind::AwaitOperatorEnable, active,
                                   "operator must explicitly enable output "
                                   "(failover never enables)"});
            if (d.switched)
                promote.push_back({PlanStepKind::PromoteCandidate, active,
                                   "make this route the active carrier"});
            std::vector<PlanStep> demote;
            if (d.switched && previous && *previous != active) {
                const Ranked* prev = findRanked(*previous);
                if (prev && prev->obs.connected)
                    demote.push_back({PlanStepKind::RequestBlackoutPrevious, *previous,
                                      "ask registry for a zero frame on the old route"});
                demote.push_back({PlanStepKind::DemotePrevious, *previous,
                                  "previous carrier becomes standby"});
            }
            if (policy_.makeBeforeBreak) {
                d.steps = promote;
                d.steps.insert(d.steps.end(), demote.begin(), demote.end());
            } else {
                d.steps = demote;
                d.steps.insert(d.steps.end(), promote.begin(), promote.end());
            }
            if (!d.switched)
                d.steps.push_back({PlanStepKind::HoldCurrent, active,
                                   "keep current carrier, keep observing"});
        } else {
            d.steps.push_back({PlanStepKind::AlertOperator, "",
                               "no eligible carrier for this universe"});
        }
        return d;
    };
    auto switchTo = [&](const Ranked& target, bool emergency,
                        const std::string& code, const std::string& message) {
        const auto previous = active_;
        active_ = target.candidate.adapterId;
        wasAllDown_ = false;
        recordSwitch(previous, *active_, nowMs, emergency, code, message);
        FailoverDecision d = decide(
            pin_ && *pin_ == *active_ ? FailoverState::Pinned : FailoverState::Active,
            code, message, nowMs, ranked);
        d.switched = previous.has_value() && *previous != *active_;
        d.emergency = emergency;
        return finish(std::move(d), previous);
    };

    if (candidates_.empty()) {
        manualRequested_ = false;
        return finish(decide(FailoverState::NoCandidate, "no-candidate",
                             "no candidates configured for this universe",
                             nowMs, ranked), active_);
    }

    // No carrier yet (startup or after all-down): select immediately.
    if (!active_) {
        manualRequested_ = false;
        manualTarget_.reset();
        if (const Ranked* best = bestEligible()) {
            const bool recovered = wasAllDown_;
            FailoverDecision d = switchTo(
                *best, false,
                recovered ? "recovered" : "initial-selection",
                recovered ? "carrier recovered: '" + best->candidate.adapterId + "'"
                          : "initial carrier: '" + best->candidate.adapterId + "'");
            d.switched = recovered;  // initial selection is not a switch
            return d;
        }
        if (!wasAllDown_) {
            wasAllDown_ = true;
            logEvent({nowMs, universe_, "all-down", "", "",
                      "no eligible carrier"});
        }
        return finish(decide(FailoverState::AllDown, "all-down",
                             "no eligible carrier for this universe",
                             nowMs, ranked), std::nullopt);
    }

    const Ranked* carrier = findRanked(*active_);
    const bool carrierEligible = carrier && carrier->eligible;

    // Manual failover: bypasses cooldown/damping, never eligibility.
    if (manualRequested_) {
        manualRequested_ = false;
        const Ranked* target = nullptr;
        if (manualTarget_) {
            const Ranked* t = findRanked(*manualTarget_);
            if (t && t->eligible && t->candidate.adapterId != *active_) target = t;
        } else {
            target = bestEligible(*active_);
        }
        manualTarget_.reset();
        if (target)
            return switchTo(*target, false, "manual-failover",
                            "operator-requested failover to '" +
                                target->candidate.adapterId + "'");
        return finish(decide(carrierEligible ? FailoverState::Active
                                             : FailoverState::HoldingBad,
                             "manual-unavailable",
                             "manual failover requested but no eligible target",
                             nowMs, ranked), active_);
    }

    // Carrier bad: debounce, then emergency switch. Cooldown/flap damping
    // never block leaving a dead carrier.
    if (!carrierEligible) {
        const bool disconnected = !carrier || !carrier->obs.connected;
        if (carrierBadSinceMs_ < 0) carrierBadSinceMs_ = nowMs;
        const bool debounceDone =
            (disconnected && policy_.immediateOnDisconnect) ||
            nowMs - carrierBadSinceMs_ >= policy_.failAfterMs;
        if (!debounceDone)
            return finish(decide(FailoverState::HoldingBad, "carrier-bad-debounce",
                                 "carrier '" + *active_ + "' unhealthy (" +
                                     (carrier ? carrier->reason : "missing") +
                                     "); failover debounce running",
                                 nowMs, ranked), active_);
        if (const Ranked* best = bestEligible(*active_))
            return switchTo(*best, true, "emergency-switch",
                            "carrier '" + *active_ + "' failed (" +
                                (carrier ? carrier->reason : "missing") +
                                "); emergency switch to '" +
                                best->candidate.adapterId + "'");
        const auto previous = active_;
        active_.reset();
        carrierBadSinceMs_ = -1;
        wasAllDown_ = true;
        logEvent({nowMs, universe_, "all-down", previous.value_or(""), "",
                  "carrier failed and no backup is eligible"});
        return finish(decide(FailoverState::AllDown, "all-down",
                             "carrier failed and no backup is eligible",
                             nowMs, ranked), previous);
    }
    carrierBadSinceMs_ = -1;

    // Carrier healthy. Elective switch only toward a strictly better route
    // (or the pin), only when revertive (pin reclaim always allowed), only
    // after the challenger stayed eligible for the recovery hold, and only
    // inside cooldown/flap budget.
    const Ranked* challenger = nullptr;
    bool pinChallenger = false;
    if (pin_ && *pin_ != *active_) {
        const Ranked* p = findRanked(*pin_);
        if (p && p->eligible) { challenger = p; pinChallenger = true; }
    }
    if (!challenger && policy_.revertive) {
        for (const auto& r : ranked) {
            if (r.eligible && r.candidate.adapterId != *active_ && carrier &&
                routeBetter(r.candidate, carrier->candidate)) {
                challenger = &r;
                break;
            }
        }
    }
    if (!challenger) {
        challengerId_.clear();
        challengerSinceMs_ = -1;
        return finish(decide(pin_ && *pin_ == *active_ ? FailoverState::Pinned
                                                       : FailoverState::Active,
                             "holding", "carrier '" + *active_ + "' healthy",
                             nowMs, ranked), active_);
    }
    if (challengerId_ != challenger->candidate.adapterId) {
        challengerId_ = challenger->candidate.adapterId;
        challengerSinceMs_ = nowMs;
    }
    if (nowMs - challengerSinceMs_ < policy_.recoverAfterMs)
        return finish(decide(FailoverState::Active, "challenger-recovering",
                             "better candidate '" + challengerId_ +
                                 "' recovering; recovery hold running",
                             nowMs, ranked), active_);
    std::string why;
    if (!electiveSwitchAllowed(nowMs, &why)) {
        FailoverDecision d = decide(FailoverState::Damped, "damped",
                                    "elective switch to '" + challengerId_ +
                                        "' suppressed: " + why,
                                    nowMs, ranked);
        d.damped = true;
        return finish(std::move(d), active_);
    }
    return switchTo(*challenger, false,
                    pinChallenger ? "pin-reclaim" : "switch",
                    std::string(pinChallenger ? "pinned adapter '" : "better route '") +
                        challenger->candidate.adapterId + "' stable; switching");
}

// --- Manager ----------------------------------------------------------------

bool FailoverManager::addGroup(FailoverGroup group, std::string* error) {
    const int u = group.logicalUniverse();
    if (groups_.count(u)) {
        if (error) *error = "universe " + std::to_string(u) + " already has a group";
        return false;
    }
    const auto issues = validateCandidates(u, group.candidates());
    if (hal2::hasErrors(issues)) {
        if (error) *error = issues.front().message;
        return false;
    }
    groups_.emplace(u, std::move(group));
    return true;
}
bool FailoverManager::removeGroup(int logicalUniverse) {
    return groups_.erase(logicalUniverse) > 0;
}
FailoverGroup* FailoverManager::group(int logicalUniverse) {
    const auto it = groups_.find(logicalUniverse);
    return it == groups_.end() ? nullptr : &it->second;
}
std::vector<int> FailoverManager::universes() const {
    std::vector<int> out;
    for (const auto& [u, g] : groups_) { (void)g; out.push_back(u); }
    return out;
}

FailoverManager FailoverManager::fromRouting(const hal2::RoutingMatrix& matrix,
                                             FailoverPolicy policy) {
    std::map<int, std::vector<FailoverCandidate>> byUniverse;
    for (const auto& r : matrix.routes())
        byUniverse[r.logicalUniverse].push_back(
            {r.adapterId, r.address, r.role, r.priority, r.enabled});
    FailoverManager mgr;
    for (auto& [u, candidates] : byUniverse) {
        // Duplicate adapter rows for one universe would fail validation;
        // keep the first (routing validation flags the conflict upstream).
        std::set<std::string> seen;
        std::vector<FailoverCandidate> dedup;
        for (auto& c : candidates)
            if (seen.insert(c.adapterId).second) dedup.push_back(c);
        mgr.addGroup(FailoverGroup(u, std::move(dedup), policy));
    }
    return mgr;
}

std::vector<FailoverDecision> FailoverManager::observeAll(
    const std::map<std::string, CandidateObservation>& observations,
    std::int64_t nowMs) {
    last_.clear();
    for (auto& [u, g] : groups_) {
        (void)u;
        last_.push_back(g.observe(observations, nowMs));
    }
    return last_;
}
std::vector<int> FailoverManager::uncoveredUniverses() const {
    std::vector<int> out;
    for (const auto& d : last_)
        if (!d.activeAdapterId) out.push_back(d.logicalUniverse);
    return out;
}
std::vector<int> FailoverManager::awaitingEnableUniverses() const {
    std::vector<int> out;
    for (const auto& d : last_)
        if (d.activeAdapterId && d.awaitingEnable) out.push_back(d.logicalUniverse);
    return out;
}
std::vector<int> FailoverManager::singlePointOfFailureUniverses() const {
    std::vector<int> out;
    for (const auto& [u, g] : groups_)
        if (!g.hasRedundancy()) out.push_back(u);
    return out;
}
std::vector<FailoverEvent> FailoverManager::allEvents() const {
    std::vector<FailoverEvent> out;
    for (const auto& [u, g] : groups_) {
        (void)u;
        out.insert(out.end(), g.events().begin(), g.events().end());
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const FailoverEvent& a, const FailoverEvent& b) {
                         return a.atMs < b.atMs;
                     });
    return out;
}
std::string FailoverManager::exportText() const {
    std::string out;
    for (const auto& d : last_) {
        out += "U" + std::to_string(d.logicalUniverse) + " " +
               failoverStateName(d.state) + " carrier=" +
               d.activeAdapterId.value_or("-") +
               (d.awaitingEnable ? " awaiting-enable" : "") + " [" + d.code +
               "] " + d.message + "\n";
    }
    return out;
}

}  // namespace lumen::hal4

#include "lumen/curves/mib.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace lumen::curves {
namespace {
std::string fmt(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.4g", v);
    return buf;
}
bool isIntensity(const AttrRef& a) { return a.cls == AttrClass::Intensity; }
}  // namespace

const char* mibBlockReasonName(MibBlockReason r) {
    switch (r) {
        case MibBlockReason::None: return "feasible";
        case MibBlockReason::Disabled: return "disabled";
        case MibBlockReason::AlreadyInPlace: return "already-in-place";
        case MibBlockReason::NeverDark: return "never-dark";
        case MibBlockReason::NotEnoughBlack: return "not-enough-black";
        case MibBlockReason::NoNextAppearance: return "no-next-appearance";
    }
    return "feasible";
}
const char* mibMoveStateName(MibMoveState s) {
    switch (s) {
        case MibMoveState::Pending: return "pending";
        case MibMoveState::Marking: return "marking";
        case MibMoveState::Done: return "done";
        case MibMoveState::Cancelled: return "cancelled";
        case MibMoveState::Released: return "released";
    }
    return "pending";
}

std::vector<std::string> MibConfig::validate() const {
    std::vector<std::string> errs;
    if (!std::isfinite(markDelay) || markDelay < 0) errs.push_back("markDelay must be >= 0");
    if (!std::isfinite(markFade) || markFade < 0) errs.push_back("markFade must be >= 0");
    if (!std::isfinite(minMarkFade) || minMarkFade < 0)
        errs.push_back("minMarkFade must be >= 0");
    if (minMarkFade > markFade && markFade > 0)
        errs.push_back("minMarkFade must be <= markFade");
    if (!(intensityThreshold >= 0 && intensityThreshold < 1))
        errs.push_back("intensityThreshold must be in [0,1)");
    std::string why;
    if (!markCurve.valid(&why)) errs.push_back("markCurve: " + why);
    return errs;
}

std::string MibMove::describe() const {
    std::ostringstream os;
    os << "F" << fixture << " MIB [" << mibBlockReasonName(block) << "]";
    if (targetCueIndex >= 0)
        os << " for cue " << fmt(targetCueNumber) << " (mark in cue index "
           << markCueIndex << ", " << attributes.size() << " attribute(s), delay "
           << fmt(delay) << "s fade " << fmt(fade) << "s"
           << (shortened ? " shortened" : "") << ")";
    if (availableBlackSec) os << " black window " << fmt(*availableBlackSec) << "s";
    if (!explanation.empty()) os << " — " << explanation;
    return os.str();
}
std::vector<const MibMove*> MibPlan::feasibleMoves() const {
    std::vector<const MibMove*> out;
    for (const auto& m : moves) if (m.feasible()) out.push_back(&m);
    return out;
}
std::string MibPlan::describe() const {
    std::ostringstream os;
    os << "MIB plan: " << feasibleMoves().size() << " feasible of " << moves.size()
       << " fixture(s)";
    for (const auto& m : moves) os << "\n  " << m.describe();
    return os.str();
}

std::map<AttrRef, double> MibPlanner::stateAt(const std::vector<MibCue>& cues,
                                              int cueIndex) {
    std::map<AttrRef, double> state;
    if (cueIndex < 0 || cueIndex >= static_cast<int>(cues.size())) return state;
    for (int i = 0; i <= cueIndex; ++i)
        for (const auto& [attr, v] : cues[static_cast<std::size_t>(i)].values)
            state[attr] = v;
    return state;
}
double MibPlanner::intensityOf(const std::map<AttrRef, double>& state, int fixture) {
    for (const auto& [attr, v] : state)
        if (attr.fixture == fixture && isIntensity(attr)) return v;
    return 0.0;
}

MibPlan MibPlanner::plan(const std::vector<MibCue>& cues, int currentCueIndex,
                         const MibConfig& config) {
    MibPlan result;
    const int n = static_cast<int>(cues.size());
    if (n == 0) return result;
    currentCueIndex = std::clamp(currentCueIndex, -1, n - 1);

    // Tracking-resolved state per cue + fixture inventory.
    std::vector<std::map<AttrRef, double>> states(static_cast<std::size_t>(n));
    std::set<int> fixtures;
    for (int i = 0; i < n; ++i) {
        if (i > 0) states[static_cast<std::size_t>(i)] =
                       states[static_cast<std::size_t>(i - 1)];
        for (const auto& [attr, v] : cues[static_cast<std::size_t>(i)].values)
            states[static_cast<std::size_t>(i)][attr] = v;
        for (const auto& [attr, v] : cues[static_cast<std::size_t>(i)].values) {
            (void)v;
            fixtures.insert(attr.fixture);
        }
    }
    auto intensityAt = [&](int fixture, int cueIdx) {
        if (cueIdx < 0) return 0.0;
        return intensityOf(states[static_cast<std::size_t>(cueIdx)], fixture);
    };

    for (int fixture : fixtures) {
        MibMove move;
        move.fixture = fixture;
        move.delay = config.markDelay;
        move.fade = config.markFade;

        // Find first dark period after now, then the next lit appearance.
        bool darkNow = intensityAt(fixture, currentCueIndex) <= config.intensityThreshold;
        int firstDark = darkNow ? currentCueIndex : -2;  // -2 = not seen yet
        int lastDark = darkNow ? currentCueIndex : -2;
        int target = -1;
        int firstLitWhileVisible = -1;  // lit with no preceding dark gap
        for (int i = currentCueIndex + 1; i < n; ++i) {
            bool dark = intensityAt(fixture, i) <= config.intensityThreshold;
            if (dark) {
                if (firstDark == -2) firstDark = i;
                lastDark = i;
            } else if (firstDark != -2) {
                target = i;
                break;
            } else if (firstLitWhileVisible < 0) {
                firstLitWhileVisible = i;
            }
        }
        if (target < 0) {
            if (firstLitWhileVisible >= 0) {
                // Lit continuously: blocked only if attributes actually
                // change while visible; otherwise nothing to prepare.
                auto cur = currentCueIndex >= 0
                               ? states[static_cast<std::size_t>(currentCueIndex)]
                               : std::map<AttrRef, double>{};
                auto next = states[static_cast<std::size_t>(firstLitWhileVisible)];
                bool changes = false;
                for (const auto& [attr, v] : next)
                    if (attr.fixture == fixture && !isIntensity(attr) &&
                        std::abs(v - (cur.count(attr) ? cur.at(attr) : 0.0)) > 1e-9)
                        changes = true;
                move.targetCueIndex = firstLitWhileVisible;
                move.targetCueNumber =
                    cues[static_cast<std::size_t>(firstLitWhileVisible)].number;
                move.block = changes ? MibBlockReason::NeverDark
                                     : MibBlockReason::AlreadyInPlace;
                move.explanation = changes
                    ? "fixture stays lit until cue " + fmt(move.targetCueNumber) +
                          " where its attributes change visibly"
                    : "fixture stays lit with unchanged attributes";
            } else {
                move.block = MibBlockReason::NoNextAppearance;
                move.explanation = "fixture is never lit again";
            }
            result.moves.push_back(std::move(move));
            continue;
        }

        move.fromCueIndex = firstDark;
        move.targetCueIndex = target;
        move.targetCueNumber = cues[static_cast<std::size_t>(target)].number;

        // Attributes that must move: non-intensity, not excluded, differ
        // between the dark state and the target state.
        const auto& darkState = states[static_cast<std::size_t>(std::max(0, lastDark))];
        const auto& targetState = states[static_cast<std::size_t>(target)];
        for (const auto& [attr, targetVal] : targetState) {
            if (attr.fixture != fixture || isIntensity(attr)) continue;
            if (attr.cls == AttrClass::Control) continue;
            if (config.excludedAttributes.count(attr.attribute)) continue;
            double cur = darkState.count(attr) ? darkState.at(attr) : 0.0;
            if (std::abs(targetVal - cur) > 1e-9)
                move.attributes[attr] = {cur, targetVal};
        }
        if (move.attributes.empty()) {
            move.block = MibBlockReason::AlreadyInPlace;
            move.explanation = "attributes already match cue " +
                               fmt(move.targetCueNumber);
            result.moves.push_back(std::move(move));
            continue;
        }
        if (!config.enabled || config.excludedFixtures.count(fixture)) {
            move.block = MibBlockReason::Disabled;
            move.explanation = !config.enabled ? "MIB disabled globally"
                                                : "fixture excluded from MIB";
            result.moves.push_back(std::move(move));
            continue;
        }

        // Choose mark cue: early = first dark, late = last dark; skip
        // cues that opt out of hosting marks.
        int mark = -1;
        if (config.mode == MibMode::Early) {
            for (int i = firstDark; i <= lastDark; ++i)
                if (i < 0 || cues[static_cast<std::size_t>(i)].mibEnabled) { mark = i; break; }
        } else {
            for (int i = lastDark; i >= firstDark; --i)
                if (i < 0 || cues[static_cast<std::size_t>(i)].mibEnabled) { mark = i; break; }
        }
        if (mark == -1 && !(firstDark <= -1 && -1 <= lastDark)) {
            // No host cue found (mark==-1 is also the valid blackout host,
            // handled by the range check above).
            move.block = MibBlockReason::Disabled;
            move.explanation = "every dark cue opts out of MIB";
            result.moves.push_back(std::move(move));
            continue;
        }
        move.markCueIndex = mark;

        // Estimate the black window when the dark stretch is fully
        // follow-timed; manual GO timing leaves it unknown (feasible,
        // operator-paced).
        bool timed = mark >= 0;
        double window = 0.0;
        if (timed) {
            for (int i = mark; i < target; ++i) {
                const auto& cue = cues[static_cast<std::size_t>(i)];
                if (cue.followTime < 0) { timed = false; break; }
                double span = cue.delayIn + cue.fadeIn + cue.followTime;
                if (i == firstDark && i == mark && !darkNow)
                    span = cue.followTime;  // black only after fade-out ends
                window += span;
            }
        }
        if (timed) {
            move.availableBlackSec = window;
            double required = config.markDelay + config.markFade;
            if (window < config.markDelay + config.minMarkFade) {
                move.block = MibBlockReason::NotEnoughBlack;
                move.explanation = "black window " + fmt(window) +
                                   "s < delay+min mark fade " +
                                   fmt(config.markDelay + config.minMarkFade) + "s";
                result.moves.push_back(std::move(move));
                continue;
            }
            if (window < required) {
                if (!config.allowShorten) {
                    move.block = MibBlockReason::NotEnoughBlack;
                    move.explanation = "black window " + fmt(window) +
                                       "s < required " + fmt(required) +
                                       "s and shortening disabled";
                    result.moves.push_back(std::move(move));
                    continue;
                }
                move.fade = window - config.markDelay;
                move.shortened = true;
            }
        }
        move.block = MibBlockReason::None;
        move.explanation = std::string(config.mode == MibMode::Early ? "early" : "late") +
                           " mark during cue index " + std::to_string(mark) +
                           " for cue " + fmt(move.targetCueNumber) +
                           (move.shortened ? " (fade shortened to fit black window)" : "");
        result.moves.push_back(std::move(move));
    }
    return result;
}

std::map<AttrRef, double> MibPlanner::markCueValues(
    const std::vector<MibCue>& cues, int targetCueIndex, const MibConfig& config) {
    std::map<AttrRef, double> out;
    if (targetCueIndex < 0 || targetCueIndex >= static_cast<int>(cues.size()))
        return out;
    MibConfig late = config;
    late.mode = MibMode::Late;
    MibPlan p = plan(cues, targetCueIndex - 1, late);
    for (const auto& move : p.moves)
        if (move.feasible() && move.targetCueIndex == targetCueIndex)
            for (const auto& [attr, fromTo] : move.attributes)
                out[attr] = fromTo.second;
    return out;
}

// ------------------------------------------------------------------- engine
Status MibEngine::schedule(const MibMove& move, double startTime) {
    if (!move.feasible())
        return Status::fail("cannot schedule blocked MIB move (" +
                            std::string(mibBlockReasonName(move.block)) + ")");
    if (move.attributes.empty()) return Status::fail("MIB move has no attributes");
    Active active;
    active.move = move;
    active.startTime = startTime;
    active_[move.fixture] = std::move(active);
    return Status::success();
}
std::vector<int> MibEngine::fixtures() const {
    std::vector<int> out;
    for (const auto& [fixture, active] : active_) { (void)active; out.push_back(fixture); }
    return out;
}
MibMoveState MibEngine::stateOf(int fixture, double now) const {
    auto it = active_.find(fixture);
    if (it == active_.end()) return MibMoveState::Released;
    const Active& a = it->second;
    if (a.cancelled) {
        if (a.fadeBack && now < a.cancelTime + a.fadeBackSec)
            return MibMoveState::Marking;  // fading back still counts as moving
        return MibMoveState::Cancelled;
    }
    if (now < a.startTime + a.move.delay) return MibMoveState::Pending;
    if (now < a.startTime + a.move.delay + a.move.fade) return MibMoveState::Marking;
    return MibMoveState::Done;
}
double MibEngine::progressOf(int fixture, double now) const {
    auto it = active_.find(fixture);
    if (it == active_.end()) return 0.0;
    const Active& a = it->second;
    if (a.move.fade <= 0) return now >= a.startTime + a.move.delay ? 1.0 : 0.0;
    return std::clamp((now - a.startTime - a.move.delay) / a.move.fade, 0.0, 1.0);
}
std::map<AttrRef, double> MibEngine::valuesAt(double now) const {
    std::map<AttrRef, double> out;
    for (const auto& [fixture, a] : active_) {
        (void)fixture;
        if (a.cancelled && a.fadeBack) {
            double p = a.fadeBackSec > 0
                           ? std::clamp((now - a.cancelTime) / a.fadeBackSec, 0.0, 1.0)
                           : 1.0;
            for (const auto& [attr, fromTo] : a.move.attributes) {
                double atCancel = a.cancelFrom.count(attr) ? a.cancelFrom.at(attr)
                                                           : fromTo.first;
                out[attr] = atCancel + (fromTo.first - atCancel) *
                                           config_.markCurve.sample(p);
            }
            continue;
        }
        if (a.cancelled) {  // snapped to target on cancel
            for (const auto& [attr, fromTo] : a.move.attributes) out[attr] = fromTo.second;
            continue;
        }
        double p = progressOf(a.move.fixture, now);
        double shaped = (now < a.startTime + a.move.delay)
                            ? 0.0 : config_.markCurve.sample(p);
        for (const auto& [attr, fromTo] : a.move.attributes)
            out[attr] = fromTo.first + (fromTo.second - fromTo.first) * shaped;
    }
    return out;
}
Status MibEngine::cancel(int fixture, double now, bool fadeBack, double fadeBackSec) {
    auto it = active_.find(fixture);
    if (it == active_.end())
        return Status::fail("no MIB move for fixture " + std::to_string(fixture));
    Active& a = it->second;
    if (a.cancelled) return Status::fail("MIB move already cancelled");
    auto current = valuesAt(now);
    for (const auto& [attr, fromTo] : a.move.attributes)
        a.cancelFrom[attr] = current.count(attr) ? current.at(attr) : fromTo.first;
    a.cancelled = true;
    a.fadeBack = fadeBack;
    a.cancelTime = now;
    a.fadeBackSec = std::max(0.0, fadeBackSec);
    return Status::success();
}
void MibEngine::release(int fixture) { active_.erase(fixture); }
std::string MibEngine::describe(double now) const {
    std::ostringstream os;
    os << "MIB engine: " << active_.size() << " move(s)";
    for (const auto& [fixture, a] : active_)
        os << "\n  F" << fixture << " " << mibMoveStateName(stateOf(fixture, now))
           << " progress " << fmt(progressOf(fixture, now)) << " for cue "
           << fmt(a.move.targetCueNumber);
    return os.str();
}

}  // namespace lumen::curves

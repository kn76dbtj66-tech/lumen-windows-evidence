#pragma once
// Horizon forecast planning: director5 picked the best legal look for
// *this* tick; director6 plans the next several looks as a sequence.
// Given predicted future situations (setlist / section forecast, each
// with the intent director4/5 would grant and a probability), it runs
// an exact dynamic program (Viterbi) over director5's candidate sets,
// maximising discounted expected candidate score minus transition
// distance, sustained-intensity fatigue and same-look repetition
// penalties, under a hard strobe-seconds budget for the horizon.
// Advisory only: a plan grants nothing; each future tick still goes
// through the full pipeline and safety envelope when it arrives.
#include "lumen/director6/robust.hpp"

namespace lumen::director6 {

struct ForecastStep {
    d3::Situation19 kind = d3::Situation19::Unknown;
    d2::Intent granted;        // what director5 would grant then
    double probability = 1;    // forecast confidence [0,1]
    double holdSec = 8;        // expected hold (0,3600]
    double energy = -1;        // musical energy [0,1] or -1 unknown
    bool valid(std::string* err = nullptr) const;
};

struct ForecastConfig {
    std::size_t maxSteps = 16;        // horizon cap [1,64]
    double transitionWeight = 0.35;   // cost per unit intent distance
    double fatigueWeight = 0.25;      // cost of sustained intensity^2
    double repetitionWeight = 0.3;    // cost of repeating the last look
    double discount = 0.92;           // per-step discount [0,1]
    double strobeBudgetSec = 20;      // hard horizon budget; <0 = none
    bool valid(std::string* err = nullptr) const;
};

struct PlanStep {
    d3::Situation19 kind = d3::Situation19::Unknown;
    d5::VariantKind chosenKind = d5::VariantKind::AsGranted;
    d2::Intent intent;
    double candidateScore = 0;  // director5 score of the chosen variant
    std::vector<std::string> codes;
};

struct HorizonPlan {
    std::vector<PlanStep> steps;
    double totalScore = 0;    // DP objective of the chosen sequence
    double greedyScore = 0;   // same objective, per-tick greedy choices
    double strobeSec = 0;     // worst-case strobe seconds in the plan
    double peakIntensity = 0;
    bool feasible = true;     // strobe budget respected
    bool complete = true;     // no step skipped / horizon not truncated
    std::vector<std::string> codes;
};

// Plan the horizon. `current` (last granted virtual look, if any)
// prices the first transition. Invalid steps are reported in codes
// and skipped, never repaired; steps past maxSteps are truncated with
// a code. If the optimal sequence busts the strobe budget the planner
// replans with strobing variants forbidden; if even that cannot fit
// (e.g. an Emergency step that somehow strobes) feasible=false and the
// least-bad plan is still returned, labelled. Deterministic: ties
// break toward the less invasive variant. Every planned intent is a
// director5 candidate, hence tighten-only vs its step's granted look.
HorizonPlan planHorizon(const std::vector<ForecastStep>& steps,
                        const ForecastConfig& cfg = {},
                        const d5::CandidateConfig& candCfg = {},
                        const d5::ScoreWeights& weights = {},
                        const d2::TasteProfile& taste = {},
                        const d2::Intent* current = nullptr);

// Human-readable plan (AI hook: explain), one line per step.
std::string explainPlan(const HorizonPlan& plan);

} // namespace lumen::director6

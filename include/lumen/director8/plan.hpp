#pragma once
// Show-plan adherence for the Director: the LD's running order as
// data the guard can check against. paper2 owns the printed cue
// sheet; this is the live seam — each planned cue names the expected
// situation and any caps the plan imposes (a speech cue that forbids
// strobe, a verse capped for a projection moment). When the show
// deviates from the plan (a Drop where a Verse was planned), the
// guard tightens modestly and labels it: the plan is evidence the
// moment was supposed to be calmer, never a reason to brighten.
// Emergency is never plannable — it is an operator fact, and a plan
// that schedules one is rejected, not obeyed.
#include "lumen/director8/access.hpp"
#include <optional>

namespace lumen::director8 {

struct PlanCue {
    std::string id;                    // [A-Za-z0-9_-]{1,64}, unique
    std::int64_t atMs = 0;             // show-clock start, >= 0
    d3::Situation19 expected = d3::Situation19::Unknown;
    double intensityCap = 1.0;         // [0,1]
    double strobeCapHz = -1.0;         // -1 = no plan strobe cap
    bool forbidStrobe = false;
    bool valid(std::string* err = nullptr) const;
    bool operator==(const PlanCue&) const = default;
};

struct PlanConfig {
    std::size_t maxCues = 512;
    double deviationFactor = 0.85;     // tighten when off-plan
    double speechFactorFloor = 0.7;    // deviation factor floor, speech
    std::int64_t longGapMs = 30LL * 60 * 1000;  // warning threshold
    bool valid(std::string* err = nullptr) const;
};

// Structural validation: sorted by atMs (non-decreasing), unique ids,
// no planned Emergency, caps in range, size bound. Returns stable
// error codes; empty = the plan may be loaded.
std::vector<std::string> validatePlan(const std::vector<PlanCue>& cues,
                                      const PlanConfig& cfg = {});
// Advisory warnings on a structurally valid plan: a strobe allowance
// on a calm cue, a bright cap on a speech cue, a long unplanned gap,
// three high-energy cues back to back with no calm cue between.
std::vector<std::string> planWarnings(const std::vector<PlanCue>& cues,
                                      const PlanConfig& cfg = {});

struct PlanVerdict {
    bool hasPlan = false;
    int currentIndex = -1;   // last cue with atMs <= nowMs, -1 = before
    int nextIndex = -1;     // first cue after nowMs, -1 = none
    std::int64_t msToNext = -1;
    bool hasCurrent = false;
    PlanCue current;         // valid only when hasCurrent
    bool deviation = false;  // actual kind != expected (see rules)
    std::vector<std::string> codes;
};

class ShowPlan {
public:
    explicit ShowPlan(PlanConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : PlanConfig{}) {}
    const PlanConfig& config() const { return cfg_; }
    // Replaces the plan only when fully valid; on failure the old
    // plan stays loaded and the error codes say why.
    bool setCues(std::vector<PlanCue> cues,
                 std::vector<std::string>* errors = nullptr);
    void clear() { cues_.clear(); }
    bool empty() const { return cues_.empty(); }
    const std::vector<PlanCue>& cues() const { return cues_; }
    // Deviation rules: Emergency and house actuals never deviate
    // (operator/egress facts outrank the plan); a house expectation
    // met by a performance actual *is* a deviation; Solo counts as
    // Chorus and Applause as Outro (director3 fold), so a plan
    // written before those kinds existed still matches.
    PlanVerdict verdict(std::int64_t nowMs, d3::Situation19 actual) const;
    std::string serialize() const;
    static std::optional<ShowPlan> parse(const std::string& text,
                                         PlanConfig cfg = {},
                                         std::string* err = nullptr);
private:
    PlanConfig cfg_;
    std::vector<PlanCue> cues_;
};

struct GuardedPlan {
    d2::Intent intent;
    std::vector<std::string> codes;
    double appliedFactor = 1.0;  // deviation factor actually used
};

// Bind the current cue's caps and the deviation factor. Emergency:
// exact passthrough. House: never dimmed, plan strobe rules still
// bind. Explicit cue caps beat the speech floor; the deviation
// factor alone does not.
GuardedPlan applyPlan(const d2::Intent& granted, d3::Situation19 kind,
                      const PlanVerdict& verdict,
                      const PlanConfig& cfg = {});

} // namespace lumen::director8

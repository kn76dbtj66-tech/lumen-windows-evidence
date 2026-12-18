#pragma once
// LUMEN media6 — media automation depth: weekly daypart scheduling
// (overnight windows, priorities, date validity, next-transition and
// conflict analysis), an interrupt/emergency message stack, and
// threshold trigger rules with hysteresis/debounce/cooldown mapping
// caller-supplied sensor/control values to named actions. Deterministic
// state models only: nothing here plays content, opens a network/device
// or drives any output; applying an action is the caller's guarded job.
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media6 {

// Weekday convention: 0=Monday .. 6=Sunday; mask bit d = that weekday.
struct DaypartRule {
    std::string id, name, contentRef;  // playlist/preset/asset reference
    int weekdayMask = 0x7F;
    int startMinute = 0;   // 0..1439, local wall-clock
    int endMinute = 0;     // <= start = overnight (== start = full 24h)
    int priority = 0;      // higher wins
    bool enabled = true;
    std::optional<std::int64_t> validFromDay, validToDay;  // epoch days, incl.
    bool operator==(const DaypartRule&) const = default;
    [[nodiscard]] bool overnight() const { return endMinute < startMinute; }
    [[nodiscard]] bool fullDay() const { return endMinute == startMinute; }
    [[nodiscard]] int durationMinutes() const;
    [[nodiscard]] std::vector<std::string> validate() const;
    // Does the window cover (weekday, minute)? Overnight tails belong to
    // the weekday the window started on.
    [[nodiscard]] bool covers(int weekdayMon0, int minuteOfDay) const;
    // Minutes since this window started at that instant, -1 if not covered
    // (used as tie-break: most recently started wins at equal priority).
    [[nodiscard]] int minutesSinceStart(int weekdayMon0, int minuteOfDay) const;
};

struct ActiveRule {
    DaypartRule rule;
    int minutesSinceStart = 0;
    int minutesRemaining = 0;
};
std::optional<ActiveRule> activeRuleAt(const std::vector<DaypartRule>& rules,
                                       std::int64_t epochDay, int weekdayMon0,
                                       int minuteOfDay);
struct Transition {
    int inMinutes = -1;          // -1 = none within the search horizon
    std::string fromId, toId;    // "" = nothing scheduled
};
// Minute-step search up to horizonDays (default 8) for the next change of
// the winning rule id.
Transition nextTransition(const std::vector<DaypartRule>& rules,
                          std::int64_t epochDay, int weekdayMon0, int minuteOfDay,
                          int horizonDays = 8);
struct ScheduleConflict {
    std::string ruleA, ruleB;
    int weekday = 0, overlapMinutes = 0;
};
// Same-priority overlaps with different content (winner would be a
// tie-break, usually a authoring mistake). Sampled per minute of week.
std::vector<ScheduleConflict> scheduleConflicts(const std::vector<DaypartRule>& rules);
// "rule id|name|content|mask|start|end|priority|enabled|from|to" per line
// ('-' = unset day). Names/content must not contain '|' or newlines.
std::string serializeRules(const std::vector<DaypartRule>& rules);
std::optional<std::vector<DaypartRule>> parseRules(const std::string& text);

// ---- interrupt stack -------------------------------------------------------------
struct Interrupt {
    std::string id, message, contentRef;
    int priority = 100;              // higher wins; emergency >> normal
    double postedAtSec = 0;
    double expiresAtSec = -1;        // <0 = until acknowledged/cleared
    bool acknowledged = false;
};
class InterruptStack {
public:
    bool post(Interrupt i);          // false: empty id / duplicate id
    bool acknowledge(const std::string& id);
    bool clear(const std::string& id);
    void clearAll();
    // Highest-priority live (unexpired, unacknowledged) interrupt.
    [[nodiscard]] std::optional<Interrupt> active(double nowSec) const;
    [[nodiscard]] std::size_t size() const { return items_.size(); }
    std::size_t prune(double nowSec);  // drop expired; returns count
private:
    std::vector<Interrupt> items_;
};

// ---- trigger rules -----------------------------------------------------------------
enum class TriggerCmp { Above, Below, InsideBand, OutsideBand };
std::string toString(TriggerCmp c);
std::optional<TriggerCmp> triggerCmpFromString(const std::string& s);

struct TriggerRule {
    std::string id, source;      // e.g. "audio.rms", "sensor.lux", "osc:/go"
    TriggerCmp cmp = TriggerCmp::Above;
    double threshold = 0;        // Above/Below level; band low for Inside/Outside
    double thresholdHigh = 0;    // band high
    double hysteresis = 0;       // re-arm distance past the threshold
    double debounceSec = 0;      // condition must hold this long to fire
    double cooldownSec = 0;      // minimum gap between firings
    std::string action;          // named intent, e.g. "preset:chorus"
    bool enabled = true;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] bool conditionMet(double value) const;
    [[nodiscard]] bool rearmed(double value) const;  // safely back past hysteresis
};

struct FiredTrigger { std::string ruleId, action; double atSec = 0, value = 0; };
// Edge-triggered engine: fires once per excursion (after debounce), then
// needs a hysteresis re-arm plus cooldown before firing again.
class TriggerEngine {
public:
    bool addRule(TriggerRule r);   // false: duplicate id / invalid
    bool removeRule(const std::string& id);
    [[nodiscard]] std::size_t ruleCount() const { return rules_.size(); }
    std::vector<FiredTrigger> update(const std::string& source, double value,
                                     double nowSec);
    [[nodiscard]] const std::vector<FiredTrigger>& history() const { return history_; }
    void reset();
private:
    struct State {
        bool armed = true;
        double sinceSec = -1;      // condition first true (debounce)
        double lastFiredSec = -1e18;
    };
    std::vector<TriggerRule> rules_;
    std::vector<State> states_;
    std::vector<FiredTrigger> history_;
};

// Suggest-only: threshold at a percentile of observed samples (pure).
struct ThresholdSuggestion {
    double threshold = 0, hysteresis = 0, confidence = 0;
    std::string rationale;
};
ThresholdSuggestion suggestThreshold(const std::vector<double>& samples,
                                     double percentile01 = 0.9);

} // namespace lumen::media6

#pragma once
// LUMEN show-control automation: rules mapping triggers to actions.
// Triggers: timecode cue, audio beat / section, wall-clock schedule, and
// external OSC / MIDI messages (parsed virtual values only — no sockets,
// no MIDI hardware). Pure C++20, no deps.
#include "lumen/show/macros.hpp"    // Command
#include "lumen/show/timecode.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace lumen::show {

struct TimecodeTrigger { Timecode at; bool rearmOnLoop = true; };
struct BeatTrigger { int everyNBeats = 1; int beatOffset = 0; double minBpm = 0, maxBpm = 0; };  // 0 = any
struct SectionTrigger { std::string section; };                       // e.g. "chorus"
struct ScheduleTrigger {
    int minutesOfDay = 0;          // 0..1439 local
    std::uint8_t weekdayMask = 0x7F;  // bit0=Mon .. bit6=Sun
};
struct OscTrigger { std::string addressPattern; };   // '*' wildcard segments
struct MidiTrigger {
    int channel = 0;               // 0 = any, else 1..16
    enum class Kind { NoteOn, NoteOff, ControlChange } kind = Kind::NoteOn;
    int number = -1;               // note/CC number, -1 = any
    int minValue = 0, maxValue = 127;
};
using Trigger = std::variant<TimecodeTrigger, BeatTrigger, SectionTrigger,
                             ScheduleTrigger, OscTrigger, MidiTrigger>;

struct AutomationRule {
    std::string id;
    std::string name;
    Trigger trigger;
    Command action;
    bool enabled = true;
    double cooldownSec = 0.0;      // min gap between firings
    int priority = 0;              // higher fires first within one event
};

struct FiredAction {
    std::string ruleId;
    Command action;
    std::string cause;             // human-readable trigger description
};

struct MidiEvent {                 // minimal parsed form (see protocols.hpp)
    MidiTrigger::Kind kind = MidiTrigger::Kind::NoteOn;
    int channel = 1, number = 0, value = 0;
};

[[nodiscard]] bool oscAddressMatches(const std::string& pattern, const std::string& address);

class AutomationEngine {
public:
    bool addRule(AutomationRule rule);          // false on empty/duplicate id
    bool removeRule(const std::string& id);
    bool setEnabled(const std::string& id, bool on);
    [[nodiscard]] std::size_t ruleCount() const { return rules_.size(); }
    [[nodiscard]] std::uint64_t fireCount(const std::string& id) const;

    // Monotonic engine clock for cooldowns (caller feeds dt).
    void advance(double dtSec) { nowSec_ += dtSec; }
    [[nodiscard]] double now() const { return nowSec_; }

    // Each feed returns actions fired by that event, priority-ordered.
    std::vector<FiredAction> feedTimecode(const Timecode& tc);
    std::vector<FiredAction> feedBeat(std::int64_t beatIndex, double bpm);
    std::vector<FiredAction> feedSection(const std::string& section);
    // weekday: 0=Mon..6=Sun. Fires once when the scheduled minute is entered.
    std::vector<FiredAction> feedSchedule(int weekday, int minutesOfDay);
    std::vector<FiredAction> feedOsc(const std::string& address);
    std::vector<FiredAction> feedMidi(const MidiEvent& ev);
private:
    struct RuleState {
        AutomationRule rule;
        double lastFiredSec = -1e18;
        std::uint64_t fires = 0;
        bool tcArmed = true;
        int lastScheduleDayKey = -1;   // weekday*1440+minute last fired
    };
    std::vector<FiredAction> collect(std::vector<RuleState*>& hits, const std::string& cause);
    std::vector<RuleState> rules_;
    double nowSec_ = 0.0;
    std::optional<Timecode> prevTc_;
    std::string prevSection_;
};

}  // namespace lumen::show

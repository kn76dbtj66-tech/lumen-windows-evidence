#pragma once
// Neighbourhood curfew / light-spill clock: many outdoor and
// residential venues carry a licence condition — after a set hour
// the spill, the strobe and the audience wash must come down, and
// a good operator ramps toward it instead of slamming it at the
// deadline. CurfewGuard is parametric house policy over a
// caller-supplied minute-of-day (no clock is read here, and this
// is not a licensing compliance system): before the ramp window
// nothing changes; inside it intensity/audience/movement caps and
// the strobe cap interpolate toward their after-curfew values;
// after curfew (for a bounded after-window, so 03:00 is not
// confused with the next evening) the floor values bind. Unknown
// time is labelled and tightens nothing — inventing a time would
// be worse than admitting none was supplied.
#include "lumen/director10/thermal.hpp"
#include <optional>

namespace lumen::director10 {

enum class CurfewPhase { UnknownTime, BeforeRamp, Ramping, AfterCurfew };
const char* toString(CurfewPhase p);  // stable snake_case id
std::optional<CurfewPhase> parseCurfewPhase(const std::string& id);

// "23:30" -> 1410. Strict HH:MM, 00:00..23:59; anything else nullopt.
std::optional<int> parseClockMinute(const std::string& text);
// 1410 -> "23:30"; out-of-range input wraps into the day.
std::string formatClockMinute(int minuteOfDay);

struct CurfewConfig {
    int curfewMinute = 23 * 60;   // minute of day the floor binds
    int rampMinutes = 30;         // ramp window before curfew
    int afterWindowMinutes = 360; // after-curfew window (wrap-safe)
    double floorFactor = 0.35;    // intensity factor after curfew
    double speechFactorFloor = 0.70;
    double audienceCapAfter = 0.05;
    double movementCapAfter = 0.25;   // speed and amplitude
    double strobeCapAfterHz = 0.0;
    double strobeCapRampStartHz = 4.0;  // strobe cap at ramp start
    bool valid(std::string* err = nullptr) const;
};

struct CurfewVerdict {
    CurfewPhase phase = CurfewPhase::UnknownTime;
    int minutesToCurfew = -1;   // -1 unknown; 0 at/after curfew
    int minutesSinceCurfew = -1;
    double factor = 1.0;        // intensity factor in force
    double audienceCap = 1.0;
    double movementCap = 1.0;
    double strobeCapHz = -1.0;  // -1 = no curfew strobe cap
};

// Pure clock arithmetic: phase + caps for one minute-of-day
// (-1 or out of [0,1440) = unknown). Midnight wrap is handled:
// a 00:30 curfew ramps from 23:30 the previous evening.
CurfewVerdict curfewVerdict(int minuteOfDay, const CurfewConfig& cfg = {});

struct GuardedCurfew {
    d2::Intent intent;
    CurfewVerdict verdict;
    std::vector<std::string> codes;
};

// Emergency: exact passthrough. House: never dimmed, strobe cap
// still binds. Blackout: held exactly (strobe cap still binds).
// Speech keeps its higher intensity floor.
GuardedCurfew applyCurfew(const d2::Intent& granted, d3::Situation19 kind,
                          int minuteOfDay, const CurfewConfig& cfg = {});

} // namespace lumen::director10

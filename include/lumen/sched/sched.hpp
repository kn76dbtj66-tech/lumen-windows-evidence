// LUMEN S26.03 show scheduler depth (Vega). Standalone C++20 stdlib only.
// Virtual-clock model: instants are int64 minutes since day 0 (a Monday)
// 00:00. No wall clock, timezone, DST, network or output of any kind:
// firing returns *intents* for a caller to validate/apply. TX/RDM/laser
// intents are refused at add/decode time (demo guard, BLOCKED).
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::sched {

inline constexpr int kMinutesPerDay = 1440;
inline constexpr std::uint8_t kAllDays = 0x7F;  // bit0=Mon .. bit6=Sun

enum class Recurrence { Once, Daily, Weekly, EveryNDays };
enum class MissedPolicy { Skip, FireLate };
// Intents only. The last three exist so they can be *refused* explicitly.
enum class ActionKind {
  CueGo, CueListStart, PresetRecall, PlaylistStart, MacroRun,
  GrandMaster, Blackout, Notify,
  DmxTx, Rdm, Laser  // BLOCKED: always refused
};
bool isBlocked(ActionKind k);
const char* toString(Recurrence r);
const char* toString(MissedPolicy p);
const char* toString(ActionKind k);
bool parseRecurrence(const std::string& s, Recurrence& out);
bool parseMissedPolicy(const std::string& s, MissedPolicy& out);
bool parseActionKind(const std::string& s, ActionKind& out);

struct Action {
  ActionKind kind = ActionKind::CueGo;
  std::string target;   // cue/list/preset/playlist/macro id (may be empty
                        // for Blackout/Notify/GrandMaster)
  int param = 0;        // e.g. GrandMaster level 0..100, else free 0..100000
};

struct Event {
  std::string id;
  std::string name;
  bool enabled = true;
  int minuteOfDay = 19 * 60;          // 0..1439
  std::uint8_t weekdayMask = kAllDays;
  Recurrence recurrence = Recurrence::Daily;
  std::int64_t startDay = 0;          // first eligible day (Once: the day)
  std::int64_t endDay = -1;           // -1 = no end; else inclusive
  int intervalDays = 1;               // EveryNDays only, >=1
  int durationMin = 30;               // occupancy window for conflicts
  int priority = 50;                  // 0..100, higher fires first on ties
  MissedPolicy missed = MissedPolicy::Skip;
  int graceMin = 15;                  // Skip: fire if lateness <= grace
  Action action;
  // Runtime state (not part of identity; persisted in encode).
  std::int64_t lastFired = -1;        // scheduled instant last fired
  std::int64_t lastSkipped = -1;
  int fireCount = 0;
  int skipCount = 0;
};

struct Occurrence {
  std::string eventId;
  std::int64_t instant = 0;           // scheduled minute
  int priority = 0;
};
struct DueAction {
  std::string eventId;
  std::string name;
  std::int64_t scheduled = 0;
  std::int64_t firedAt = 0;           // clock instant after the advance
  bool late = false;
  std::int64_t latenessMin = 0;
  Action action;                      // intent only, never executed here
};
struct Conflict {
  std::string aId, bId;
  std::int64_t overlapStart = 0, overlapEnd = 0;  // [start,end)
  std::int64_t minutes() const { return overlapEnd - overlapStart; }
};

std::int64_t dayOf(std::int64_t instant);
int minuteOfDayOf(std::int64_t instant);
int weekdayOfDay(std::int64_t day);   // 0=Mon..6=Sun, valid for day<0 too
std::string formatInstant(std::int64_t instant);  // "Mon d3 19:30"

class Scheduler {
 public:
  // Validation + blocked-intent refusal. On failure returns false, sets
  // lastError(), and (for blocked kinds) bumps refusedCount().
  bool addEvent(const Event& e);
  bool removeEvent(const std::string& id);
  bool setEnabled(const std::string& id, bool on);
  const Event* find(const std::string& id) const;
  const std::vector<Event>& events() const { return events_; }
  std::size_t eventCount() const { return events_.size(); }
  std::size_t enabledCount() const;
  void clear();
  const std::string& lastError() const { return lastError_; }
  int refusedCount() const { return refused_; }
  int firedTotal() const { return firedTotal_; }
  int skippedTotal() const { return skippedTotal_; }

  bool matchesDay(const Event& e, std::int64_t day) const;
  // Next scheduled instant >= from (inclusive) or > from. Disabled events
  // still compute (preview), unless onlyEnabled. Horizon ~10 years.
  std::optional<std::int64_t> nextFire(const std::string& id,
                                       std::int64_t from,
                                       bool inclusive = true) const;
  std::vector<Occurrence> nextFires(std::int64_t from, std::size_t maxCount,
                                    bool onlyEnabled = true) const;
  // Occurrences in [from, to] without mutating anything.
  std::vector<Occurrence> preview(std::int64_t from, std::int64_t to,
                                  bool onlyEnabled = true) const;
  // Pairwise occupancy overlaps among enabled events over a horizon.
  std::vector<Conflict> conflicts(std::int64_t from, int horizonDays) const;

  // Virtual clock.
  std::int64_t now() const { return now_; }
  void setClock(std::int64_t instant);  // reposition (demo/reset; no firing)
  // Advance to target (>= now). Occurrences in [now, target] not already
  // fired/skipped are due; lateness = target - scheduled. FireLate always
  // fires (marked late); Skip fires only within graceMin, else records a
  // skip. Once events auto-disable after firing or being skipped.
  // Returns due intents sorted by scheduled, then priority desc, then id.
  std::vector<DueAction> advanceTo(std::int64_t target);
  std::vector<DueAction> advanceBy(std::int64_t deltaMin);

  std::string summary() const;
  // Text encode with FNV-1a checksum line; decode is all-or-nothing and
  // refuses blocked intents / bad checksum / duplicates.
  std::string encode() const;
  bool decode(const std::string& text);
  static std::uint32_t checksum(const std::string& body);

  void seedDemo();  // labelled synthetic week; includes a refused TX try

 private:
  bool validate(const Event& e, std::string& err) const;
  std::optional<std::int64_t> nextFireEvent(const Event& e,
                                            std::int64_t from,
                                            bool inclusive) const;
  std::vector<Event> events_;
  std::int64_t now_ = 0;
  int refused_ = 0, firedTotal_ = 0, skippedTotal_ = 0;
  std::string lastError_;
};

}  // namespace lumen::sched

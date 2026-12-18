// LUMEN S26.03 scheduler implementation (Vega). See sched.hpp.
#include "lumen/sched/sched.hpp"

#include <algorithm>
#include <cstdio>
#include <sstream>

namespace lumen::sched {
namespace {
constexpr std::int64_t kHorizonDays = 3660;
const char* kWeekday[] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};

std::string esc(const std::string& s) {
  std::string out;
  for (unsigned char c : s) {
    const bool safe = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                      (c >= '0' && c <= '9') || c == '-' || c == '_' ||
                      c == '.';
    if (safe) out += static_cast<char>(c);
    else { char b[4]; std::snprintf(b, sizeof b, "%%%02X", c); out += b; }
  }
  return out.empty() ? std::string("-") : out;
}
bool unesc(const std::string& s, std::string& out) {
  out.clear();
  if (s == "-") return true;
  for (std::size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '%') {
      if (i + 2 >= s.size()) return false;
      auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return -1;
      };
      const int hi = hex(s[i + 1]), lo = hex(s[i + 2]);
      if (hi < 0 || lo < 0) return false;
      out += static_cast<char>(hi * 16 + lo);
      i += 2;
    } else out += s[i];
  }
  return true;
}
std::vector<std::string> split(const std::string& s, char sep) {
  std::vector<std::string> v; std::string cur;
  for (char c : s) { if (c == sep) { v.push_back(cur); cur.clear(); }
                     else cur += c; }
  v.push_back(cur); return v;
}
bool toI64(const std::string& s, std::int64_t& v) {
  try { std::size_t n = 0; v = std::stoll(s, &n); return n == s.size(); }
  catch (...) { return false; }
}
}  // namespace

bool isBlocked(ActionKind k) {
  return k == ActionKind::DmxTx || k == ActionKind::Rdm ||
         k == ActionKind::Laser;
}
const char* toString(Recurrence r) {
  switch (r) { case Recurrence::Once: return "once";
    case Recurrence::Daily: return "daily";
    case Recurrence::Weekly: return "weekly";
    case Recurrence::EveryNDays: return "every_n_days"; }
  return "?";
}
const char* toString(MissedPolicy p) {
  return p == MissedPolicy::Skip ? "skip" : "fire_late";
}
const char* toString(ActionKind k) {
  switch (k) {
    case ActionKind::CueGo: return "cue_go";
    case ActionKind::CueListStart: return "cuelist_start";
    case ActionKind::PresetRecall: return "preset_recall";
    case ActionKind::PlaylistStart: return "playlist_start";
    case ActionKind::MacroRun: return "macro_run";
    case ActionKind::GrandMaster: return "grand_master";
    case ActionKind::Blackout: return "blackout";
    case ActionKind::Notify: return "notify";
    case ActionKind::DmxTx: return "dmx_tx";
    case ActionKind::Rdm: return "rdm";
    case ActionKind::Laser: return "laser";
  }
  return "?";
}
bool parseRecurrence(const std::string& s, Recurrence& out) {
  for (auto r : {Recurrence::Once, Recurrence::Daily, Recurrence::Weekly,
                 Recurrence::EveryNDays})
    if (s == toString(r)) { out = r; return true; }
  return false;
}
bool parseMissedPolicy(const std::string& s, MissedPolicy& out) {
  if (s == "skip") { out = MissedPolicy::Skip; return true; }
  if (s == "fire_late") { out = MissedPolicy::FireLate; return true; }
  return false;
}
bool parseActionKind(const std::string& s, ActionKind& out) {
  for (int i = 0; i <= static_cast<int>(ActionKind::Laser); ++i) {
    auto k = static_cast<ActionKind>(i);
    if (s == toString(k)) { out = k; return true; }
  }
  return false;
}

std::int64_t dayOf(std::int64_t instant) {
  std::int64_t d = instant / kMinutesPerDay;
  if (instant < 0 && instant % kMinutesPerDay != 0) --d;
  return d;
}
int minuteOfDayOf(std::int64_t instant) {
  return static_cast<int>(instant - dayOf(instant) * kMinutesPerDay);
}
int weekdayOfDay(std::int64_t day) {
  std::int64_t w = day % 7; if (w < 0) w += 7;
  return static_cast<int>(w);
}
std::string formatInstant(std::int64_t instant) {
  char b[64];
  const int m = minuteOfDayOf(instant);
  std::snprintf(b, sizeof b, "%s d%lld %02d:%02d",
                kWeekday[weekdayOfDay(dayOf(instant))],
                static_cast<long long>(dayOf(instant)), m / 60, m % 60);
  return b;
}

// ------------------------------------------------------------------ events
bool Scheduler::validate(const Event& e, std::string& err) const {
  if (e.id.empty()) { err = "empty id"; return false; }
  if (e.minuteOfDay < 0 || e.minuteOfDay >= kMinutesPerDay) {
    err = "minuteOfDay out of range"; return false; }
  if (e.weekdayMask == 0 || (e.weekdayMask & ~kAllDays)) {
    err = "weekdayMask invalid"; return false; }
  if (e.endDay >= 0 && e.endDay < e.startDay) {
    err = "endDay before startDay"; return false; }
  if (e.recurrence == Recurrence::EveryNDays && e.intervalDays < 1) {
    err = "intervalDays < 1"; return false; }
  if (e.durationMin < 1 || e.durationMin > kMinutesPerDay) {
    err = "durationMin out of range"; return false; }
  if (e.priority < 0 || e.priority > 100) {
    err = "priority out of range"; return false; }
  if (e.graceMin < 0 || e.graceMin > kMinutesPerDay) {
    err = "graceMin out of range"; return false; }
  const bool needsTarget = e.action.kind != ActionKind::Blackout &&
                           e.action.kind != ActionKind::Notify &&
                           e.action.kind != ActionKind::GrandMaster;
  if (needsTarget && e.action.target.empty()) {
    err = "action target required"; return false; }
  if (e.action.kind == ActionKind::GrandMaster &&
      (e.action.param < 0 || e.action.param > 100)) {
    err = "grand master level 0..100"; return false; }
  if (e.action.param < 0 || e.action.param > 100000) {
    err = "action param out of range"; return false; }
  return true;
}
bool Scheduler::addEvent(const Event& e) {
  if (isBlocked(e.action.kind)) {
    ++refused_;
    lastError_ = std::string("refused blocked intent: ") +
                 toString(e.action.kind) + " (TX/RDM/laser BLOCKED, demo)";
    return false;
  }
  std::string err;
  if (!validate(e, err)) { lastError_ = err; return false; }
  if (find(e.id)) { lastError_ = "duplicate id: " + e.id; return false; }
  events_.push_back(e);
  lastError_.clear();
  return true;
}
bool Scheduler::removeEvent(const std::string& id) {
  auto it = std::remove_if(events_.begin(), events_.end(),
                           [&](const Event& e) { return e.id == id; });
  if (it == events_.end()) { lastError_ = "unknown id: " + id; return false; }
  events_.erase(it, events_.end());
  return true;
}
bool Scheduler::setEnabled(const std::string& id, bool on) {
  for (auto& e : events_) if (e.id == id) { e.enabled = on; return true; }
  lastError_ = "unknown id: " + id; return false;
}
const Event* Scheduler::find(const std::string& id) const {
  for (const auto& e : events_) if (e.id == id) return &e;
  return nullptr;
}
std::size_t Scheduler::enabledCount() const {
  std::size_t n = 0;
  for (const auto& e : events_) if (e.enabled) ++n;
  return n;
}
void Scheduler::clear() {
  events_.clear(); now_ = 0;
  refused_ = firedTotal_ = skippedTotal_ = 0; lastError_.clear();
}

// --------------------------------------------------------------- next fire
bool Scheduler::matchesDay(const Event& e, std::int64_t day) const {
  if (day < e.startDay) return false;
  if (e.endDay >= 0 && day > e.endDay) return false;
  switch (e.recurrence) {
    case Recurrence::Once: return day == e.startDay;
    case Recurrence::Daily: return true;
    case Recurrence::Weekly:
      return (e.weekdayMask >> weekdayOfDay(day)) & 1;
    case Recurrence::EveryNDays:
      return (day - e.startDay) % e.intervalDays == 0 &&
             ((e.weekdayMask >> weekdayOfDay(day)) & 1);
  }
  return false;
}
std::optional<std::int64_t> Scheduler::nextFireEvent(
    const Event& e, std::int64_t from, bool inclusive) const {
  const std::int64_t firstDay = std::max(dayOf(from), e.startDay);
  for (std::int64_t d = firstDay; d <= firstDay + kHorizonDays; ++d) {
    if (e.endDay >= 0 && d > e.endDay) break;
    if (!matchesDay(e, d)) continue;
    const std::int64_t t = d * kMinutesPerDay + e.minuteOfDay;
    if (inclusive ? t >= from : t > from) return t;
  }
  return std::nullopt;
}
std::optional<std::int64_t> Scheduler::nextFire(const std::string& id,
                                                std::int64_t from,
                                                bool inclusive) const {
  const Event* e = find(id);
  if (!e) return std::nullopt;
  return nextFireEvent(*e, from, inclusive);
}
static bool occLess(const Occurrence& a, const Occurrence& b) {
  if (a.instant != b.instant) return a.instant < b.instant;
  if (a.priority != b.priority) return a.priority > b.priority;
  return a.eventId < b.eventId;
}
std::vector<Occurrence> Scheduler::nextFires(std::int64_t from,
                                             std::size_t maxCount,
                                             bool onlyEnabled) const {
  std::vector<Occurrence> out;
  for (const auto& e : events_) {
    if (onlyEnabled && !e.enabled) continue;
    if (auto t = nextFireEvent(e, from, true))
      out.push_back({e.id, *t, e.priority});
  }
  std::sort(out.begin(), out.end(), occLess);
  if (out.size() > maxCount) out.resize(maxCount);
  return out;
}
std::vector<Occurrence> Scheduler::preview(std::int64_t from, std::int64_t to,
                                           bool onlyEnabled) const {
  std::vector<Occurrence> out;
  if (to < from) return out;
  for (const auto& e : events_) {
    if (onlyEnabled && !e.enabled) continue;
    std::int64_t cursor = from;
    for (int guard = 0; guard < 100000; ++guard) {
      auto t = nextFireEvent(e, cursor, true);
      if (!t || *t > to) break;
      out.push_back({e.id, *t, e.priority});
      cursor = *t + 1;
    }
  }
  std::sort(out.begin(), out.end(), occLess);
  return out;
}
std::vector<Conflict> Scheduler::conflicts(std::int64_t from,
                                           int horizonDays) const {
  std::vector<Conflict> out;
  if (horizonDays <= 0) return out;
  const std::int64_t to = from + static_cast<std::int64_t>(horizonDays) *
                                     kMinutesPerDay;
  struct Span { std::string id; std::int64_t s, e; };
  std::vector<Span> spans;
  for (const auto& ev : events_) {
    if (!ev.enabled) continue;
    // Include occurrences starting up to a day before `from` (long duration
    // may overlap into the window).
    for (const auto& o : preview(from - kMinutesPerDay, to, true))
      if (o.eventId == ev.id)
        spans.push_back({ev.id, o.instant, o.instant + ev.durationMin});
  }
  std::sort(spans.begin(), spans.end(), [](const Span& a, const Span& b) {
    return a.s != b.s ? a.s < b.s : a.id < b.id; });
  for (std::size_t i = 0; i < spans.size(); ++i)
    for (std::size_t j = i + 1; j < spans.size() &&
                                spans[j].s < spans[i].e; ++j) {
      if (spans[i].id == spans[j].id) continue;  // self-overlap not a pair
      Conflict c;
      c.aId = spans[i].id; c.bId = spans[j].id;
      c.overlapStart = std::max(spans[i].s, spans[j].s);
      c.overlapEnd = std::min(spans[i].e, spans[j].e);
      if (c.overlapEnd > c.overlapStart && c.overlapEnd > from &&
          c.overlapStart <= to)
        out.push_back(c);
    }
  return out;
}

// ------------------------------------------------------------------- clock
void Scheduler::setClock(std::int64_t instant) { now_ = instant; }
std::vector<DueAction> Scheduler::advanceBy(std::int64_t deltaMin) {
  if (deltaMin < 0) { lastError_ = "cannot advance backwards"; return {}; }
  return advanceTo(now_ + deltaMin);
}
std::vector<DueAction> Scheduler::advanceTo(std::int64_t target) {
  std::vector<DueAction> due;
  if (target < now_) { lastError_ = "cannot advance backwards"; return due; }
  struct Cand { std::size_t idx; std::int64_t t; };
  std::vector<Cand> cands;
  for (std::size_t i = 0; i < events_.size(); ++i) {
    const Event& e = events_[i];
    if (!e.enabled) continue;
    std::int64_t cursor = now_;
    for (int guard = 0; guard < 100000; ++guard) {
      auto t = nextFireEvent(e, cursor, true);
      if (!t || *t > target) break;
      if (*t != e.lastFired && *t != e.lastSkipped)
        cands.push_back({i, *t});
      cursor = *t + 1;
    }
  }
  std::sort(cands.begin(), cands.end(), [&](const Cand& a, const Cand& b) {
    if (a.t != b.t) return a.t < b.t;
    const Event& ea = events_[a.idx]; const Event& eb = events_[b.idx];
    if (ea.priority != eb.priority) return ea.priority > eb.priority;
    return ea.id < eb.id;
  });
  for (const auto& c : cands) {
    Event& e = events_[c.idx];
    if (!e.enabled) continue;  // Once auto-disabled earlier in this advance
    const std::int64_t lateness = target - c.t;
    const bool fire = e.missed == MissedPolicy::FireLate ||
                      lateness <= e.graceMin;
    if (fire) {
      e.lastFired = c.t; ++e.fireCount; ++firedTotal_;
      due.push_back({e.id, e.name, c.t, target, lateness > 0, lateness,
                     e.action});
    } else {
      e.lastSkipped = c.t; ++e.skipCount; ++skippedTotal_;
    }
    if (e.recurrence == Recurrence::Once) e.enabled = false;
  }
  now_ = target;
  lastError_.clear();
  return due;
}

// ------------------------------------------------------------ encode/decode
std::uint32_t Scheduler::checksum(const std::string& body) {
  std::uint32_t h = 2166136261u;
  for (unsigned char c : body) { h ^= c; h *= 16777619u; }
  return h;
}
std::string Scheduler::encode() const {
  std::ostringstream os;
  os << "LUMEN-SCHED 1\n";
  os << "clock " << now_ << " refused " << refused_ << " fired "
     << firedTotal_ << " skipped " << skippedTotal_ << "\n";
  for (const auto& e : events_) {
    os << "event " << esc(e.id) << ' ' << esc(e.name) << ' '
       << (e.enabled ? 1 : 0) << ' ' << e.minuteOfDay << ' '
       << static_cast<int>(e.weekdayMask) << ' ' << toString(e.recurrence)
       << ' ' << e.startDay << ' ' << e.endDay << ' ' << e.intervalDays
       << ' ' << e.durationMin << ' ' << e.priority << ' '
       << toString(e.missed) << ' ' << e.graceMin << ' '
       << toString(e.action.kind) << ' ' << esc(e.action.target) << ' '
       << e.action.param << ' ' << e.lastFired << ' ' << e.lastSkipped
       << ' ' << e.fireCount << ' ' << e.skipCount << "\n";
  }
  const std::string body = os.str();
  char tail[32];
  std::snprintf(tail, sizeof tail, "checksum %08x\n", checksum(body));
  return body + tail;
}
bool Scheduler::decode(const std::string& text) {
  const std::string marker = "checksum ";
  const std::size_t pos = text.rfind(marker);
  if (pos == std::string::npos) { lastError_ = "missing checksum"; return false; }
  const std::string body = text.substr(0, pos);
  std::int64_t want = 0;
  {
    std::string hex = text.substr(pos + marker.size());
    while (!hex.empty() && (hex.back() == '\n' || hex.back() == '\r' ||
                            hex.back() == ' '))
      hex.pop_back();
    try { std::size_t n = 0; want = std::stoll(hex, &n, 16);
          if (n != hex.size()) throw 1; }
    catch (...) { lastError_ = "bad checksum field"; return false; }
  }
  if (static_cast<std::uint32_t>(want) != checksum(body)) {
    lastError_ = "checksum mismatch"; return false;
  }
  Scheduler tmp;
  std::istringstream is(body);
  std::string line;
  if (!std::getline(is, line) || line != "LUMEN-SCHED 1") {
    lastError_ = "bad header/version"; return false;
  }
  bool sawClock = false;
  while (std::getline(is, line)) {
    if (line.empty()) continue;
    auto f = split(line, ' ');
    if (f[0] == "clock" && f.size() == 8) {
      std::int64_t a, b, c, d;
      if (!toI64(f[1], a) || f[2] != "refused" || !toI64(f[3], b) ||
          f[4] != "fired" || !toI64(f[5], c) || f[6] != "skipped" ||
          !toI64(f[7], d)) { lastError_ = "bad clock line"; return false; }
      tmp.now_ = a; tmp.refused_ = static_cast<int>(b);
      tmp.firedTotal_ = static_cast<int>(c);
      tmp.skippedTotal_ = static_cast<int>(d);
      sawClock = true;
    } else if (f[0] == "event" && f.size() == 21) {
      // f:0 event 1 id 2 name 3 en 4 min 5 mask 6 rec 7 start 8 end
      //   9 interval 10 dur 11 prio 12 missed 13 grace 14 kind 15 target
      //   16 param 17 lastFired 18 lastSkipped 19 fireCount 20 skipCount
      Event e;
      std::int64_t en, minute, mask, start, end, interval, dur, prio,
          grace, param, lastFired, lastSkipped, fireCount, skipCount;
      if (!unesc(f[1], e.id) || !unesc(f[2], e.name) ||
          !toI64(f[3], en) || !toI64(f[4], minute) || !toI64(f[5], mask) ||
          !parseRecurrence(f[6], e.recurrence) || !toI64(f[7], start) ||
          !toI64(f[8], end) || !toI64(f[9], interval) ||
          !toI64(f[10], dur) || !toI64(f[11], prio) ||
          !parseMissedPolicy(f[12], e.missed) || !toI64(f[13], grace) ||
          !parseActionKind(f[14], e.action.kind) ||
          !unesc(f[15], e.action.target) || !toI64(f[16], param) ||
          !toI64(f[17], lastFired) || !toI64(f[18], lastSkipped) ||
          !toI64(f[19], fireCount) ||
          !toI64(f[20], skipCount)) {
        lastError_ = "bad event line"; return false;
      }
      e.enabled = en != 0;
      e.minuteOfDay = static_cast<int>(minute);
      e.weekdayMask = static_cast<std::uint8_t>(mask);
      e.startDay = start; e.endDay = end;
      e.intervalDays = static_cast<int>(interval);
      e.durationMin = static_cast<int>(dur);
      e.priority = static_cast<int>(prio);
      e.graceMin = static_cast<int>(grace);
      e.action.param = static_cast<int>(param);
      e.lastFired = lastFired; e.lastSkipped = lastSkipped;
      e.fireCount = static_cast<int>(fireCount);
      e.skipCount = static_cast<int>(skipCount);
      if (!tmp.addEvent(e)) {  // validates + refuses blocked intents
        lastError_ = tmp.lastError_; return false;
      }
    } else { lastError_ = "unknown line: " + f[0]; return false; }
  }
  if (!sawClock) { lastError_ = "missing clock line"; return false; }
  const int refusedBefore = tmp.refused_;
  *this = tmp;
  refused_ = refusedBefore;
  lastError_.clear();
  return true;
}

std::string Scheduler::summary() const {
  std::ostringstream os;
  os << "Scheduler SIM · clock " << formatInstant(now_) << " · "
     << eventCount() << " eventi (" << enabledCount() << " attivi) · fired "
     << firedTotal_ << " · skipped " << skippedTotal_ << " · refused "
     << refused_ << " (TX/RDM/laser BLOCKED)";
  auto next = nextFires(now_, 3, true);
  for (const auto& o : next)
    os << "\n  next " << o.eventId << " @ " << formatInstant(o.instant);
  const auto conf = conflicts(now_, 7);
  os << "\n  conflitti prossimi 7g: " << conf.size();
  for (std::size_t i = 0; i < conf.size() && i < 3; ++i)
    os << "\n  overlap " << conf[i].aId << " x " << conf[i].bId << " "
       << conf[i].minutes() << "min @ " << formatInstant(conf[i].overlapStart);
  return os.str();
}

void Scheduler::seedDemo() {
  clear();
  auto mk = [](const char* id, const char* name, int hh, int mm,
               Recurrence r, std::uint8_t mask, ActionKind k,
               const char* target, int dur, int prio, MissedPolicy mp) {
    Event e; e.id = id; e.name = name; e.minuteOfDay = hh * 60 + mm;
    e.recurrence = r; e.weekdayMask = mask; e.action.kind = k;
    e.action.target = target; e.durationMin = dur; e.priority = prio;
    e.missed = mp; e.graceMin = 15; return e;
  };
  addEvent(mk("doors", "Apertura porte preset", 18, 30, Recurrence::Daily,
              kAllDays, ActionKind::PresetRecall, "preset-doors", 30, 60,
              MissedPolicy::FireLate));
  addEvent(mk("house-music", "Playlist sala", 19, 0, Recurrence::Daily,
              kAllDays, ActionKind::PlaylistStart, "playlist-house", 60, 50,
              MissedPolicy::Skip));
  // Deliberate overlap with house-music (19:15, 45min) -> conflict demo.
  addEvent(mk("warmup-cues", "Warmup cue list", 19, 15, Recurrence::Weekly,
              static_cast<std::uint8_t>((1 << 4) | (1 << 5)),  // Fri+Sat
              ActionKind::CueListStart, "cuelist-warmup", 45, 70,
              MissedPolicy::Skip));
  addEvent(mk("show-go", "Show GO", 20, 0, Recurrence::Weekly,
              static_cast<std::uint8_t>((1 << 4) | (1 << 5)),
              ActionKind::CueGo, "cue-1", 120, 90, MissedPolicy::FireLate));
  addEvent(mk("blackout", "Blackout fine serata", 23, 0, Recurrence::Daily,
              kAllDays, ActionKind::Blackout, "", 15, 80,
              MissedPolicy::FireLate));
  Event rehearsal = mk("rehearsal", "Prove (disattivato)", 16, 0,
                       Recurrence::Weekly, static_cast<std::uint8_t>(1 << 2),
                       ActionKind::Notify, "", 60, 10, MissedPolicy::Skip);
  rehearsal.enabled = false;
  addEvent(rehearsal);
  // Blocked intent attempt: must be refused and counted, never stored.
  addEvent(mk("tx-try", "TX attempt", 20, 5, Recurrence::Daily, kAllDays,
              ActionKind::DmxTx, "universe-1", 5, 99, MissedPolicy::FireLate));
  setClock(4 * kMinutesPerDay + 18 * 60);  // Friday 18:00
}

}  // namespace lumen::sched

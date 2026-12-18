// S26.03 sched tests (Vega). Standalone: CHECK PASS n/n, exit 0 iff all.
#include "lumen/sched/sched.hpp"
#include "lumen/sched/sched_c.h"

#include <cstdio>
#include <cstring>
#include <string>

using namespace lumen::sched;
static int g_pass = 0, g_total = 0;
#define CHECK(cond)                                                     \
  do { ++g_total; if (cond) { ++g_pass; } else                          \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); } while (0)

static Event ev(const char* id, int hh, int mm, Recurrence r = Recurrence::Daily,
                ActionKind k = ActionKind::CueGo, const char* target = "cue-1") {
  Event e; e.id = id; e.name = id; e.minuteOfDay = hh * 60 + mm;
  e.recurrence = r; e.action.kind = k; e.action.target = target;
  return e;
}
static std::int64_t at(std::int64_t day, int hh, int mm) {
  return day * kMinutesPerDay + hh * 60 + mm;
}

int main() {
  // Time helpers: day0 Monday, negative days wrap correctly.
  CHECK(dayOf(at(4, 18, 0)) == 4 && weekdayOfDay(4) == 4);       // Friday
  CHECK(weekdayOfDay(7) == 0 && weekdayOfDay(-1) == 6);
  CHECK(minuteOfDayOf(-30) == 1410 && dayOf(-30) == -1);
  CHECK(formatInstant(at(4, 19, 30)) == "Fri d4 19:30");
  CHECK(isBlocked(ActionKind::DmxTx) && isBlocked(ActionKind::Rdm) &&
        isBlocked(ActionKind::Laser) && !isBlocked(ActionKind::CueGo));
  ActionKind k; CHECK(parseActionKind("laser", k) && k == ActionKind::Laser);
  CHECK(!parseActionKind("bogus", k));

  // Validation + blocked refusal (never stored, counted).
  Scheduler s;
  CHECK(s.addEvent(ev("a", 19, 0)));
  CHECK(!s.addEvent(ev("a", 20, 0)));                       // duplicate
  CHECK(!s.addEvent(ev("", 20, 0)));
  Event bad = ev("b", 19, 0); bad.minuteOfDay = 1440;
  CHECK(!s.addEvent(bad));
  bad = ev("b", 19, 0); bad.weekdayMask = 0; CHECK(!s.addEvent(bad));
  bad = ev("b", 19, 0); bad.durationMin = 0; CHECK(!s.addEvent(bad));
  bad = ev("b", 19, 0); bad.action.target = ""; CHECK(!s.addEvent(bad));
  bad = ev("b", 19, 0, Recurrence::Daily, ActionKind::GrandMaster, "");
  bad.action.param = 101; CHECK(!s.addEvent(bad));
  bad.action.param = 80; CHECK(s.addEvent(bad));            // GM needs no target
  for (auto kind : {ActionKind::DmxTx, ActionKind::Rdm, ActionKind::Laser})
    CHECK(!s.addEvent(ev("tx", 21, 0, Recurrence::Daily, kind, "u1")));
  CHECK(s.refusedCount() == 3 && s.find("tx") == nullptr);
  CHECK(s.eventCount() == 2 && s.enabledCount() == 2);
  CHECK(s.setEnabled("a", false) && s.enabledCount() == 1);
  CHECK(!s.setEnabled("nope", true));
  CHECK(s.setEnabled("a", true));
  CHECK(s.removeEvent("b") && !s.removeEvent("b"));

  // Next-fire: daily inclusive/exclusive, weekly mask, once, every-N, endDay.
  Scheduler n;
  CHECK(n.addEvent(ev("daily", 19, 30)));
  CHECK(n.nextFire("daily", at(0, 18, 0)) == at(0, 19, 30));
  CHECK(n.nextFire("daily", at(0, 19, 30), true) == at(0, 19, 30));
  CHECK(n.nextFire("daily", at(0, 19, 30), false) == at(1, 19, 30));
  CHECK(n.nextFire("daily", at(0, 19, 31)) == at(1, 19, 30));
  Event wk = ev("fri-sat", 20, 0, Recurrence::Weekly);
  wk.weekdayMask = static_cast<std::uint8_t>((1 << 4) | (1 << 5));
  CHECK(n.addEvent(wk));
  CHECK(n.nextFire("fri-sat", at(0, 0, 0)) == at(4, 20, 0));   // Mon->Fri
  CHECK(n.nextFire("fri-sat", at(5, 20, 1)) == at(11, 20, 0)); // Sat->next Fri
  Event once = ev("once", 12, 0, Recurrence::Once); once.startDay = 3;
  CHECK(n.addEvent(once));
  CHECK(n.nextFire("once", at(0, 0, 0)) == at(3, 12, 0));
  CHECK(!n.nextFire("once", at(3, 12, 1)).has_value());
  Event every = ev("every3", 9, 0, Recurrence::EveryNDays);
  every.startDay = 1; every.intervalDays = 3;
  CHECK(n.addEvent(every));
  CHECK(n.nextFire("every3", at(0, 0, 0)) == at(1, 9, 0));
  CHECK(n.nextFire("every3", at(1, 9, 1)) == at(4, 9, 0));
  Event bounded = ev("bounded", 8, 0); bounded.startDay = 2; bounded.endDay = 3;
  CHECK(n.addEvent(bounded));
  CHECK(n.nextFire("bounded", at(0, 0, 0)) == at(2, 8, 0));
  CHECK(!n.nextFire("bounded", at(4, 0, 0)).has_value());
  CHECK(!n.nextFire("missing", 0).has_value());
  auto nexts = n.nextFires(at(0, 0, 0), 10);
  CHECK(nexts.size() == 5);
  CHECK(nexts[0].instant == at(0, 19, 30));  // daily today is earliest
  auto prev = n.preview(at(0, 0, 0), at(6, 23, 59));
  CHECK(prev.size() >= 7);  // daily x7 + others
  CHECK(n.preview(at(5, 0, 0), at(4, 0, 0)).empty());

  // Conflicts: overlapping enabled pair, touching != overlap, disabled out.
  Scheduler c;
  Event x = ev("x", 19, 0); x.durationMin = 60; CHECK(c.addEvent(x));
  Event y = ev("y", 19, 30); y.durationMin = 60; CHECK(c.addEvent(y));
  Event z = ev("z", 20, 30); z.durationMin = 30; CHECK(c.addEvent(z));
  auto conf = c.conflicts(at(0, 0, 0), 1);
  CHECK(conf.size() == 1 && conf[0].aId == "x" && conf[0].bId == "y" &&
        conf[0].minutes() == 30);
  CHECK(c.setEnabled("y", false));
  CHECK(c.conflicts(at(0, 0, 0), 7).empty());
  CHECK(c.conflicts(at(0, 0, 0), 0).empty());

  // Virtual clock: on-time fire, priority tie-break, no double-fire.
  Scheduler v;
  Event p1 = ev("low", 19, 0); p1.priority = 10; CHECK(v.addEvent(p1));
  Event p2 = ev("high", 19, 0); p2.priority = 90; CHECK(v.addEvent(p2));
  v.setClock(at(0, 18, 0));
  auto due = v.advanceTo(at(0, 19, 0));
  CHECK(due.size() == 2 && due[0].eventId == "high" && !due[0].late &&
        due[0].action.kind == ActionKind::CueGo);
  CHECK(v.now() == at(0, 19, 0) && v.firedTotal() == 2);
  CHECK(v.advanceBy(30).empty());                    // boundary not refired
  CHECK(v.advanceTo(at(0, 18, 0)).empty());          // backwards refused
  CHECK(v.now() == at(0, 19, 30));
  CHECK(v.advanceBy(-5).empty());

  // Missed policy: Skip beyond grace vs FireLate, within grace fires.
  Scheduler m;
  Event sk = ev("skipper", 19, 0); sk.missed = MissedPolicy::Skip;
  sk.graceMin = 15; CHECK(m.addEvent(sk));
  Event fl = ev("late", 19, 0); fl.missed = MissedPolicy::FireLate;
  CHECK(m.addEvent(fl));
  m.setClock(at(0, 18, 0));
  due = m.advanceTo(at(0, 20, 0));                   // 60min jump-over
  CHECK(due.size() == 1 && due[0].eventId == "late" && due[0].late &&
        due[0].latenessMin == 60);
  CHECK(m.skippedTotal() == 1 && m.find("skipper")->skipCount == 1);
  due = m.advanceTo(at(1, 19, 10));                  // 10min late <= grace
  CHECK(due.size() == 2 && m.firedTotal() == 3);

  // Once auto-disables after firing and after being skipped.
  Scheduler o;
  Event oo = ev("one-shot", 12, 0, Recurrence::Once); oo.startDay = 0;
  CHECK(o.addEvent(oo));
  o.setClock(at(0, 11, 0));
  CHECK(o.advanceTo(at(0, 12, 0)).size() == 1);
  CHECK(!o.find("one-shot")->enabled && o.advanceBy(1440).empty());

  // Encode/decode round-trip incl. escaping, state, checksum tamper,
  // blocked intent inside a forged-but-checksummed payload.
  Scheduler e1;
  Event esc1 = ev("id with spaces/%", 18, 45, Recurrence::Weekly,
                  ActionKind::PresetRecall, "preset/doors %");
  esc1.name = "Porte | apertura"; esc1.weekdayMask = 0x15;
  CHECK(e1.addEvent(esc1));
  CHECK(!e1.addEvent(ev("tx2", 1, 0, Recurrence::Daily, ActionKind::Laser, "l")));
  e1.setClock(at(2, 17, 0));
  CHECK(e1.advanceTo(at(2, 19, 0)).size() == 1);  // Wed in mask 0x15? bit2
  const std::string text = e1.encode();
  Scheduler e2;
  CHECK(e2.decode(text));
  CHECK(e2.eventCount() == 1 && e2.now() == e1.now() &&
        e2.refusedCount() == 1 && e2.firedTotal() == 1);
  CHECK(e2.find("id with spaces/%") != nullptr &&
        e2.find("id with spaces/%")->name == "Porte | apertura" &&
        e2.find("id with spaces/%")->fireCount == 1);
  CHECK(e2.encode() == text);
  std::string tampered = text;
  tampered[tampered.find("1125")] = '9';
  Scheduler e3; CHECK(e3.addEvent(ev("keep", 10, 0)));
  CHECK(!e3.decode(tampered) && e3.eventCount() == 1);  // unchanged
  CHECK(!e3.decode("garbage"));
  std::string forgedBody =
      "LUMEN-SCHED 1\nclock 0 refused 0 fired 0 skipped 0\n"
      "event tx TX 1 60 127 daily 0 -1 1 30 50 skip 15 dmx_tx u1 0 -1 -1 0 0\n";
  char tail[32];
  std::snprintf(tail, sizeof tail, "checksum %08x\n",
                Scheduler::checksum(forgedBody));
  CHECK(!e3.decode(forgedBody + tail) && e3.eventCount() == 1);
  CHECK(e3.summary().find("BLOCKED") != std::string::npos);

  // Demo seed + C ABI.
  Scheduler d; d.seedDemo();
  CHECK(d.eventCount() == 6 && d.enabledCount() == 5 && d.refusedCount() == 1);
  CHECK(d.now() == at(4, 18, 0));                              // Friday 18:00
  auto dn = d.nextFires(d.now(), 1);
  CHECK(dn.size() == 1 && dn[0].eventId == "doors");
  CHECK(!d.conflicts(d.now(), 7).empty());  // house-music x warmup Fri/Sat
  due = d.advanceBy(90);                    // -> 19:30, 30min jump-over
  // doors (fire-late) + warmup (15min = grace) fire; house-music
  // (skip, 30min > grace 15) is skipped.
  CHECK(due.size() == 2 && d.skippedTotal() == 1);
  lumen_sched* cs = lumen_sched_create();
  CHECK(cs != nullptr && lumen_sched_seed_demo(cs) == 0);
  CHECK(lumen_sched_event_count(cs) == 6 && lumen_sched_enabled_count(cs) == 5);
  CHECK(lumen_sched_refused_count(cs) == 1 && lumen_sched_conflict_count(cs) > 0);
  CHECK(lumen_sched_next_fire(cs) == at(4, 18, 30));
  CHECK(lumen_sched_advance(cs, 90) == 2 && lumen_sched_fired_total(cs) == 2 &&
        lumen_sched_skipped_total(cs) == 1);
  CHECK(lumen_sched_advance(cs, -1) == -1);
  char buf[4096];
  CHECK(lumen_sched_summary(cs, buf, sizeof buf) > 0 &&
        std::strstr(buf, "DUE doors") != nullptr);
  CHECK(lumen_sched_summary(nullptr, buf, sizeof buf) == -1);
  lumen_sched_destroy(cs);
  lumen_sched_destroy(nullptr);

  std::printf("CHECK PASS %d/%d\n", g_pass, g_total);
  return g_pass == g_total ? 0 : 1;
}

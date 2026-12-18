// LUMEN S26.03 scheduler C ABI (Vega).
#include "lumen/sched/sched_c.h"
#include "lumen/sched/sched.hpp"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

struct lumen_sched {
  lumen::sched::Scheduler sched;
  std::vector<lumen::sched::DueAction> lastDue;
};

extern "C" {
lumen_sched* lumen_sched_create(void) { return new lumen_sched(); }
void lumen_sched_destroy(lumen_sched* s) { delete s; }
int lumen_sched_seed_demo(lumen_sched* s) {
  if (!s) return -1;
  s->sched.seedDemo(); s->lastDue.clear(); return 0;
}
int lumen_sched_event_count(const lumen_sched* s) {
  return s ? static_cast<int>(s->sched.eventCount()) : -1;
}
int lumen_sched_enabled_count(const lumen_sched* s) {
  return s ? static_cast<int>(s->sched.enabledCount()) : -1;
}
int lumen_sched_conflict_count(const lumen_sched* s) {
  return s ? static_cast<int>(s->sched.conflicts(s->sched.now(), 7).size())
           : -1;
}
int lumen_sched_fired_total(const lumen_sched* s) {
  return s ? s->sched.firedTotal() : -1;
}
int lumen_sched_skipped_total(const lumen_sched* s) {
  return s ? s->sched.skippedTotal() : -1;
}
int lumen_sched_refused_count(const lumen_sched* s) {
  return s ? s->sched.refusedCount() : -1;
}
int64_t lumen_sched_now(const lumen_sched* s) {
  return s ? s->sched.now() : -1;
}
int64_t lumen_sched_next_fire(const lumen_sched* s) {
  if (!s) return -1;
  auto n = s->sched.nextFires(s->sched.now(), 1, true);
  return n.empty() ? -1 : n[0].instant;
}
int lumen_sched_advance(lumen_sched* s, int64_t delta_min) {
  if (!s || delta_min < 0) return -1;
  s->lastDue = s->sched.advanceBy(delta_min);
  return static_cast<int>(s->lastDue.size());
}
int lumen_sched_summary(const lumen_sched* s, char* buf, int buf_len) {
  if (!s || !buf || buf_len <= 0) return -1;
  std::string text = s->sched.summary();
  if (!s->lastDue.empty()) {
    text += "\n  ultimi intent dovuti:";
    for (const auto& d : s->lastDue)
      text += "\n  DUE " + d.eventId + " " +
              lumen::sched::toString(d.action.kind) + " " + d.action.target +
              " @ " + lumen::sched::formatInstant(d.scheduled) +
              (d.late ? " (late " + std::to_string(d.latenessMin) + "min)"
                      : "");
  }
  const int n = std::min<int>(buf_len - 1, static_cast<int>(text.size()));
  std::memcpy(buf, text.data(), static_cast<std::size_t>(n));
  buf[n] = '\0';
  return n;
}
}  // extern "C"

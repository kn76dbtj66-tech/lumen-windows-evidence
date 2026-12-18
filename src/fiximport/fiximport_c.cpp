#include "lumen/fiximport/fiximport_c.h"
#include "lumen/fiximport/fiximport.hpp"
#include <cstring>
using lumen::fiximport::Session;
static Session* s(void* h) { return static_cast<Session*>(h); }
extern "C" {
void* lumen_fiximport_create(void) { return new Session(); }
void lumen_fiximport_destroy(void* h) { delete s(h); }
int lumen_fiximport_seed_demo(void* h) { return h ? s(h)->seed_demo() : 1; }
int lumen_fiximport_apply_demo(void* h) { return h ? s(h)->apply_demo() : 1; }
int lumen_fiximport_rollback_demo(void* h) { return h ? s(h)->rollback_demo() : 1; }
int lumen_fiximport_library_count(void* h) { return h ? s(h)->library_count() : 0; }
int lumen_fiximport_planned(void* h) { return h ? s(h)->planned() : 0; }
int lumen_fiximport_adds(void* h) { return h ? s(h)->adds() : 0; }
int lumen_fiximport_updates(void* h) { return h ? s(h)->updates() : 0; }
int lumen_fiximport_skips(void* h) { return h ? s(h)->skips() : 0; }
int lumen_fiximport_rejects(void* h) { return h ? s(h)->rejects() : 0; }
int lumen_fiximport_errors(void* h) { return h ? s(h)->errors() : 0; }
int lumen_fiximport_warnings(void* h) { return h ? s(h)->warnings() : 0; }
int lumen_fiximport_applied(void* h) { return h && s(h)->applied() ? 1 : 0; }
int lumen_fiximport_summary(void* h, char* buf, int cap) {
  if (!h || !buf || cap <= 0) return 0;
  std::string t = s(h)->summary();
  std::size_t n = std::min<std::size_t>(t.size(), std::size_t(cap - 1));
  std::memcpy(buf, t.data(), n); buf[n] = '\0';
  return int(n);
}
}

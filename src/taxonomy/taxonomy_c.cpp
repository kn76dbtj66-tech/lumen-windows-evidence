// taxonomy C ABI — S31.09 (Vega). Labels only (SIM).
#include "lumen/taxonomy/taxonomy_c.h"
#include "lumen/taxonomy/taxonomy.hpp"
#include <algorithm>
#include <cstring>
#include <string>
struct lumen_taxonomy { lumen::taxonomy::TaxonomySession session; };
namespace {
int writeOut(const std::string& s, char* buf, int cap) {
  if (!buf || cap <= 0) return 0;
  const int n = std::min<int>(static_cast<int>(s.size()), cap - 1);
  std::memcpy(buf, s.data(), static_cast<std::size_t>(n));
  buf[n] = '\0';
  return n;
}
}  // namespace
extern "C" {
lumen_taxonomy* lumen_taxonomy_create(void) { return new lumen_taxonomy(); }
void lumen_taxonomy_destroy(lumen_taxonomy* h) { delete h; }
int lumen_taxonomy_seed_demo(lumen_taxonomy* h) {
  return h && h->session.seedDemo() ? 0 : 1;
}
int lumen_taxonomy_term_count(lumen_taxonomy* h) {
  return h ? static_cast<int>(h->session.termCount()) : 0;
}
int lumen_taxonomy_axis_count(lumen_taxonomy*) { return 6; }
int lumen_taxonomy_tag_count(lumen_taxonomy* h) {
  return h ? static_cast<int>(h->session.tagCount()) : 0;
}
int lumen_taxonomy_issue_count(lumen_taxonomy* h) {
  return h ? h->session.issueCount() : 0;
}
int lumen_taxonomy_valid(lumen_taxonomy* h) {
  return h && h->session.valid() ? 1 : 0;
}
int lumen_taxonomy_match_milli(lumen_taxonomy* h) {
  return h ? h->session.matchMilli() : 0;
}
int lumen_taxonomy_schema_major(lumen_taxonomy*) {
  return lumen::taxonomy::kSchema.major;
}
int lumen_taxonomy_schema_minor(lumen_taxonomy*) {
  return lumen::taxonomy::kSchema.minor;
}
int lumen_taxonomy_summary(lumen_taxonomy* h, char* buf, int cap) {
  return h ? writeOut(h->session.summary(), buf, cap) : 0;
}
int lumen_taxonomy_export_schema(lumen_taxonomy* h, char* buf, int cap) {
  return h ? writeOut(h->session.exportSchema(), buf, cap) : 0;
}
}  // extern "C"

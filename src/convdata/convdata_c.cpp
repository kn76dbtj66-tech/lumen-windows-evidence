// convdata_c.cpp — S31.13 C ABI (Vega). SIM synthetic data only.
#include "lumen/convdata/convdata.hpp"
#include "lumen/convdata/convdata_c.h"
#include <cstring>
#include <string>
struct lumen_convdata { lumen::convdata::ConvdataSession s; };
namespace {
int put(const std::string& v, char* buf, int cap) {
  if (!buf || cap <= 0) return -1;
  std::size_t n = std::min(v.size(), std::size_t(cap - 1));
  std::memcpy(buf, v.data(), n); buf[n] = '\0';
  return int(n);
}
}  // namespace
extern "C" {
lumen_convdata* lumen_convdata_create(void) { return new lumen_convdata(); }
void lumen_convdata_destroy(lumen_convdata* p) { delete p; }
int lumen_convdata_seed_demo(lumen_convdata* p) { return p && p->s.seedDemo() ? 0 : -1; }
int lumen_convdata_count(lumen_convdata* p) { return p ? int(p->s.count()) : -1; }
int lumen_convdata_train(lumen_convdata* p) { return p ? int(p->s.train()) : -1; }
int lumen_convdata_val(lumen_convdata* p) { return p ? int(p->s.val()) : -1; }
int lumen_convdata_dialogue(lumen_convdata* p) { return p ? int(p->s.dialogue()) : -1; }
int lumen_convdata_situation_qa(lumen_convdata* p) { return p ? int(p->s.situationQa()) : -1; }
int lumen_convdata_duplicates(lumen_convdata* p) { return p ? int(p->s.duplicates()) : -1; }
int lumen_convdata_distinct_tags(lumen_convdata* p) { return p ? int(p->s.distinctTags()) : -1; }
int lumen_convdata_avg_quality_milli(lumen_convdata* p) { return p ? p->s.avgQualityMilli() : -1; }
int lumen_convdata_summary(lumen_convdata* p, char* buf, int cap) {
  return p ? put(p->s.summary(), buf, cap) : -1;
}
int lumen_convdata_sample_jsonl(lumen_convdata* p, char* buf, int cap) {
  return p ? put(p->s.sampleJsonl(), buf, cap) : -1;
}
}  // extern "C"

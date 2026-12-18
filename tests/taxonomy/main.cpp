// tests/taxonomy/main.cpp — S31.09 (Vega). CHECK PASS n/n.
#include "lumen/taxonomy/taxonomy.hpp"
#include "lumen/taxonomy/taxonomy_c.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::taxonomy;
static int total = 0, passed = 0;
#define CHECK(cond) do { ++total; if (cond) ++passed; \
  else std::printf("FAIL %d: %s\n", __LINE__, #cond); } while (0)
static bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

int main() {
  Taxonomy tax;
  // Vocabulary shape
  CHECK(tax.termCount() >= 60);
  for (Axis a : {Axis::Event, Axis::Venue, Axis::Genre, Axis::Section,
                 Axis::Energy, Axis::Look})
    CHECK(tax.terms(a).size() >= 5);
  CHECK(tax.terms(Axis::Energy).size() == 5);
  CHECK(tax.find(Axis::Energy, "peak")->ordinal == 4);
  CHECK(tax.find(Axis::Energy, "ambient")->ordinal == 0);
  CHECK(tax.find(Axis::Event, "nope") == nullptr);
  CHECK(Taxonomy::axisSingle(Axis::Event) && !Taxonomy::axisSingle(Axis::Genre));
  CHECK(Taxonomy::axisMax(Axis::Genre) == 3 && Taxonomy::axisMax(Axis::Look) == 4);
  CHECK(!Taxonomy::axisRequired(Axis::Venue) && Taxonomy::axisRequired(Axis::Look));

  // Normalization + alias resolution IT/EN
  CHECK(normalize("  Città—Bella! ") == "citta bella");
  CHECK(normalize("HIP_HOP") == "hip hop");
  auto w = tax.resolve("Matrimonio", Axis::Event);
  CHECK(w && w->id == "wedding");
  CHECK(tax.resolve("nozze", Axis::Event)->id == "wedding");
  CHECK(tax.resolve("RITORNELLO", Axis::Section)->id == "chorus");
  CHECK(tax.resolve("strofa", Axis::Section)->id == "verse");
  CHECK(tax.resolve("picco", Axis::Energy)->id == "peak");
  CHECK(tax.resolve("all'aperto", Axis::Venue)->id == "outdoor");
  CHECK(tax.resolve("club-night", Axis::Event)->id == "club-night");
  CHECK(tax.resolve("dj set", Axis::Event)->id == "club-night");
  CHECK(!tax.resolve("banana", Axis::Event));
  CHECK(!tax.resolve("", Axis::Event));
  CHECK(!tax.resolve("teatro"));               // ambiguous event vs venue
  CHECK(tax.resolve("teatro", Axis::Venue)->id == "theatre");
  CHECK(tax.resolve("matrimonio")->id == "wedding");  // unambiguous cross-axis
  CHECK(near(tax.resolve("wedding", Axis::Event, 2.0)->confidence, 1.0));  // clamp

  // Fuzzy suggestions
  auto sug = tax.suggest("weddng", Axis::Event);
  CHECK(!sug.empty() && sug[0] == "wedding");
  CHECK(tax.suggest("zzzzzz", Axis::Event).empty());
  CHECK(!tax.suggest("chor", Axis::Section).empty());

  // TagSet add/dedup/single-replace/remove
  TagSet s{"cue-1", "antonio", kSchema, {}};
  CHECK(tax.add(s, "concerto", Axis::Event, 0.9));
  CHECK(tax.add(s, "festival", Axis::Event, 0.8));       // replaces single
  CHECK(s.ofAxis(Axis::Event).size() == 1 && s.has(Axis::Event, "festival"));
  CHECK(tax.add(s, Tag{Axis::Genre, "rock", 0.5}));
  CHECK(tax.add(s, Tag{Axis::Genre, "rock", 0.9}));      // dedup, max conf
  CHECK(s.ofAxis(Axis::Genre).size() == 1);
  CHECK(near(s.single(Axis::Genre)->confidence, 0.9));
  CHECK(!tax.add(s, Tag{Axis::Genre, "nope", 1.0}));
  CHECK(!tax.add(s, "banana", Axis::Genre));
  CHECK(tax.remove(s, Axis::Genre, "rock") && !tax.remove(s, Axis::Genre, "rock"));

  // Validation: complete set ok; missing axes; cardinality; unknown; conflicts
  TagSet full{"cue-2", "vega", kSchema, {}};
  tax.add(full, "concert", Axis::Event); tax.add(full, "arena", Axis::Venue);
  tax.add(full, "rock", Axis::Genre); tax.add(full, "chorus", Axis::Section);
  tax.add(full, "driving", Axis::Energy); tax.add(full, "beam-show", Axis::Look);
  CHECK(tax.validate(full).ok() && tax.validate(full).issues.empty());
  TagSet empty{"cue-3", "vega", kSchema, {}};
  CHECK(!tax.validate(empty).ok());
  CHECK(tax.validate(empty).errors() == 5);              // all but venue
  CHECK(tax.validate(empty, Completeness::Draft).ok());
  TagSet over = full;
  tax.add(over, Tag{Axis::Genre, "pop", 1}); tax.add(over, Tag{Axis::Genre, "jazz", 1});
  tax.add(over, Tag{Axis::Genre, "metal", 1});           // 4 > max 3
  CHECK(!tax.validate(over).ok());
  TagSet raw{"cue-4", "vega", kSchema,
             {{Axis::Event, "nope", 1}, {Axis::Event, "concert", 2.0},
              {Axis::Genre, "rock", 1}, {Axis::Genre, "rock", 1}}};
  auto rv = tax.validate(raw, Completeness::Draft);
  CHECK(rv.errors() >= 3);                               // unknown+conf+dup(+card)
  TagSet conflict = full;
  tax.add(conflict, "calm", Axis::Energy);
  tax.add(conflict, Tag{Axis::Look, "strobe-heavy", 1});
  auto cv = tax.validate(conflict);
  CHECK(cv.ok() && cv.warnings() >= 1);                  // warning, not error
  TagSet dep = full; tax.add(dep, Tag{Axis::Look, "disco", 0.4});
  auto dv = tax.validate(dep);
  CHECK(dv.warnings() >= 2);                             // deprecated + low-conf
  TagSet badSchema = full; badSchema.schema = {2, 0};
  CHECK(!tax.validate(badSchema).ok());
  CHECK(tax.compatible({1, 0}) && tax.compatible(kSchema) && !tax.compatible({1, 9}));

  // Query matching
  Query q; q.required = {{Axis::Event, "concert", 1}};
  q.anyOf = {{{Axis::Genre, "rock", 1}, {Axis::Genre, "pop", 1}}};
  q.excluded = {{Axis::Look, "blackout", 1}};
  q.energyMin = 2; q.energyMax = 4;
  auto m = tax.match(full, q);
  CHECK(m.matched && near(m.score, 1.0) && m.reasons.size() == 4);
  Query q2 = q; q2.required = {{Axis::Event, "wedding", 1}};
  CHECK(!tax.match(full, q2).matched && tax.match(full, q2).score < 1.0);
  Query q3; q3.energyMax = 1;
  CHECK(!tax.match(full, q3).matched);                   // driving=3 > 1
  Query q4; CHECK(tax.match(full, q4).matched);          // empty query
  std::vector<TagSet> sets = {full, empty, conflict};
  CHECK(tax.filter(sets, q).size() == 1);
  CHECK(tax.filter(sets, q4).size() == 3);

  // Diff / merge
  TagSet a = full, b = full;
  tax.add(b, "peak", Axis::Energy); tax.add(b, Tag{Axis::Look, "warm-wash", 0.6});
  tax.remove(b, Axis::Genre, "rock"); tax.add(b, Tag{Axis::Genre, "pop", 1});
  auto d = tax.diff(a, b);
  CHECK(d.added.size() == 3 && d.removed.size() == 2);   // +peak,warm,pop -driving,rock
  CHECK(tax.diff(a, a).empty());
  TagSet c = a; c.tags[0].confidence = 0.5;
  CHECK(tax.diff(a, c).confidenceChanged.size() == 1);
  auto uni = tax.merge(a, b, MergeStrategy::Union);
  CHECK(uni.merged.has(Axis::Energy, "driving"));        // first wins single
  CHECK(!uni.conflicts.empty());
  CHECK(uni.merged.has(Axis::Genre, "rock") && uni.merged.has(Axis::Genre, "pop"));
  auto prefB = tax.merge(a, b, MergeStrategy::PreferB);
  CHECK(prefB.merged.has(Axis::Energy, "peak"));
  TagSet lowConf = a;  // energy driving @0.3 vs b peak @1.0
  for (auto& t : lowConf.tags) if (t.axis == Axis::Energy) t.confidence = 0.3;
  auto hc = tax.merge(lowConf, b, MergeStrategy::HighestConfidence);
  CHECK(hc.merged.has(Axis::Energy, "peak"));
  auto inter = tax.merge(a, b, MergeStrategy::Intersection);
  CHECK(inter.merged.has(Axis::Event, "concert") &&
        !inter.merged.has(Axis::Genre, "rock"));
  CHECK(tax.validate(uni.merged).ok());

  // Agreement (Cohen kappa)
  std::vector<TagSet> annA, annB;
  for (int i = 0; i < 4; ++i) {
    TagSet x{"item-" + std::to_string(i), "a", kSchema, {}};
    TagSet y{"item-" + std::to_string(i), "b", kSchema, {}};
    tax.add(x, i < 2 ? "chorus" : "verse", Axis::Section);
    tax.add(y, i < 3 ? "chorus" : "verse", Axis::Section);
    annA.push_back(x); annB.push_back(y);
  }
  auto ag = tax.agreement(annA, annB, Axis::Section);
  CHECK(ag.pairs == 4 && near(ag.percent, 0.75));
  CHECK(ag.kappa > 0.4 && ag.kappa < 0.6);               // pe=.5 => kappa=.5
  CHECK(tax.agreement(annA, annA, Axis::Section).kappa == 1.0);
  CHECK(tax.agreement({}, annB, Axis::Section).pairs == 0);

  // Serialize / parse roundtrip + errors
  std::string ser = tax.serialize(full);
  CHECK(ser.rfind("taxonomy/1.2 id=cue-2", 0) == 0);
  auto parsed = tax.parse(ser);
  CHECK(parsed && parsed->size() == full.size() && parsed->annotationId == "cue-2");
  CHECK(parsed && tax.diff(full, *parsed).empty());
  std::string err;
  CHECK(!tax.parse("hello", &err) && !err.empty());
  CHECK(!tax.parse("taxonomy/1.2 event:nope@1.00;", &err));
  auto legacy = tax.parse("taxonomy/1.0 id=old annotator=x event:concert@0.90; look:disco@0.80;");
  CHECK(legacy && legacy->schema.major == 1 && legacy->schema.minor == 0);

  // Migration: deprecated renamed, unknown dropped, major mismatch rejected
  std::vector<std::string> notes;
  auto mig = tax.migrate(*legacy, &notes);
  CHECK(mig && mig->schema == kSchema && mig->has(Axis::Look, "saturated"));
  CHECK(notes.size() == 1);
  TagSet future = full; future.schema = {2, 0};
  CHECK(!tax.migrate(future, nullptr));
  TagSet unknownOld{"o", "x", {1, 0}, {{Axis::Genre, "nope", 1}}};
  std::vector<std::string> n2;
  auto mig2 = tax.migrate(unknownOld, &n2);
  CHECK(mig2 && mig2->size() == 0 && n2.size() == 1);

  // Schema export + summary
  std::string schema = tax.exportSchema();
  CHECK(schema.find("event:wedding") != std::string::npos);
  CHECK(schema.find("Matrimonio") != std::string::npos);
  CHECK(schema.find("deprecated->saturated") != std::string::npos);
  CHECK(tax.summary(full, tax.validate(full)).find("SIM") != std::string::npos);

  // Demo session + C ABI
  TaxonomySession sess;
  CHECK(!sess.seeded() && sess.seedDemo() && sess.valid());
  CHECK(sess.tagCount() == 8 && sess.issueCount() == 0);
  CHECK(sess.matchMilli() == 1000);
  CHECK(sess.summary().find("wedding") != std::string::npos);
  lumen_taxonomy* h = lumen_taxonomy_create();
  CHECK(h && lumen_taxonomy_seed_demo(h) == 0);
  CHECK(lumen_taxonomy_axis_count(h) == 6);
  CHECK(lumen_taxonomy_term_count(h) >= 60);
  CHECK(lumen_taxonomy_tag_count(h) == 8 && lumen_taxonomy_valid(h) == 1);
  CHECK(lumen_taxonomy_match_milli(h) == 1000);
  CHECK(lumen_taxonomy_schema_major(h) == 1 && lumen_taxonomy_schema_minor(h) == 2);
  char buf[8192];
  int n = lumen_taxonomy_summary(h, buf, sizeof buf);
  CHECK(n > 0 && std::strstr(buf, "Taxonomy S31.09") != nullptr);
  char small[8]; CHECK(lumen_taxonomy_summary(h, small, sizeof small) == 7);
  CHECK(lumen_taxonomy_summary(nullptr, buf, sizeof buf) == 0);
  CHECK(lumen_taxonomy_seed_demo(nullptr) == 1);
  lumen_taxonomy_destroy(h);
  lumen_taxonomy_destroy(nullptr);

  std::printf("CHECK PASS %d/%d\n", passed, total);
  return passed == total ? 0 : 1;
}

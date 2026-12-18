// S05.06 fiximport tests. CHECK PASS n/n.
#include "lumen/fiximport/fiximport.hpp"
#include "lumen/fiximport/fiximport_c.h"
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::fiximport;
static int total = 0, passed = 0;
#define CHECK(cond) do { ++total; if (cond) ++passed; \
  else std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); } while (0)
static bool has_code(const std::vector<Issue>& v, const char* c) {
  for (auto& i : v) if (i.code == c) return true;
  return false;
}
int main() {
  // parse: synthetic wrapper, bare array, OFL-like single, syntax errors
  auto p1 = parse_import(R"({"fixtures":[{"manufacturer":"A","model":"M1","modes":[{"name":"2ch","channels":["Dimmer","Strobe"]}]}]})");
  CHECK(p1.ok && p1.fixtures.size() == 1);
  CHECK(p1.fixtures[0].key() == "a/m1");
  CHECK(p1.fixtures[0].modes[0].footprint() == 2);
  auto p2 = parse_import(R"([{"manufacturer":"A","name":"M2","modes":{"1ch":["Dimmer"]}}])");
  CHECK(p2.ok && p2.fixtures[0].model == "M2" && p2.fixtures[0].modes.size() == 1);
  auto p3 = parse_import(R"({"manufacturer":"A","name":"OFL1","categories":["Spot"],
    "availableChannels":{"Pan":{"resolution_bits":16,"default":32768,"range":[0,65535]}},
    "modes":[{"name":"3ch","channels":["Dimmer","Pan","Pan fine"]}]})");
  CHECK(p3.ok && p3.fixtures[0].category == "Spot");
  CHECK(p3.fixtures[0].modes[0].channels[1].resolution_bits == 16);
  CHECK(p3.fixtures[0].modes[0].channels[1].default_value == 32768);
  CHECK(!parse_import("{not json").ok);
  CHECK(!parse_import(R"({"fixtures":[]})").ok);
  CHECK(!parse_import(R"({"fixtures":[42]})").ok);
  CHECK(!parse_import(R"({"fixtures":[]} trailing)").ok);
  // canonicalization / aliases
  CHECK(canonical_attribute("Pan fine") == "pan_fine");
  CHECK(canonical_attribute("Intensity") == "dimmer");
  CHECK(known_attribute("gobo_wheel") && !known_attribute("fan_turbo"));
  // validation matrix
  Fixture bad; bad.manufacturer = ""; bad.model = "X";
  CHECK(has_code(validate_fixture(bad), "empty_manufacturer"));
  CHECK(has_code(validate_fixture(bad), "no_modes"));
  auto pv = parse_import(R"({"fixtures":[{"manufacturer":"A","model":"B","category":"weird",
    "pan_degrees":900,"modes":[
      {"name":"3ch","channels":["Dimmer","Dimmer",{"attribute":"Strobe","default":300,"range":[200,100]}]},
      {"name":"3ch","channels":[]},
      {"name":"x","channels":[null,{"attribute":"Zoom","resolution_bits":12}]}
    ]}]})");
  CHECK(pv.ok);
  auto issues = validate_fixture(pv.fixtures[0]);
  CHECK(has_code(issues, "unknown_category"));
  CHECK(has_code(issues, "pan_range"));
  CHECK(has_code(issues, "duplicate_channel"));
  CHECK(has_code(issues, "default_out_of_range"));
  CHECK(has_code(issues, "range_inverted"));
  CHECK(has_code(issues, "duplicate_mode"));
  CHECK(has_code(issues, "empty_mode"));
  CHECK(has_code(issues, "empty_channel"));
  CHECK(has_code(issues, "bad_resolution"));
  Fixture big; big.manufacturer = "A"; big.model = "Big";
  Mode bm; bm.name = "huge";
  for (int i = 0; i < 513; ++i) { Channel c; c.attribute = "Custom" + std::to_string(i);
    c.canonical = canonical_attribute(c.attribute); bm.channels.push_back(c); }
  big.modes.push_back(bm);
  CHECK(has_code(validate_fixture(big), "footprint_over_universe"));
  // serialize round-trip + fingerprint stability
  auto rt = parse_import("{\"fixtures\":[" + serialize_fixture(p3.fixtures[0]) + "]}");
  CHECK(rt.ok && rt.fixtures[0].fingerprint() == p3.fixtures[0].fingerprint());
  CHECK(rt.fixtures[0] == p3.fixtures[0]);
  // plan: add / update / skip / reject / duplicate-in-batch / similar model
  Library lib;
  lib.seed(p1.fixtures[0]);  // a/m1 2ch
  auto batch = parse_import(R"({"fixtures":[
    {"manufacturer":"A","model":"M1","modes":[{"name":"2ch","channels":["Dimmer","Strobe"]}]},
    {"manufacturer":"A","model":"M1","modes":[{"name":"2ch","channels":["Dimmer","Strobe"]}]},
    {"manufacturer":"A","model":"New","modes":[{"name":"1ch","channels":["Dimmer"]}]},
    {"manufacturer":"Other","model":"New","modes":[{"name":"1ch","channels":["Dimmer"]}]},
    {"manufacturer":"A","model":"Bad","modes":[{"name":"1ch","channels":["Dimmer","Dimmer"]}]}
  ]})");
  CHECK(batch.ok);
  auto plan = lib.plan_import(batch.fixtures);
  CHECK(plan.skips == 1 && plan.rejects == 2 && plan.adds == 2 && plan.updates == 0);
  CHECK(has_code(plan.entries[1].issues, "duplicate_in_batch"));
  CHECK(plan.entries[2].selected && !plan.entries[0].selected);
  std::string rep = report(plan);
  CHECK(rep.find("ADD a/new") != std::string::npos);
  CHECK(rep.find("REJECT") != std::string::npos);
  // atomic apply + search/export + rollback + stale plan
  std::string err;
  CHECK(lib.apply(plan, &err));
  CHECK(lib.size() == 3 && lib.find("a/new") != nullptr);
  CHECK(lib.search("new").size() == 2);
  CHECK(lib.export_json().find("\"model\":\"New\"") != std::string::npos);
  CHECK(!lib.apply(plan, &err));  // stale generation
  CHECK(lib.rollback());
  CHECK(lib.size() == 1 && lib.find("a/new") == nullptr);
  CHECK(!lib.rollback());  // undo exhausted
  // update path with footprint-change warning; deselected entry not applied
  auto upd = parse_import(R"({"fixtures":[
    {"manufacturer":"A","model":"M1","modes":[{"name":"2ch","channels":["Dimmer","Strobe","Zoom"]}]},
    {"manufacturer":"A","model":"SkipMe","modes":[{"name":"1ch","channels":["Dimmer"]}]}
  ]})");
  auto plan2 = lib.plan_import(upd.fixtures);
  CHECK(plan2.updates == 1 && plan2.adds == 1);
  CHECK(has_code(plan2.entries[0].issues, "footprint_changed"));
  plan2.entries[1].selected = false;
  // injected mid-apply failure: nothing changes
  std::uint64_t gen_before = lib.generation();
  CHECK(!lib.apply(plan2, &err, /*fail_at=*/1));
  CHECK(lib.generation() == gen_before && lib.find("a/m1")->modes[0].footprint() == 2);
  CHECK(lib.apply(plan2, &err));
  CHECK(lib.find("a/m1")->modes[0].footprint() == 3);
  CHECK(lib.find("a/skipme") == nullptr);
  CHECK(lib.rollback() && lib.find("a/m1")->modes[0].footprint() == 2);
  // selected reject is refused atomically
  auto plan3 = lib.plan_import(batch.fixtures);
  for (auto& e : plan3.entries) if (e.action == Action::Reject) e.selected = true;
  CHECK(!lib.apply(plan3, &err));
  // demo session + C ABI
  Session s;
  CHECK(s.library_count() == 2);
  CHECK(s.seed_demo() == 0);
  CHECK(s.planned() == 5 && s.adds() == 2 && s.updates() == 1 && s.skips() == 1 && s.rejects() == 1);
  CHECK(s.errors() >= 2 && s.warnings() >= 1);
  CHECK(s.apply_demo() == 0 && s.applied() && s.library_count() == 4);
  CHECK(s.rollback_demo() == 0 && !s.applied() && s.library_count() == 2);
  CHECK(s.summary().find("SIM") != std::string::npos);
  void* h = lumen_fiximport_create();
  CHECK(h != nullptr);
  CHECK(lumen_fiximport_seed_demo(h) == 0);
  CHECK(lumen_fiximport_adds(h) == 2 && lumen_fiximport_rejects(h) == 1);
  CHECK(lumen_fiximport_apply_demo(h) == 0 && lumen_fiximport_applied(h) == 1);
  char buf[4096];
  CHECK(lumen_fiximport_summary(h, buf, sizeof buf) > 0);
  CHECK(std::strstr(buf, "Import plan") != nullptr);
  CHECK(lumen_fiximport_rollback_demo(h) == 0);
  lumen_fiximport_destroy(h);
  CHECK(lumen_fiximport_seed_demo(nullptr) == 1);
  std::printf("CHECK PASS %d/%d\n", passed, total);
  return passed == total ? 0 : 1;
}

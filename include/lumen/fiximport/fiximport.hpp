// S05.06 fixture import wizard model (Vega). Synthetic JSON / OFL-like
// subset only: no GDTF archive parsing, no copied fixture data, no DMX TX.
// Parse -> validate -> conflict-check vs library -> plan (add/update/skip/
// reject) -> atomic apply with snapshot rollback. SIM/demo, stdlib-only.
#pragma once
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace lumen::fiximport {

enum class Severity { Warning, Error };
enum class Action { Add, Update, Skip, Reject };

struct Channel {
  std::string attribute;      // as written, e.g. "Pan fine"
  std::string canonical;      // normalized, e.g. "pan_fine"
  int resolution_bits = 8;    // 8 or 16
  int default_value = 0;      // in resolution units
  int range_min = 0;
  int range_max = 255;        // in resolution units
  bool has_range = false;
  bool operator==(const Channel&) const = default;
};
struct Mode {
  std::string name;
  std::vector<Channel> channels;  // order = DMX footprint order
  bool operator==(const Mode&) const = default;
  [[nodiscard]] int footprint() const { return static_cast<int>(channels.size()); }
};
struct Fixture {
  std::string manufacturer, model, category;  // category optional
  double pan_degrees = 0, tilt_degrees = 0;   // 0 = unspecified
  std::vector<Mode> modes;
  bool operator==(const Fixture&) const = default;
  [[nodiscard]] std::string key() const;        // normalized manufacturer/model
  [[nodiscard]] std::uint64_t fingerprint() const;  // FNV-1a of canonical form
  [[nodiscard]] const Mode* find_mode(const std::string& name) const;
};
struct Issue {
  Severity severity = Severity::Error;
  std::string code, fixture_key, detail;
};
struct PlanEntry {
  Action action = Action::Reject;
  Fixture fixture;
  std::string reason;                 // identical / new / changed / invalid / duplicate
  std::vector<Issue> issues;          // validation + conflict notes for this entry
  bool selected = false;              // operator may deselect add/update
};
struct ParseResult {
  bool ok = false;
  std::string error;                  // syntax/structure error, empty if ok
  std::vector<Fixture> fixtures;
};

// Minimal JSON (objects/arrays/strings/numbers/bools/null) + OFL-like subset:
//  {"fixtures":[{manufacturer,model|name,category,pan_degrees,tilt_degrees,
//    modes:[{name,channels:[ "Dimmer" | {attribute|name,resolution_bits,
//             default,range:[min,max]} ]}]}]}
//  OFL-like single: {manufacturer,name,availableChannels:{Dimmer:{...}},
//    modes:[{name,channels:["Dimmer",null,...]}]}  (null = empty slot -> error
//    unless allow_empty_slots; here recorded as attribute "" -> validation error)
// A bare array of fixtures is also accepted. No external data is fetched.
ParseResult parse_import(const std::string& json);
std::string canonical_attribute(const std::string& raw);
bool known_attribute(const std::string& canonical);
std::vector<Issue> validate_fixture(const Fixture& f);
std::string serialize_fixture(const Fixture& f);  // synthetic JSON, round-trippable
const char* action_name(Action a);

class Library {
 public:
  void seed(const Fixture& f);  // direct insert (existing library), no validation gate
  [[nodiscard]] std::size_t size() const { return fixtures_.size(); }
  [[nodiscard]] std::uint64_t generation() const { return generation_; }
  [[nodiscard]] const Fixture* find(const std::string& key) const;
  [[nodiscard]] std::vector<const Fixture*> search(const std::string& query) const;
  [[nodiscard]] std::string export_json() const;

  // Build a plan against the current library snapshot. Pure: no mutation.
  struct Plan {
    std::vector<PlanEntry> entries;
    std::uint64_t base_generation = 0;
    int adds = 0, updates = 0, skips = 0, rejects = 0, errors = 0, warnings = 0;
  };
  [[nodiscard]] Plan plan_import(const std::vector<Fixture>& batch) const;
  // Atomic: staged on a copy, committed only if every selected entry applies
  // and the plan base generation still matches. fail_at >= 0 injects a
  // failure before that entry (test hook) proving all-or-nothing.
  bool apply(const Plan& plan, std::string* error = nullptr, int fail_at = -1);
  bool rollback();  // restore snapshot taken before last successful apply
  [[nodiscard]] std::size_t undo_depth() const { return undo_.size(); }

 private:
  std::map<std::string, Fixture> fixtures_;
  std::vector<std::map<std::string, Fixture>> undo_;
  std::uint64_t generation_ = 0;
};

std::string report(const Library::Plan& plan);  // human validation/plan report

// Demo session for C ABI / bridge: seeded library + synthetic batch.
class Session {
 public:
  Session();
  int seed_demo();     // parse batch + build plan (no apply); 0 = ok
  int apply_demo();    // atomic apply of current plan
  int rollback_demo();
  [[nodiscard]] int library_count() const { return static_cast<int>(lib_.size()); }
  [[nodiscard]] int planned() const { return static_cast<int>(plan_.entries.size()); }
  [[nodiscard]] int adds() const { return plan_.adds; }
  [[nodiscard]] int updates() const { return plan_.updates; }
  [[nodiscard]] int skips() const { return plan_.skips; }
  [[nodiscard]] int rejects() const { return plan_.rejects; }
  [[nodiscard]] int errors() const { return plan_.errors; }
  [[nodiscard]] int warnings() const { return plan_.warnings; }
  [[nodiscard]] bool applied() const { return applied_; }
  [[nodiscard]] std::string summary() const;

 private:
  Library lib_;
  Library::Plan plan_;
  bool applied_ = false;
};

}  // namespace lumen::fiximport

// S05.06 fixture import wizard model. See header. SIM only, no output path.
#include "lumen/fiximport/fiximport.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>
#include <sstream>
#include <utility>

namespace lumen::fiximport {
namespace {

// ---------- tiny JSON ----------
struct Json {
  enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
  bool b = false;
  double num = 0;
  std::string str;
  std::vector<Json> arr;
  std::vector<std::pair<std::string, Json>> obj;
  const Json* get(const std::string& k) const {
    if (type != Obj) return nullptr;
    for (auto& [key, v] : obj) if (key == k) return &v;
    return nullptr;
  }
};
struct Parser {
  const char* p; const char* end; std::string err;
  void ws() { while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p; }
  bool eat(char c) { ws(); if (p < end && *p == c) { ++p; return true; } return false; }
  bool lit(const char* s) {
    ws(); std::size_t n = std::string(s).size();
    if (static_cast<std::size_t>(end - p) >= n && std::string(p, p + n) == s) { p += n; return true; }
    return false;
  }
  bool parse_str(std::string& out) {
    ws(); if (p >= end || *p != '"') { err = "expected string"; return false; }
    ++p;
    while (p < end && *p != '"') {
      if (*p == '\\') {
        ++p; if (p >= end) break;
        switch (*p) {
          case 'n': out += '\n'; break; case 't': out += '\t'; break;
          case 'r': out += '\r'; break; case 'u': {
            if (end - p < 5) { err = "bad \\u"; return false; }
            unsigned cp = 0;
            for (int i = 1; i <= 4; ++i) {
              char c = p[i]; cp <<= 4;
              if (c >= '0' && c <= '9') cp += unsigned(c - '0');
              else if (c >= 'a' && c <= 'f') cp += unsigned(c - 'a' + 10);
              else if (c >= 'A' && c <= 'F') cp += unsigned(c - 'A' + 10);
              else { err = "bad \\u"; return false; }
            }
            p += 4;
            if (cp < 0x80) out += char(cp);
            else if (cp < 0x800) { out += char(0xC0 | (cp >> 6)); out += char(0x80 | (cp & 0x3F)); }
            else { out += char(0xE0 | (cp >> 12)); out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F)); }
            break;
          }
          default: out += *p; break;
        }
        ++p;
      } else out += *p++;
    }
    if (p >= end) { err = "unterminated string"; return false; }
    ++p; return true;
  }
  bool value(Json& out, int depth = 0) {
    if (depth > 64) { err = "too deep"; return false; }
    ws(); if (p >= end) { err = "unexpected end"; return false; }
    if (*p == '{') {
      ++p; out.type = Json::Obj;
      if (eat('}')) return true;
      while (true) {
        std::string k; if (!parse_str(k)) return false;
        if (!eat(':')) { err = "expected :"; return false; }
        Json v; if (!value(v, depth + 1)) return false;
        out.obj.emplace_back(std::move(k), std::move(v));
        if (eat(',')) continue;
        if (eat('}')) return true;
        err = "expected , or }"; return false;
      }
    }
    if (*p == '[') {
      ++p; out.type = Json::Arr;
      if (eat(']')) return true;
      while (true) {
        Json v; if (!value(v, depth + 1)) return false;
        out.arr.push_back(std::move(v));
        if (eat(',')) continue;
        if (eat(']')) return true;
        err = "expected , or ]"; return false;
      }
    }
    if (*p == '"') { out.type = Json::Str; return parse_str(out.str); }
    if (lit("true")) { out.type = Json::Bool; out.b = true; return true; }
    if (lit("false")) { out.type = Json::Bool; out.b = false; return true; }
    if (lit("null")) { out.type = Json::Null; return true; }
    char* stop = nullptr;
    out.num = std::strtod(p, &stop);
    if (stop == p) { err = "bad value"; return false; }
    p = stop; out.type = Json::Num; return true;
  }
};

std::string trim(const std::string& s) {
  std::size_t a = 0, b = s.size();
  while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
  return s.substr(a, b - a);
}
std::string lower(std::string s) {
  for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}
std::string jstr(const Json& j, const char* k, const std::string& dflt = "") {
  const Json* v = j.get(k);
  return (v && v->type == Json::Str) ? v->str : dflt;
}
double jnum(const Json& j, const char* k, double dflt) {
  const Json* v = j.get(k);
  return (v && v->type == Json::Num) ? v->num : dflt;
}
std::string esc(const std::string& s) {
  std::string o;
  for (char c : s) {
    if (c == '"' || c == '\\') { o += '\\'; o += c; }
    else if (c == '\n') o += "\\n";
    else o += c;
  }
  return o;
}

Channel channel_from(const Json& cj, const Json* available) {
  Channel c;
  if (cj.type == Json::Str) c.attribute = cj.str;
  else if (cj.type == Json::Null) c.attribute = "";  // empty slot -> validation error
  else if (cj.type == Json::Obj) {
    c.attribute = jstr(cj, "attribute", jstr(cj, "name"));
    c.resolution_bits = int(jnum(cj, "resolution_bits", jnum(cj, "resolution", 8)));
    c.default_value = int(jnum(cj, "default", jnum(cj, "default_value", 0)));
    if (const Json* r = cj.get("range"); r && r->type == Json::Arr && r->arr.size() == 2) {
      c.has_range = true;
      c.range_min = int(r->arr[0].num); c.range_max = int(r->arr[1].num);
    }
  }
  // OFL-like: inherit defaults from availableChannels[attribute]
  if (available && available->type == Json::Obj) {
    if (const Json* def = available->get(c.attribute); def && def->type == Json::Obj) {
      if (cj.type == Json::Str) {
        c.resolution_bits = int(jnum(*def, "resolution_bits", 8));
        c.default_value = int(jnum(*def, "default", 0));
        if (const Json* r = def->get("range"); r && r->type == Json::Arr && r->arr.size() == 2) {
          c.has_range = true; c.range_min = int(r->arr[0].num); c.range_max = int(r->arr[1].num);
        }
      }
    }
  }
  if (!c.has_range) { c.range_min = 0; c.range_max = (c.resolution_bits == 16 ? 65535 : 255); }
  c.canonical = canonical_attribute(c.attribute);
  return c;
}

bool fixture_from(const Json& j, Fixture& f, std::string& err) {
  if (j.type != Json::Obj) { err = "fixture is not an object"; return false; }
  f.manufacturer = trim(jstr(j, "manufacturer"));
  f.model = trim(jstr(j, "model", jstr(j, "name")));
  f.category = trim(jstr(j, "category"));
  if (f.category.empty()) {
    if (const Json* cats = j.get("categories"); cats && cats->type == Json::Arr &&
        !cats->arr.empty() && cats->arr[0].type == Json::Str)
      f.category = cats->arr[0].str;
  }
  f.pan_degrees = jnum(j, "pan_degrees", 0);
  f.tilt_degrees = jnum(j, "tilt_degrees", 0);
  const Json* avail = j.get("availableChannels");
  const Json* modes = j.get("modes");
  if (modes && modes->type == Json::Arr) {
    for (const Json& mj : modes->arr) {
      if (mj.type != Json::Obj) { err = "mode is not an object"; return false; }
      Mode m; m.name = trim(jstr(mj, "name"));
      if (const Json* chs = mj.get("channels"); chs && chs->type == Json::Arr)
        for (const Json& cj : chs->arr) m.channels.push_back(channel_from(cj, avail));
      f.modes.push_back(std::move(m));
    }
  } else if (modes && modes->type == Json::Obj) {  // {"8ch":[...channels]}
    for (auto& [name, chs] : modes->obj) {
      Mode m; m.name = trim(name);
      if (chs.type == Json::Arr)
        for (const Json& cj : chs.arr) m.channels.push_back(channel_from(cj, avail));
      f.modes.push_back(std::move(m));
    }
  }
  return true;
}

const std::set<std::string>& known_attrs() {
  static const std::set<std::string> s = {
      "dimmer", "shutter", "strobe", "pan", "pan_fine", "tilt", "tilt_fine",
      "pan_tilt_speed", "speed", "color_wheel", "color_temperature",
      "red", "green", "blue", "white", "amber", "uv", "lime", "cyan",
      "magenta", "yellow", "gobo_wheel", "gobo_rotation", "gobo_index",
      "prism", "prism_rotation", "zoom", "focus", "iris", "frost",
      "blade", "macro", "effect", "reset", "lamp", "fan", "custom"};
  return s;
}
const std::set<std::string>& known_categories() {
  static const std::set<std::string> s = {
      "moving head", "scanner", "par", "wash", "spot", "beam", "strobe",
      "laser", "hazer", "fogger", "dimmer", "effect", "other", ""};
  return s;
}
}  // namespace

std::string canonical_attribute(const std::string& raw) {
  std::string o;
  for (char c : lower(trim(raw))) {
    if (std::isalnum(static_cast<unsigned char>(c))) o += c;
    else if (!o.empty() && o.back() != '_') o += '_';
  }
  while (!o.empty() && o.back() == '_') o.pop_back();
  // common aliases
  if (o == "intensity" || o == "master_dimmer") o = "dimmer";
  if (o == "panfine") o = "pan_fine";
  if (o == "tiltfine") o = "tilt_fine";
  if (o == "colour_wheel") o = "color_wheel";
  if (o == "cto" || o == "ctb") o = "color_temperature";
  return o;
}
bool known_attribute(const std::string& canonical) { return known_attrs().count(canonical) != 0; }
const char* action_name(Action a) {
  switch (a) {
    case Action::Add: return "ADD";
    case Action::Update: return "UPDATE";
    case Action::Skip: return "SKIP";
    case Action::Reject: return "REJECT";
  }
  return "?";
}

std::string Fixture::key() const {
  return lower(trim(manufacturer)) + "/" + lower(trim(model));
}
const Mode* Fixture::find_mode(const std::string& name) const {
  for (const Mode& m : modes) if (lower(m.name) == lower(name)) return &m;
  return nullptr;
}
std::uint64_t Fixture::fingerprint() const {
  std::string s = serialize_fixture(*this);
  std::uint64_t h = 1469598103934665603ull;
  for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; }
  return h;
}

ParseResult parse_import(const std::string& json) {
  ParseResult r;
  Parser ps{json.data(), json.data() + json.size(), ""};
  Json root;
  if (!ps.value(root)) { r.error = ps.err.empty() ? "parse error" : ps.err; return r; }
  ps.ws();
  if (ps.p != ps.end) { r.error = "trailing data"; return r; }
  std::vector<const Json*> items;
  if (root.type == Json::Arr) for (const Json& j : root.arr) items.push_back(&j);
  else if (root.type == Json::Obj) {
    if (const Json* fx = root.get("fixtures"); fx && fx->type == Json::Arr)
      for (const Json& j : fx->arr) items.push_back(&j);
    else items.push_back(&root);
  } else { r.error = "root must be object or array"; return r; }
  if (items.empty()) { r.error = "no fixtures in import"; return r; }
  for (const Json* j : items) {
    Fixture f; std::string err;
    if (!fixture_from(*j, f, err)) { r.error = err; r.fixtures.clear(); return r; }
    r.fixtures.push_back(std::move(f));
  }
  r.ok = true;
  return r;
}

std::vector<Issue> validate_fixture(const Fixture& f) {
  std::vector<Issue> out;
  auto add = [&](Severity sev, const char* code, std::string detail) {
    out.push_back({sev, code, f.key(), std::move(detail)});
  };
  if (trim(f.manufacturer).empty()) add(Severity::Error, "empty_manufacturer", "manufacturer missing");
  if (trim(f.model).empty()) add(Severity::Error, "empty_model", "model/name missing");
  if (!known_categories().count(lower(trim(f.category))))
    add(Severity::Warning, "unknown_category", "category '" + f.category + "'");
  if (f.pan_degrees < 0 || f.pan_degrees > 720)
    add(Severity::Error, "pan_range", "pan_degrees out of 0..720");
  if (f.tilt_degrees < 0 || f.tilt_degrees > 360)
    add(Severity::Error, "tilt_range", "tilt_degrees out of 0..360");
  if (f.modes.empty()) add(Severity::Error, "no_modes", "fixture has no DMX modes");
  std::set<std::string> mode_names;
  for (const Mode& m : f.modes) {
    if (trim(m.name).empty()) add(Severity::Error, "empty_mode_name", "mode without name");
    if (!mode_names.insert(lower(trim(m.name))).second)
      add(Severity::Error, "duplicate_mode", "mode '" + m.name + "' repeated");
    if (m.channels.empty())
      add(Severity::Error, "empty_mode", "mode '" + m.name + "' has no channels");
    if (m.footprint() > 512)
      add(Severity::Error, "footprint_over_universe",
          "mode '" + m.name + "' footprint " + std::to_string(m.footprint()) + " > 512");
    std::set<std::string> seen;
    for (const Channel& c : m.channels) {
      std::string where = "mode '" + m.name + "' channel '" + c.attribute + "'";
      if (trim(c.attribute).empty()) {
        add(Severity::Error, "empty_channel", "mode '" + m.name + "' has an empty slot");
        continue;
      }
      if (!seen.insert(c.canonical).second)
        add(Severity::Error, "duplicate_channel", where + " duplicated");
      if (!known_attribute(c.canonical))
        add(Severity::Warning, "unknown_attribute", where + " not in canonical set");
      if (c.resolution_bits != 8 && c.resolution_bits != 16)
        add(Severity::Error, "bad_resolution", where + " resolution " +
            std::to_string(c.resolution_bits) + " (want 8/16)");
      int hi = (c.resolution_bits == 16 ? 65535 : 255);
      if (c.range_min > c.range_max)
        add(Severity::Error, "range_inverted", where + " range min>max");
      if (c.range_min < 0 || c.range_max > hi)
        add(Severity::Error, "range_out_of_bounds", where + " range outside 0.." + std::to_string(hi));
      if (c.default_value < c.range_min || c.default_value > c.range_max)
        add(Severity::Error, "default_out_of_range", where + " default " +
            std::to_string(c.default_value) + " outside its range");
    }
    // 16-bit coarse without its fine partner (and vice versa) is suspicious.
    auto has = [&](const char* a) { return seen.count(a) != 0; };
    if (has("pan") != has("pan_fine"))
      add(Severity::Warning, "pan_fine_pairing", "mode '" + m.name + "' pan/pan_fine unpaired");
    if (has("tilt") != has("tilt_fine"))
      add(Severity::Warning, "tilt_fine_pairing", "mode '" + m.name + "' tilt/tilt_fine unpaired");
  }
  return out;
}

std::string serialize_fixture(const Fixture& f) {
  std::ostringstream o;
  o << "{\"manufacturer\":\"" << esc(f.manufacturer) << "\",\"model\":\"" << esc(f.model)
    << "\",\"category\":\"" << esc(f.category) << "\",\"pan_degrees\":" << f.pan_degrees
    << ",\"tilt_degrees\":" << f.tilt_degrees << ",\"modes\":[";
  bool first_m = true;
  for (const Mode& m : f.modes) {
    if (!first_m) o << ',';
    first_m = false;
    o << "{\"name\":\"" << esc(m.name) << "\",\"channels\":[";
    bool first_c = true;
    for (const Channel& c : m.channels) {
      if (!first_c) o << ',';
      first_c = false;
      o << "{\"attribute\":\"" << esc(c.attribute) << "\",\"resolution_bits\":"
        << c.resolution_bits << ",\"default\":" << c.default_value;
      if (c.has_range) o << ",\"range\":[" << c.range_min << ',' << c.range_max << ']';
      o << '}';
    }
    o << "]}";
  }
  o << "]}";
  return o.str();
}

// ---------- Library / plan / atomic apply ----------
void Library::seed(const Fixture& f) { fixtures_[f.key()] = f; }
const Fixture* Library::find(const std::string& key) const {
  auto it = fixtures_.find(lower(trim(key)));
  return it == fixtures_.end() ? nullptr : &it->second;
}
std::vector<const Fixture*> Library::search(const std::string& query) const {
  std::string q = lower(trim(query));
  std::vector<const Fixture*> out;
  for (auto& [k, f] : fixtures_)
    if (q.empty() || k.find(q) != std::string::npos ||
        lower(f.category).find(q) != std::string::npos)
      out.push_back(&f);
  return out;
}
std::string Library::export_json() const {
  std::ostringstream o; o << "{\"fixtures\":[";
  bool first = true;
  for (auto& [k, f] : fixtures_) { (void)k; if (!first) o << ','; first = false; o << serialize_fixture(f); }
  o << "]}";
  return o.str();
}

Library::Plan Library::plan_import(const std::vector<Fixture>& batch) const {
  Plan plan; plan.base_generation = generation_;
  std::set<std::string> batch_keys;
  for (const Fixture& f : batch) {
    PlanEntry e; e.fixture = f; e.issues = validate_fixture(f);
    bool has_error = false;
    for (auto& i : e.issues) (i.severity == Severity::Error ? plan.errors : plan.warnings)++,
        has_error = has_error || i.severity == Severity::Error;
    if (!batch_keys.insert(f.key()).second) {
      e.issues.push_back({Severity::Error, "duplicate_in_batch", f.key(),
                          "same fixture appears twice in this import"});
      ++plan.errors; has_error = true;
    }
    const Fixture* existing = find(f.key());
    if (has_error) {
      e.action = Action::Reject; e.reason = "invalid (see issues)"; e.selected = false;
    } else if (!existing) {
      e.action = Action::Add; e.reason = "new fixture"; e.selected = true;
      // similar model under another manufacturer: warn, still an add
      for (auto& [k, other] : fixtures_)
        if (lower(other.model) == lower(f.model) && k != f.key()) {
          e.issues.push_back({Severity::Warning, "similar_model", f.key(),
                              "model also exists as " + k});
          ++plan.warnings; break;
        }
    } else if (existing->fingerprint() == f.fingerprint()) {
      e.action = Action::Skip; e.reason = "identical to library"; e.selected = false;
    } else {
      e.action = Action::Update; e.reason = "changed vs library"; e.selected = true;
      for (const Mode& m : f.modes) {
        const Mode* old = existing->find_mode(m.name);
        if (old && old->footprint() != m.footprint()) {
          e.issues.push_back({Severity::Warning, "footprint_changed", f.key(),
              "mode '" + m.name + "' footprint " + std::to_string(old->footprint()) +
              " -> " + std::to_string(m.footprint()) + " (patch impact)"});
          ++plan.warnings;
        }
      }
      for (const Mode& m : existing->modes)
        if (!f.find_mode(m.name)) {
          e.issues.push_back({Severity::Warning, "mode_removed", f.key(),
                              "mode '" + m.name + "' would be removed"});
          ++plan.warnings;
        }
    }
    switch (e.action) {
      case Action::Add: ++plan.adds; break;
      case Action::Update: ++plan.updates; break;
      case Action::Skip: ++plan.skips; break;
      case Action::Reject: ++plan.rejects; break;
    }
    plan.entries.push_back(std::move(e));
  }
  return plan;
}

bool Library::apply(const Plan& plan, std::string* error, int fail_at) {
  auto fail = [&](const std::string& msg) { if (error) *error = msg; return false; };
  if (plan.base_generation != generation_)
    return fail("stale plan: library changed since planning (re-plan required)");
  auto staged = fixtures_;  // all-or-nothing: mutate the copy only
  int idx = 0;
  for (const PlanEntry& e : plan.entries) {
    if (fail_at == idx) return fail("injected failure at entry " + std::to_string(idx) +
                                     " (nothing applied)");
    ++idx;
    if (!e.selected) continue;
    if (e.action == Action::Reject || e.action == Action::Skip)
      return fail("selected entry is not applicable: " + e.fixture.key());
    for (auto& i : e.issues)
      if (i.severity == Severity::Error)
        return fail("selected entry has validation errors: " + e.fixture.key());
    if (e.action == Action::Add && staged.count(e.fixture.key()))
      return fail("add conflicts with existing: " + e.fixture.key());
    if (e.action == Action::Update && !staged.count(e.fixture.key()))
      return fail("update target missing: " + e.fixture.key());
    staged[e.fixture.key()] = e.fixture;
  }
  undo_.push_back(fixtures_);
  fixtures_ = std::move(staged);
  ++generation_;
  return true;
}
bool Library::rollback() {
  if (undo_.empty()) return false;
  fixtures_ = undo_.back(); undo_.pop_back();
  ++generation_;  // generation is monotonic: stale plans stay stale
  return true;
}

std::string report(const Library::Plan& plan) {
  std::ostringstream o;
  o << "Import plan (base generation " << plan.base_generation << "): "
    << plan.adds << " add, " << plan.updates << " update, " << plan.skips
    << " skip, " << plan.rejects << " reject; " << plan.errors << " errors, "
    << plan.warnings << " warnings\n";
  for (const PlanEntry& e : plan.entries) {
    o << action_name(e.action) << ' ' << e.fixture.key() << " — " << e.reason
      << (e.selected ? " [selected]" : "") << '\n';
    for (const Issue& i : e.issues)
      o << "  " << (i.severity == Severity::Error ? "ERROR" : "warn ") << ' '
        << i.code << ": " << i.detail << '\n';
  }
  return o.str();
}

// ---------- Demo session (synthetic fixtures only) ----------
namespace {
const char* kExisting = R"JSON({"fixtures":[
 {"manufacturer":"PhotonLab","model":"Beam 200","category":"beam","pan_degrees":540,"tilt_degrees":270,
  "modes":[{"name":"10ch","channels":["Dimmer","Shutter","Pan","Pan fine","Tilt","Tilt fine","Color wheel","Gobo wheel","Prism","Zoom"]}]},
 {"manufacturer":"PhotonLab","model":"Wash 100","category":"wash",
  "modes":[{"name":"6ch","channels":["Dimmer","Red","Green","Blue","White","Strobe"]}]}
]})JSON";
// Batch: 1 identical skip, 1 update (footprint change), 1 add (OFL-like),
// 1 reject (duplicate channel + default out of range), 1 add w/ warning.
const char* kBatch = R"JSON({"fixtures":[
 {"manufacturer":"PhotonLab","model":"Wash 100","category":"wash",
  "modes":[{"name":"6ch","channels":["Dimmer","Red","Green","Blue","White","Strobe"]}]},
 {"manufacturer":"PhotonLab","model":"Beam 200","category":"beam","pan_degrees":540,"tilt_degrees":270,
  "modes":[{"name":"10ch","channels":["Dimmer","Shutter","Pan","Pan fine","Tilt","Tilt fine","Color wheel","Gobo wheel","Prism","Zoom","Focus"]}]},
 {"manufacturer":"PhotonLab","model":"Spot 300","category":"spot",
  "availableChannels":{"Dimmer":{"default":0},"Pan":{"resolution_bits":16,"default":32768,"range":[0,65535]}},
  "modes":[{"name":"5ch","channels":["Dimmer","Pan","Pan fine","Tilt","Tilt fine"]}]},
 {"manufacturer":"PhotonLab","model":"Broken 1","category":"spot",
  "modes":[{"name":"3ch","channels":["Dimmer","Dimmer",{"attribute":"Strobe","default":300}]}]},
 {"manufacturer":"PhotonLab","model":"Hazer X","category":"hazer",
  "modes":[{"name":"2ch","channels":["Dimmer","Fan Turbo"]}]}
]})JSON";
}  // namespace

Session::Session() {
  ParseResult seed = parse_import(kExisting);
  if (seed.ok) for (auto& f : seed.fixtures) lib_.seed(f);
}
int Session::seed_demo() {
  ParseResult batch = parse_import(kBatch);
  if (!batch.ok) return 1;
  plan_ = lib_.plan_import(batch.fixtures);
  applied_ = false;
  return 0;
}
int Session::apply_demo() {
  if (plan_.entries.empty()) seed_demo();
  std::string err;
  if (!lib_.apply(plan_, &err)) return 1;
  applied_ = true;
  return 0;
}
int Session::rollback_demo() {
  if (!lib_.rollback()) return 1;
  applied_ = false;
  return 0;
}
std::string Session::summary() const {
  std::ostringstream o;
  o << "SIM fixture import: library " << lib_.size() << " (gen " << lib_.generation()
    << "), plan " << plan_.entries.size() << " entries\n" << report(plan_)
    << (applied_ ? "Applied atomically; rollback available.\n"
                 : "Not applied (plan only).\n")
    << "Synthetic/OFL-like subset only; no GDTF archive, no DMX output.";
  return o.str();
}

}  // namespace lumen::fiximport

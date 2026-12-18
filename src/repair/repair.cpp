// S03.06 corrupt-file repair wizard (Vega). Tolerant scanner over synthetic
// .lumen-like JSON; stdlib only, no file IO, original never mutated.
#include "lumen/repair/repair.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <set>
#include <utility>

namespace lumen::repair {
namespace {

bool ws(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
std::string trim(const std::string& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && ws(s[a])) ++a;
    while (b > a && ws(s[b - 1])) --b;
    return s.substr(a, b - a);
}
// Position just after ':' of "key" searched from `from`, or npos.
std::size_t key_value_pos(const std::string& s, const std::string& key,
                          std::size_t from = 0) {
    std::string pat = "\"" + key + "\"";
    std::size_t p = s.find(pat, from);
    if (p == std::string::npos) return p;
    p += pat.size();
    while (p < s.size() && ws(s[p])) ++p;
    if (p >= s.size() || s[p] != ':') return std::string::npos;
    ++p;
    while (p < s.size() && ws(s[p])) ++p;
    return p < s.size() ? p : std::string::npos;
}
// Parse JSON string starting at s[pos]=='"'. Returns value; end=after quote.
bool parse_string(const std::string& s, std::size_t pos, std::string& out,
                  std::size_t& end) {
    if (pos >= s.size() || s[pos] != '"') return false;
    out.clear();
    for (std::size_t i = pos + 1; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) { out += s[i + 1]; ++i; continue; }
        if (s[i] == '"') { end = i + 1; return true; }
        out += s[i];
    }
    return false;
}
bool string_field(const std::string& s, const std::string& key, std::string& out,
                  std::size_t from = 0) {
    std::size_t p = key_value_pos(s, key, from);
    if (p == std::string::npos) return false;
    std::size_t end = 0;
    return parse_string(s, p, out, end);
}
// Matching close for s[pos] in {'{','['}; npos if truncated/unterminated.
std::size_t matching(const std::string& s, std::size_t pos) {
    int depth = 0; bool in_str = false;
    for (std::size_t i = pos; i < s.size(); ++i) {
        char c = s[i];
        if (in_str) {
            if (c == '\\') ++i;
            else if (c == '"') in_str = false;
            continue;
        }
        if (c == '"') in_str = true;
        else if (c == '{' || c == '[') ++depth;
        else if (c == '}' || c == ']') { if (--depth == 0) return i; }
    }
    return std::string::npos;
}
struct Balance { bool truncated = false, unterminated = false;
                 std::size_t root_end = std::string::npos; };
Balance balance(const std::string& s) {
    Balance b; int depth = 0; bool in_str = false, started = false;
    for (std::size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (in_str) {
            if (c == '\\') ++i;
            else if (c == '"') in_str = false;
            continue;
        }
        if (c == '"') in_str = true;
        else if (c == '{' || c == '[') { ++depth; started = true; }
        else if (c == '}' || c == ']') {
            if (started && --depth == 0) { b.root_end = i; return b; }
            if (depth < 0) depth = 0;
        }
    }
    b.unterminated = in_str;
    b.truncated = started && depth > 0;
    return b;
}
std::string replace_string_value(std::string raw, const std::string& key,
                                 const std::string& val) {
    std::size_t p = key_value_pos(raw, key);
    if (p == std::string::npos) return raw;
    std::string old; std::size_t end = 0;
    if (!parse_string(raw, p, old, end)) return raw;
    return raw.substr(0, p + 1) + val + raw.substr(end - 1);
}
std::string short_raw(const std::string& raw) {
    std::string t = trim(raw);
    return t.size() > 40 ? t.substr(0, 40) + "..." : t;
}

struct Element { std::string raw; bool partial = false; };
// Elements of the array for section `name` inside "sections". present=false
// when the section key/array is absent.
std::vector<Element> section_elements(const std::string& s,
                                      const std::string& name, bool& present) {
    present = false;
    std::size_t sec = key_value_pos(s, "sections");
    if (sec == std::string::npos) return {};
    std::size_t p = key_value_pos(s, name, sec);
    if (p == std::string::npos || s[p] != '[') return {};
    present = true;
    std::vector<Element> out;
    std::size_t i = p + 1;
    while (i < s.size()) {
        while (i < s.size() && (ws(s[i]) || s[i] == ',')) ++i;
        if (i >= s.size()) break;
        if (s[i] == ']') break;
        if (s[i] == '{' || s[i] == '[') {
            std::size_t m = matching(s, i);
            if (m == std::string::npos) { out.push_back({s.substr(i), true}); break; }
            out.push_back({s.substr(i, m - i + 1), false});
            i = m + 1;
        } else {  // bare token: malformed element, up to , or ]
            std::size_t j = i; bool in_str = false;
            while (j < s.size()) {
                char c = s[j];
                if (in_str) { if (c == '\\') ++j; else if (c == '"') in_str = false; }
                else if (c == '"') in_str = true;
                else if (c == ',' || c == ']') break;
                ++j;
            }
            out.push_back({trim(s.substr(i, j - i)), false});
            i = j;
        }
    }
    return out;
}
// Top-level keys of the "sections" object (best effort when truncated).
std::vector<std::string> section_keys(const std::string& s) {
    std::vector<std::string> keys;
    std::size_t sec = key_value_pos(s, "sections");
    if (sec == std::string::npos || s[sec] != '{') return keys;
    int depth = 0; bool in_str = false;
    for (std::size_t i = sec; i < s.size(); ++i) {
        char c = s[i];
        if (in_str) { if (c == '\\') ++i; else if (c == '"') in_str = false; continue; }
        if (c == '"') {
            if (depth == 1) {
                std::string k; std::size_t end = 0;
                if (parse_string(s, i, k, end)) {
                    std::size_t j = end;
                    while (j < s.size() && ws(s[j])) ++j;
                    if (j < s.size() && s[j] == ':') keys.push_back(k);
                    i = end - 1; continue;
                }
            }
            in_str = true;
        } else if (c == '{' || c == '[') ++depth;
        else if (c == '}' || c == ']') { if (--depth == 0) break; }
    }
    return keys;
}
// All "*_ref" string fields in an entry: (key, value).
std::vector<std::pair<std::string, std::string>> refs_of(const std::string& raw) {
    std::vector<std::pair<std::string, std::string>> out;
    for (std::size_t i = 0; i + 1 < raw.size(); ++i) {
        if (raw[i] != '"') continue;
        std::string k; std::size_t end = 0;
        if (!parse_string(raw, i, k, end)) break;
        if (k.size() > 4 && k.substr(k.size() - 4) == "_ref") {
            std::string v;
            if (string_field(raw, k, v)) out.push_back({k, v});
        }
        i = end - 1;
    }
    return out;
}
std::string ref_target_section(const std::string& key) {
    if (key == "fixture_ref") return "fixtures";
    if (key == "palette_ref") return "palettes";
    if (key == "group_ref") return "groups";
    if (key == "cue_ref") return "cues";
    if (key == "macro_ref") return "macros";
    return "";
}

Report run(const std::string& payload, const Options& opt, bool apply) {
    Report r;
    r.quarantine_copy = payload;  // verbatim; input itself never touched
    r.quarantine_hash = fnv1a(payload);
    r.original_preserved = true;
    auto issue = [&](IssueCode c, Severity sev, Action a, std::string sec,
                     std::string detail) {
        r.issues.push_back({c, sev, a, std::move(sec), std::move(detail)});
    };
    if (trim(payload).empty()) {
        issue(IssueCode::EmptyPayload, Severity::Critical, Action::RefuseRepair,
              "", "payload is empty; nothing to salvage");
        r.health_milli = 0;
        return r;
    }
    Balance bal = balance(payload);
    if (bal.unterminated)
        issue(IssueCode::UnterminatedString, Severity::Error,
              Action::CloseTruncated, "", "string runs to end of payload");
    if (bal.truncated)
        issue(IssueCode::Truncated, Severity::Error,
              opt.salvage_truncated ? Action::SalvageSection
                                    : Action::RefuseRepair,
              "", "unbalanced braces/brackets: payload cut off");
    if (bal.root_end != std::string::npos &&
        !trim(payload.substr(bal.root_end + 1)).empty())
        issue(IssueCode::TrailingGarbage, Severity::Warning,
              Action::DropInvalidEntry, "",
              "garbage after root object: " +
              short_raw(payload.substr(bal.root_end + 1)));

    std::string format;
    if (!string_field(payload, "format", format) || format != kFormat) {
        issue(IssueCode::NotLumenFormat, Severity::Critical,
              Action::RefuseRepair, "",
              "format field missing or not '" + std::string(kFormat) +
              "' (got '" + format + "')");
        r.health_milli = 0;
        return r;
    }
    // Version.
    std::size_t vp = key_value_pos(payload, "version");
    if (vp == std::string::npos) {
        issue(IssueCode::MissingVersion, Severity::Warning,
              Action::MapVersion, "", "version missing; rebuild as " +
              std::to_string(kSupportedVersion));
    } else if (!std::isdigit(static_cast<unsigned char>(payload[vp])) &&
               payload[vp] != '-') {
        issue(IssueCode::UnknownVersion, Severity::Error, Action::MapVersion,
              "", "version is not a number; map to " +
              std::to_string(kSupportedVersion));
    } else {
        int v = std::stoi(payload.substr(vp));
        if (v > kSupportedVersion)
            issue(IssueCode::UnknownVersion, Severity::Warning,
                  Action::MapVersion, "",
                  "version " + std::to_string(v) + " newer than supported " +
                  std::to_string(kSupportedVersion) +
                  "; unknown fields preserved raw, version mapped down");
        else if (v < 1)
            issue(IssueCode::UnknownVersion, Severity::Error,
                  Action::MapVersion, "",
                  "version " + std::to_string(v) + " invalid; map to " +
                  std::to_string(kSupportedVersion));
    }
    // Checksum (unreliable verdict on a truncated payload: skip, recompute).
    std::string csum;
    if (!string_field(payload, "checksum", csum))
        issue(IssueCode::MissingChecksum, Severity::Warning,
              Action::RecomputeChecksum, "", "checksum field missing");
    else if (!bal.truncated && csum != compute_checksum(payload))
        issue(IssueCode::BadChecksum, Severity::Error,
              Action::RecomputeChecksum, "",
              "checksum '" + csum + "' != computed '" +
              compute_checksum(payload) + "'; content may be altered");

    // Sections: collect, validate ids/duplicates, then refs.
    struct Kept { std::string section, id, raw; };
    std::map<std::string, std::vector<Kept>> kept;
    std::map<std::string, std::set<std::string>> ids_by_section;
    std::set<std::string> all_ids;
    bool need_drop = false;
    for (const std::string& name : known_sections()) {
        bool present = false;
        auto elems = section_elements(payload, name, present);
        if (!present) {
            issue(IssueCode::MissingSection, Severity::Warning,
                  opt.rebuild_defaults ? Action::RebuildDefaultSection
                                       : Action::None,
                  name, "section absent");
            if (opt.rebuild_defaults) r.rebuilt_sections.push_back(name);
            continue;
        }
        r.salvaged_sections.push_back(name);
        std::set<std::string> seen;
        for (const Element& e : elems) {
            if (e.partial) {
                issue(IssueCode::Truncated, Severity::Error,
                      Action::DropInvalidEntry, name,
                      "partial entry at truncation point dropped: " +
                      short_raw(e.raw));
                r.dropped_entries.push_back(name + ":<partial>");
                need_drop = true;
                continue;
            }
            if (trim(e.raw).empty() || trim(e.raw)[0] != '{') {
                issue(IssueCode::MalformedEntry, Severity::Error,
                      Action::DropInvalidEntry, name,
                      "entry is not an object: " + short_raw(e.raw));
                r.dropped_entries.push_back(name + ":" + short_raw(e.raw));
                need_drop = true;
                continue;
            }
            std::string id;
            if (!string_field(e.raw, "id", id) || id.empty()) {
                issue(IssueCode::MissingId, Severity::Error,
                      Action::DropInvalidEntry, name,
                      "entry without usable id: " + short_raw(e.raw));
                r.dropped_entries.push_back(name + ":<no-id>");
                need_drop = true;
                continue;
            }
            if (seen.count(id)) {
                if (opt.duplicate_strategy == DuplicateStrategy::Rename) {
                    std::string nid = id;
                    int n = 2;
                    while (seen.count(nid)) nid = id + "#" + std::to_string(n++);
                    issue(IssueCode::DuplicateId, Severity::Warning,
                          Action::RenameDuplicate, name,
                          "duplicate id '" + id + "' renamed to '" + nid +
                          "' (data kept)");
                    r.renamed_entries.push_back(name + ":" + id + "->" + nid);
                    seen.insert(nid); all_ids.insert(nid);
                    ids_by_section[name].insert(nid);
                    kept[name].push_back(
                        {name, nid, replace_string_value(e.raw, "id", nid)});
                } else {
                    issue(IssueCode::DuplicateId, Severity::Warning,
                          Action::DropInvalidEntry, name,
                          "duplicate id '" + id + "' (later copy dropped)");
                    r.dropped_entries.push_back(name + ":" + id);
                    need_drop = true;
                }
                continue;
            }
            seen.insert(id); all_ids.insert(id);
            ids_by_section[name].insert(id);
            kept[name].push_back({name, id, e.raw});
        }
    }
    // Unknown sections: preserved raw when complete (never silently lost).
    std::map<std::string, std::string> unknown_raw;
    const std::vector<std::string> known = known_sections();
    for (const std::string& k : section_keys(payload)) {
        if (std::find(known.begin(), known.end(), k) != known.end())
            continue;
        std::size_t sec = key_value_pos(payload, "sections");
        std::size_t p = key_value_pos(payload, k, sec);
        bool complete = false; std::string raw;
        if (p != std::string::npos && (payload[p] == '[' || payload[p] == '{')) {
            std::size_t m = matching(payload, p);
            if (m != std::string::npos) { raw = payload.substr(p, m - p + 1); complete = true; }
        }
        issue(IssueCode::UnknownSection, Severity::Warning,
              complete ? Action::SalvageSection : Action::DropInvalidEntry, k,
              complete ? "unknown section preserved verbatim"
                       : "unknown section incomplete; dropped, kept in quarantine");
        if (complete) unknown_raw[k] = raw;
        else { r.dropped_entries.push_back(k + ":<unknown-incomplete>"); need_drop = true; }
    }
    // Invalid refs (empty ref = intentionally cleared, valid).
    for (auto& [name, entries] : kept) {
        std::vector<Kept> survivors;
        for (Kept& e : entries) {
            bool bad = false;
            for (auto& [key, val] : refs_of(e.raw)) {
                if (val.empty()) continue;
                std::string target = ref_target_section(key);
                bool ok = target.empty()
                              ? all_ids.count(val) > 0
                              : ids_by_section[target].count(val) > 0;
                if (ok) continue;
                bad = true;
                if (opt.ref_strategy == RefStrategy::ClearRef) {
                    issue(IssueCode::InvalidRef, Severity::Warning,
                          Action::ClearInvalidRef, name,
                          e.id + "." + key + " -> missing '" + val +
                          "'; ref cleared, entry kept");
                    e.raw = replace_string_value(e.raw, key, "");
                } else {
                    issue(IssueCode::InvalidRef, Severity::Error,
                          Action::DropInvalidEntry, name,
                          e.id + "." + key + " -> missing '" + val +
                          "'; entry dropped");
                }
            }
            if (bad && opt.ref_strategy == RefStrategy::DropEntry) {
                r.dropped_entries.push_back(name + ":" + e.id);
                need_drop = true;
            } else {
                survivors.push_back(e);
            }
        }
        entries = survivors;
        r.kept_entries += static_cast<int>(entries.size());
    }

    int penalty = 0;
    for (const Issue& i : r.issues)
        penalty += i.severity == Severity::Critical ? 400
                   : i.severity == Severity::Error  ? 150
                   : i.severity == Severity::Warning ? 50 : 10;
    r.health_milli = std::max(0, 1000 - penalty);

    bool refuse = (bal.truncated && !opt.salvage_truncated) ||
                  (need_drop && !opt.allow_drop_invalid);
    if (refuse) {
        issue(IssueCode::Truncated, Severity::Critical, Action::RefuseRepair,
              "", need_drop && !opt.allow_drop_invalid
                      ? "repair would drop entries but allow_drop_invalid=false"
                      : "truncated payload and salvage_truncated=false");
        r.recoverable = false;
        return r;
    }
    r.recoverable = true;
    if (!apply) return r;  // analyze: plan only
    // Rebuild payload: supported version, kept entries raw, defaults, checksum.
    std::string out = "{\"format\":\"" + std::string(kFormat) +
                      "\",\"version\":" + std::to_string(kSupportedVersion) +
                      ",\"checksum\":\"\",\"sections\":{";
    bool first = true;
    for (const std::string& name : known_sections()) {
        bool present = std::find(r.salvaged_sections.begin(),
                                 r.salvaged_sections.end(), name) !=
                       r.salvaged_sections.end();
        if (!present && !opt.rebuild_defaults) continue;
        if (!first) out += ",";
        first = false;
        out += "\"" + name + "\":[";
        bool fe = true;
        for (const Kept& e : kept[name]) {
            if (!fe) out += ",";
            fe = false;
            out += e.raw;
        }
        out += "]";
    }
    for (auto& [k, raw] : unknown_raw) {
        if (!first) out += ",";
        first = false;
        out += "\"" + k + "\":" + raw;
    }
    out += "}}";
    r.repaired_payload = replace_string_value(out, "checksum",
                                              compute_checksum(out));
    r.repair_applied = true;
    return r;
}
} // namespace

std::uint64_t fnv1a(const std::string& s) {
    std::uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ULL; }
    return h;
}
std::string compute_checksum(const std::string& payload) {
    std::string blanked = replace_string_value(payload, "checksum", "");
    char buf[17];
    std::snprintf(buf, sizeof(buf), "%016llx",
                  static_cast<unsigned long long>(fnv1a(blanked)));
    return buf;
}
std::vector<std::string> known_sections() {
    return {"fixtures", "cues", "palettes", "groups", "macros"};
}
std::string make_payload(const std::string& fixtures, const std::string& cues,
                         const std::string& palettes, const std::string& groups,
                         const std::string& macros, int version) {
    std::string out = "{\"format\":\"" + std::string(kFormat) +
                      "\",\"version\":" + std::to_string(version) +
                      ",\"checksum\":\"\",\"sections\":{\"fixtures\":" +
                      fixtures + ",\"cues\":" + cues + ",\"palettes\":" +
                      palettes + ",\"groups\":" + groups + ",\"macros\":" +
                      macros + "}}";
    return replace_string_value(out, "checksum", compute_checksum(out));
}
int Report::errors() const {
    int n = 0;
    for (auto& i : issues)
        if (i.severity == Severity::Error || i.severity == Severity::Critical) ++n;
    return n;
}
int Report::warnings() const {
    int n = 0;
    for (auto& i : issues) if (i.severity == Severity::Warning) ++n;
    return n;
}
std::string Report::summary() const {
    std::string s = "Repair report (SIM, synthetic payload): health " +
                    std::to_string(health_milli) + "/1000, " +
                    std::to_string(issues.size()) + " issue(s), kept " +
                    std::to_string(kept_entries) + ", dropped " +
                    std::to_string(dropped_entries.size()) + ", renamed " +
                    std::to_string(renamed_entries.size()) + ", salvaged " +
                    std::to_string(salvaged_sections.size()) + " section(s), " +
                    "rebuilt " + std::to_string(rebuilt_sections.size()) +
                    ", quarantine " + std::to_string(quarantine_copy.size()) +
                    " bytes (original preserved), " +
                    (repair_applied ? "repaired payload ready"
                     : recoverable  ? "recoverable (plan only)"
                                    : "NOT recoverable under current options");
    for (const Issue& i : issues)
        s += "\n[" + std::string(to_string(i.severity)) + "] " +
             to_string(i.code) +
             (i.section.empty() ? "" : " in " + i.section) + ": " + i.detail +
             " -> " + to_string(i.action);
    for (auto& d : dropped_entries) s += "\ndropped: " + d;
    return s;
}
Report RepairWizard::analyze(const std::string& payload) const {
    return run(payload, Options{}, false);
}
Report RepairWizard::repair(const std::string& payload, const Options& opt) const {
    return run(payload, opt, true);
}
Report RepairWizard::seed_demo() {
    // Damaged synthetic: duplicate fixture id, cue -> missing fixture,
    // macros section absent, then checksum deliberately corrupted.
    std::string p = make_payload(
        R"([{"id":"fx1","name":"Wash 1"},{"id":"fx1","name":"Wash 1 copy"},{"id":"fx2","name":"Spot"}])",
        R"([{"id":"cue1","fixture_ref":"fx1"},{"id":"cue2","fixture_ref":"fx_gone"}])",
        R"([{"id":"pal1"}])", "[]", "[]");
    // Remove macros section + break checksum to exercise more paths.
    std::size_t m = p.find(",\"macros\":[]");
    if (m != std::string::npos) p.erase(m, std::string(",\"macros\":[]").size());
    p = replace_string_value(p, "checksum", "deadbeefdeadbeef");
    last_ = repair(p);
    seeded_ = true;
    return last_;
}
const char* to_string(Severity s) {
    switch (s) {
        case Severity::Info: return "info";
        case Severity::Warning: return "warning";
        case Severity::Error: return "error";
        case Severity::Critical: return "critical";
    }
    return "?";
}
const char* to_string(IssueCode c) {
    switch (c) {
        case IssueCode::EmptyPayload: return "empty-payload";
        case IssueCode::NotLumenFormat: return "not-lumen-format";
        case IssueCode::Truncated: return "truncated";
        case IssueCode::UnterminatedString: return "unterminated-string";
        case IssueCode::TrailingGarbage: return "trailing-garbage";
        case IssueCode::BadChecksum: return "bad-checksum";
        case IssueCode::MissingChecksum: return "missing-checksum";
        case IssueCode::UnknownVersion: return "unknown-version";
        case IssueCode::MissingVersion: return "missing-version";
        case IssueCode::MissingSection: return "missing-section";
        case IssueCode::MalformedEntry: return "malformed-entry";
        case IssueCode::MissingId: return "missing-id";
        case IssueCode::DuplicateId: return "duplicate-id";
        case IssueCode::InvalidRef: return "invalid-ref";
        case IssueCode::UnknownSection: return "unknown-section";
    }
    return "?";
}
const char* to_string(Action a) {
    switch (a) {
        case Action::None: return "none";
        case Action::QuarantineOriginal: return "quarantine-original";
        case Action::SalvageSection: return "salvage-section";
        case Action::DropInvalidEntry: return "drop-invalid-entry";
        case Action::RenameDuplicate: return "rename-duplicate";
        case Action::ClearInvalidRef: return "clear-invalid-ref";
        case Action::RebuildDefaultSection: return "rebuild-default-section";
        case Action::RecomputeChecksum: return "recompute-checksum";
        case Action::MapVersion: return "map-version";
        case Action::CloseTruncated: return "close-truncated";
        case Action::RefuseRepair: return "refuse-repair";
    }
    return "?";
}
} // namespace lumen::repair

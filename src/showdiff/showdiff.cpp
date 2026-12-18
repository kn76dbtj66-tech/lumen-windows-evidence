// LUMEN showdiff (M12.05) — see include/lumen/showdiff/showdiff.hpp.
#include "lumen/showdiff/showdiff.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <cstdlib>
#include <set>

namespace lumen::showdiff {
namespace {

// ------------------------------------------------------------ JSON parser
struct Parser {
    const std::string& s;
    std::size_t pos = 0;
    std::size_t nodes = 0;
    Error error;
    explicit Parser(const std::string& text) : s(text) {}
    bool fail(ErrorCode c, const std::string& m) {
        if (error.ok()) error = Error{c, m, pos};
        return false;
    }
    void ws() {
        while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' ||
                                  s[pos] == '\n' || s[pos] == '\r')) ++pos;
    }
    bool consume(char c) {
        ws();
        if (pos < s.size() && s[pos] == c) { ++pos; return true; }
        return false;
    }
    bool literal(const char* word) {
        const std::size_t n = std::string(word).size();
        if (s.compare(pos, n, word) == 0) { pos += n; return true; }
        return fail(ErrorCode::Parse, std::string("expected ") + word);
    }
    static void utf8(std::string& out, unsigned cp) {
        if (cp < 0x80) out += static_cast<char>(cp);
        else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }
    bool hex4(unsigned& cp) {
        if (pos + 4 > s.size()) return fail(ErrorCode::Parse, "bad \\u escape");
        cp = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = s[pos++];
            cp <<= 4;
            if (c >= '0' && c <= '9') cp |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') cp |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') cp |= static_cast<unsigned>(c - 'A' + 10);
            else return fail(ErrorCode::Parse, "bad \\u escape");
        }
        return true;
    }
    bool string(std::string& out) {
        if (pos >= s.size() || s[pos] != '"')
            return fail(ErrorCode::Parse, "expected string");
        ++pos;
        while (pos < s.size()) {
            const unsigned char c = static_cast<unsigned char>(s[pos++]);
            if (c == '"') return true;
            if (c < 0x20) return fail(ErrorCode::Parse, "control char in string");
            if (c != '\\') { out += static_cast<char>(c); continue; }
            if (pos >= s.size()) break;
            const char e = s[pos++];
            switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    unsigned cp = 0;
                    if (!hex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF) { // high surrogate
                        if (pos + 1 < s.size() && s[pos] == '\\' && s[pos + 1] == 'u') {
                            pos += 2;
                            unsigned lo = 0;
                            if (!hex4(lo)) return false;
                            if (lo < 0xDC00 || lo > 0xDFFF)
                                return fail(ErrorCode::Parse, "bad surrogate pair");
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        } else return fail(ErrorCode::Parse, "lone high surrogate");
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        return fail(ErrorCode::Parse, "lone low surrogate");
                    }
                    utf8(out, cp);
                    break;
                }
                default: return fail(ErrorCode::Parse, "bad escape");
            }
        }
        return fail(ErrorCode::Parse, "unterminated string");
    }
    bool number(JsonValue& out) {
        const std::size_t start = pos;
        if (pos < s.size() && s[pos] == '-') ++pos;
        if (pos >= s.size() || !std::isdigit(static_cast<unsigned char>(s[pos])))
            return fail(ErrorCode::Parse, "bad number");
        if (s[pos] == '0') ++pos;
        else while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
        if (pos < s.size() && s[pos] == '.') {
            ++pos;
            if (pos >= s.size() || !std::isdigit(static_cast<unsigned char>(s[pos])))
                return fail(ErrorCode::Parse, "bad fraction");
            while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
        }
        if (pos < s.size() && (s[pos] == 'e' || s[pos] == 'E')) {
            ++pos;
            if (pos < s.size() && (s[pos] == '+' || s[pos] == '-')) ++pos;
            if (pos >= s.size() || !std::isdigit(static_cast<unsigned char>(s[pos])))
                return fail(ErrorCode::Parse, "bad exponent");
            while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
        }
        const double v = std::strtod(s.substr(start, pos - start).c_str(), nullptr);
        if (!std::isfinite(v)) return fail(ErrorCode::Parse, "number out of range");
        out = JsonValue(v);
        return true;
    }
    bool value(JsonValue& out, std::size_t depth) {
        if (depth > kMaxDepth) return fail(ErrorCode::TooDeep, "JSON depth cap");
        if (++nodes > kMaxNodes) return fail(ErrorCode::TooManyNodes, "JSON node cap");
        ws();
        if (pos >= s.size()) return fail(ErrorCode::Parse, "unexpected end");
        const char c = s[pos];
        if (c == '{') {
            ++pos;
            JsonValue::Object obj;
            std::set<std::string> keys;
            if (consume('}')) { out = JsonValue(std::move(obj)); return true; }
            while (true) {
                ws();
                std::string key;
                if (!string(key)) return false;
                if (!keys.insert(key).second)
                    return fail(ErrorCode::Parse, "duplicate object key: " + key);
                if (!consume(':')) return fail(ErrorCode::Parse, "expected ':'");
                JsonValue v;
                if (!value(v, depth + 1)) return false;
                obj.emplace_back(std::move(key), std::move(v));
                if (consume(',')) continue;
                if (consume('}')) break;
                return fail(ErrorCode::Parse, "expected ',' or '}'");
            }
            out = JsonValue(std::move(obj));
            return true;
        }
        if (c == '[') {
            ++pos;
            JsonValue::Array arr;
            if (consume(']')) { out = JsonValue(std::move(arr)); return true; }
            while (true) {
                JsonValue v;
                if (!value(v, depth + 1)) return false;
                arr.push_back(std::move(v));
                if (consume(',')) continue;
                if (consume(']')) break;
                return fail(ErrorCode::Parse, "expected ',' or ']'");
            }
            out = JsonValue(std::move(arr));
            return true;
        }
        if (c == '"') {
            std::string str;
            if (!string(str)) return false;
            out = JsonValue(std::move(str));
            return true;
        }
        if (c == 't') { if (!literal("true")) return false; out = JsonValue(true); return true; }
        if (c == 'f') { if (!literal("false")) return false; out = JsonValue(false); return true; }
        if (c == 'n') { if (!literal("null")) return false; out = JsonValue(); return true; }
        return number(out);
    }
};

std::string dumpString(const std::string& s) {
    std::string out = "\"";
    for (const unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else out += static_cast<char>(c);
        }
    }
    return out + '"';
}
std::string dumpNumber(double v) {
    if (v == std::trunc(v) && std::fabs(v) < 9.0e15)
        return std::to_string(static_cast<long long>(v));
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}

// Normalized identity of an id/reference value; nullopt if not id-like.
std::optional<std::string> idString(const JsonValue& v) {
    if (v.isString()) return v.asString();
    if (v.isNumber() && v.asNumber() == std::trunc(v.asNumber()))
        return std::to_string(static_cast<long long>(v.asNumber()));
    return std::nullopt;
}

const std::set<std::string>& knownSections() {
    static const std::set<std::string> k = {
        "profiles", "fixtures", "groups", "presets", "cues", "sequences",
        "executors", "stageObjects", "effects", "macros", "users", "media",
        "layouts", "views", "timecode", "pages", "universes"};
    return k;
}

// (section,id) -> entity index; fails on duplicate ids.
using Key = std::pair<std::string, std::string>;
Result<std::map<Key, const Entity*>> indexDoc(const ShowDocument& doc) {
    std::map<Key, const Entity*> idx;
    for (const auto& [section, entities] : doc.sections)
        for (const Entity& e : entities)
            if (!idx.emplace(Key{section, e.id}, &e).second)
                return Result<std::map<Key, const Entity*>>::fail(
                    ErrorCode::DuplicateId,
                    "duplicate id " + e.id + " in section " + section);
    return Result<std::map<Key, const Entity*>>::success(std::move(idx));
}

std::vector<FieldChange> fieldDiff(const std::map<std::string, JsonValue>& a,
                                   const std::map<std::string, JsonValue>& b) {
    std::vector<FieldChange> out;
    auto ia = a.begin(), ib = b.begin();
    while (ia != a.end() || ib != b.end()) {
        if (ib == b.end() || (ia != a.end() && ia->first < ib->first)) {
            out.push_back({ia->first, ia->second, std::nullopt}); ++ia;
        } else if (ia == a.end() || ib->first < ia->first) {
            out.push_back({ib->first, std::nullopt, ib->second}); ++ib;
        } else {
            if (ia->second != ib->second)
                out.push_back({ia->first, ia->second, ib->second});
            ++ia; ++ib;
        }
    }
    return out;
}

JsonValue optJson(const std::optional<JsonValue>& v) {
    return v ? *v : JsonValue();
}
JsonValue fieldsJson(const std::map<std::string, JsonValue>& fields) {
    JsonValue::Object obj;
    for (const auto& [k, v] : fields) obj.emplace_back(k, v);
    return JsonValue(std::move(obj));
}
const char* conflictKindName(ConflictKind k) {
    switch (k) {
        case ConflictKind::BothModified: return "both-modified";
        case ConflictKind::DeleteVsModify: return "delete-vs-modify";
        case ConflictKind::AddAdd: return "add-add";
    }
    return "?";
}
} // namespace

// ---------------------------------------------------------------- JsonValue
const JsonValue* JsonValue::find(const std::string& key) const {
    if (!isObject()) return nullptr;
    for (const auto& [k, v] : asObject()) if (k == key) return &v;
    return nullptr;
}
void JsonValue::set(const std::string& key, JsonValue v) {
    if (!isObject()) data_ = Object{};
    for (auto& [k, val] : std::get<Object>(data_))
        if (k == key) { val = std::move(v); return; }
    std::get<Object>(data_).emplace_back(key, std::move(v));
}
void JsonValue::push(JsonValue v) {
    if (!isArray()) data_ = Array{};
    std::get<Array>(data_).push_back(std::move(v));
}
bool JsonValue::operator==(const JsonValue& o) const {
    if (data_.index() != o.data_.index()) return false;
    if (isObject()) {
        if (asObject().size() != o.asObject().size()) return false;
        for (const auto& [k, v] : asObject()) {
            const JsonValue* other = o.find(k);
            if (!other || *other != v) return false;
        }
        return true;
    }
    return data_ == o.data_; // array order matters, scalars exact
}
std::string JsonValue::dump() const {
    if (isNull()) return "null";
    if (isBool()) return asBool() ? "true" : "false";
    if (isNumber()) return dumpNumber(asNumber());
    if (isString()) return dumpString(asString());
    if (isArray()) {
        std::string out = "[";
        bool first = true;
        for (const JsonValue& v : asArray()) {
            if (!first) out += ',';
            first = false;
            out += v.dump();
        }
        return out + ']';
    }
    Object sorted = asObject();
    std::sort(sorted.begin(), sorted.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    std::string out = "{";
    bool first = true;
    for (const auto& [k, v] : sorted) {
        if (!first) out += ',';
        first = false;
        out += dumpString(k) + ':' + v.dump();
    }
    return out + '}';
}

Result<JsonValue> parseJson(const std::string& text) {
    if (text.size() > kMaxInputBytes)
        return Result<JsonValue>::fail(ErrorCode::TooLarge, "input size cap");
    Parser p(text);
    JsonValue v;
    if (!p.value(v, 0)) return Result<JsonValue>::fail(p.error);
    p.ws();
    if (p.pos != text.size())
        return Result<JsonValue>::fail(ErrorCode::Parse, "trailing garbage", p.pos);
    return Result<JsonValue>::success(std::move(v));
}

// -------------------------------------------------------------------- model
std::string Entity::label() const {
    const auto it = fields.find("name");
    return it != fields.end() ? it->second.asString() : std::string{};
}
JsonValue Entity::toJson() const { return fieldsJson(fields); }

void ShowDocument::canonicalize() {
    // Empty section == absent section (canonical form drops it).
    for (auto it = sections.begin(); it != sections.end();)
        it = it->second.empty() ? sections.erase(it) : std::next(it);
    for (auto& [section, entities] : sections) {
        (void)section;
        std::stable_sort(entities.begin(), entities.end(),
                         [](const Entity& a, const Entity& b) { return a.id < b.id; });
    }
}
std::size_t ShowDocument::entityCount() const {
    std::size_t n = 0;
    for (const auto& [section, entities] : sections) { (void)section; n += entities.size(); }
    return n;
}
const Entity* ShowDocument::find(const std::string& section,
                                 const std::string& id) const {
    const auto it = sections.find(section);
    if (it == sections.end()) return nullptr;
    for (const Entity& e : it->second) if (e.id == id) return &e;
    return nullptr;
}
std::string ShowDocument::name() const {
    const auto it = settings.find("name");
    return it != settings.end() ? it->second.asString() : std::string{};
}
bool isKnownSection(const std::string& name) { return knownSections().count(name) > 0; }

Result<ShowDocument> parseShow(const std::string& text) {
    auto parsed = parseJson(text);
    if (!parsed) return Result<ShowDocument>::fail(parsed.error);
    JsonValue root = *parsed.value;
    if (!root.isObject())
        return Result<ShowDocument>::fail(ErrorCode::InvalidDocument,
                                          "show document must be a JSON object");
    // .lumen envelope: {format:"lumen", version, checksum, payload:{...}}
    if (const JsonValue* payload = root.find("payload")) {
        const JsonValue* fmt = root.find("format");
        if (fmt && fmt->asString() == "lumen" && payload->isObject())
            root = *payload;
    }
    ShowDocument doc;
    std::size_t total = 0;
    for (const auto& [key, value] : root.asObject()) {
        const bool known = isKnownSection(key);
        bool entityArray = value.isArray();
        if (entityArray) {
            for (const JsonValue& item : value.asArray())
                if (!item.isObject() || !item.find("id") ||
                    !idString(*item.find("id"))) { entityArray = false; break; }
        }
        if (known && !entityArray)
            return Result<ShowDocument>::fail(
                ErrorCode::InvalidDocument,
                "section " + key + " must be an array of objects with an id");
        if (!entityArray) { doc.settings[key] = value; continue; }
        std::vector<Entity> entities;
        for (const JsonValue& item : value.asArray()) {
            if (++total > kMaxEntities)
                return Result<ShowDocument>::fail(ErrorCode::TooManyNodes,
                                                  "entity cap");
            Entity e;
            e.section = key;
            e.id = *idString(*item.find("id"));
            // Presets are addressed per type in the console model
            // (show2 identity "presets COLOR#1"): keep identity unique.
            if (key == "presets") {
                if (const JsonValue* type = item.find("type"))
                    if (type->isString()) e.id = type->asString() + "#" + e.id;
            }
            for (const auto& [fk, fv] : item.asObject()) e.fields[fk] = fv;
            entities.push_back(std::move(e));
        }
        doc.sections[key] = std::move(entities);
    }
    doc.canonicalize();
    return Result<ShowDocument>::success(std::move(doc));
}

JsonValue documentToJson(const ShowDocument& doc) {
    JsonValue out(JsonValue::Object{});
    for (const auto& [k, v] : doc.settings) out.set(k, v);
    for (const auto& [section, entities] : doc.sections) {
        std::vector<const Entity*> sorted;
        for (const Entity& e : entities) sorted.push_back(&e);
        std::sort(sorted.begin(), sorted.end(),
                  [](const Entity* a, const Entity* b) { return a->id < b->id; });
        JsonValue arr(JsonValue::Array{});
        for (const Entity* e : sorted) arr.push(e->toJson());
        out.set(section, std::move(arr));
    }
    return out;
}
std::string serializeShow(const ShowDocument& doc) {
    return documentToJson(doc).dump();
}

// --------------------------------------------------------------- validation
ValidationReport validateShow(const ShowDocument& doc, bool strictRefs) {
    ValidationReport report;
    std::map<std::string, std::set<std::string>> ids;
    for (const auto& [section, entities] : doc.sections) {
        std::set<std::string> seen;
        for (const Entity& e : entities) {
            if (e.id.empty())
                report.issues.push_back({ValidationIssue::Kind::MissingId,
                                         section, e.id, "", "empty entity id"});
            else if (!seen.insert(e.id).second)
                report.issues.push_back({ValidationIssue::Kind::DuplicateId,
                                         section, e.id, "",
                                         "duplicate id in " + section});
            ids[section].insert(e.id);
        }
    }
    static const std::map<std::string, std::string> refTarget = {
        {"profileId", "profiles"}, {"fixtureId", "fixtures"},
        {"fixtureIds", "fixtures"}, {"presetId", "presets"},
        {"presetIds", "presets"}, {"sequenceId", "sequences"},
        {"activeSequenceId", "sequences"}, {"cueId", "cues"},
        {"executorId", "executors"}, {"groupId", "groups"},
        {"groupIds", "groups"}, {"stageObjectId", "stageObjects"},
        {"macroId", "macros"}, {"effectId", "effects"}};
    auto checkRef = [&](const std::string& section, const std::string& id,
                        const std::string& field, const JsonValue& value) {
        const auto t = refTarget.find(field);
        if (t == refTarget.end()) return;
        if (!strictRefs && doc.sections.count(t->second) == 0) return;
        std::vector<std::string> refs;
        if (value.isArray()) {
            for (const JsonValue& v : value.asArray())
                if (auto r = idString(v)) refs.push_back(*r);
        } else if (auto r = idString(value)) refs.push_back(*r);
        for (const std::string& r : refs) {
            // Preset references may be bare ids while identity is TYPE#id.
            bool found = ids[t->second].count(r) > 0;
            if (!found && t->second == "presets")
                for (const std::string& cand : ids[t->second])
                    if (cand.size() > r.size() &&
                        cand.compare(cand.size() - r.size() - 1,
                                     std::string::npos, "#" + r) == 0)
                        found = true;
            if (!found)
                report.issues.push_back(
                    {ValidationIssue::Kind::DanglingReference, section, id,
                     field, field + " -> missing " + t->second + "#" + r});
        }
    };
    for (const auto& [k, v] : doc.settings) checkRef("settings", "", k, v);
    for (const auto& [section, entities] : doc.sections)
        for (const Entity& e : entities)
            for (const auto& [field, value] : e.fields) {
                checkRef(section, e.id, field, value);
                // Preset/cue per-fixture values: object keys are fixture ids.
                if (field == "values" && value.isObject() &&
                    (section == "presets" || section == "cues") &&
                    (strictRefs || doc.sections.count("fixtures") > 0))
                    for (const auto& [fid, fv] : value.asObject()) {
                        (void)fv;
                        if (ids["fixtures"].count(fid) == 0)
                            report.issues.push_back(
                                {ValidationIssue::Kind::DanglingReference,
                                 section, e.id, field,
                                 "values -> missing fixtures#" + fid});
                    }
            }
    std::sort(report.issues.begin(), report.issues.end(),
              [](const ValidationIssue& a, const ValidationIssue& b) {
                  return std::tie(a.section, a.id, a.field, a.detail) <
                         std::tie(b.section, b.id, b.field, b.detail);
              });
    return report;
}

// --------------------------------------------------------------------- diff
Result<DiffResult> diffShows(const ShowDocument& a, const ShowDocument& b) {
    auto ia = indexDoc(a);
    if (!ia) return Result<DiffResult>::fail(ia.error);
    auto ib = indexDoc(b);
    if (!ib) return Result<DiffResult>::fail(ib.error);
    DiffResult result;
    auto addEntry = [&](DiffEntry e) {
        switch (e.kind) {
            case DiffEntry::Kind::Added: ++result.stats.added; break;
            case DiffEntry::Kind::Removed: ++result.stats.removed; break;
            case DiffEntry::Kind::Changed: ++result.stats.changed; break;
        }
        result.stats.fieldChanges += e.fieldChanges.size();
        ++result.stats.entriesPerSection[e.section];
        result.entries.push_back(std::move(e));
    };
    if (a.settings != b.settings)
        addEntry({DiffEntry::Kind::Changed, "settings", "", "",
                  fieldDiff(a.settings, b.settings)});
    std::set<Key> keys;
    for (const auto& [k, e] : *ia.value) { (void)e; keys.insert(k); }
    for (const auto& [k, e] : *ib.value) { (void)e; keys.insert(k); }
    for (const Key& k : keys) {
        const auto fa = ia.value->find(k), fb = ib.value->find(k);
        if (fa == ia.value->end())
            addEntry({DiffEntry::Kind::Added, k.first, k.second,
                      fb->second->label(), {}});
        else if (fb == ib.value->end())
            addEntry({DiffEntry::Kind::Removed, k.first, k.second,
                      fa->second->label(), {}});
        else if (fa->second->fields != fb->second->fields)
            addEntry({DiffEntry::Kind::Changed, k.first, k.second,
                      fb->second->label(),
                      fieldDiff(fa->second->fields, fb->second->fields)});
        else ++result.stats.unchanged;
    }
    std::sort(result.entries.begin(), result.entries.end(),
              [](const DiffEntry& x, const DiffEntry& y) {
                  return std::tie(x.section, x.id) < std::tie(y.section, y.id);
              });
    return Result<DiffResult>::success(std::move(result));
}

std::string explainDiff(const DiffResult& diff) {
    std::string out;
    for (const DiffEntry& e : diff.entries) {
        const char* sign = e.kind == DiffEntry::Kind::Added ? "+"
                           : e.kind == DiffEntry::Kind::Removed ? "-" : "~";
        out += sign;
        out += ' ' + e.section;
        if (!e.id.empty()) out += '#' + e.id;
        if (!e.label.empty()) out += " \"" + e.label + '"';
        out += '\n';
        for (const FieldChange& f : e.fieldChanges)
            out += "    " + f.field + ": " +
                   (f.oldValue ? f.oldValue->dump() : std::string("<absent>")) +
                   " -> " +
                   (f.newValue ? f.newValue->dump() : std::string("<absent>")) +
                   '\n';
    }
    if (out.empty()) out = "(no differences)\n";
    return out;
}

// -------------------------------------------------------------------- patch
Result<Patch> makePatch(const ShowDocument& from, const ShowDocument& to) {
    auto diff = diffShows(from, to);
    if (!diff) return Result<Patch>::fail(diff.error);
    Patch patch;
    for (const DiffEntry& e : diff.value->entries) {
        if (e.section == "settings") {
            patch.ops.push_back({PatchOp::Kind::SetSettings, "settings", "",
                                 std::nullopt, to.settings});
        } else if (e.kind == DiffEntry::Kind::Removed) {
            patch.ops.push_back({PatchOp::Kind::Remove, e.section, e.id,
                                 std::nullopt, {}});
        } else {
            const Entity* ent = to.find(e.section, e.id);
            patch.ops.push_back({PatchOp::Kind::Upsert, e.section, e.id,
                                 *ent, {}});
        }
    }
    return Result<Patch>::success(std::move(patch));
}

Result<ShowDocument> applyPatch(const ShowDocument& doc, const Patch& patch) {
    ShowDocument out = doc;
    for (const PatchOp& op : patch.ops) {
        switch (op.kind) {
            case PatchOp::Kind::SetSettings:
                out.settings = op.settings;
                break;
            case PatchOp::Kind::Remove: {
                auto& vec = out.sections[op.section];
                const auto before = vec.size();
                vec.erase(std::remove_if(vec.begin(), vec.end(),
                                         [&](const Entity& e) {
                                             return e.id == op.id;
                                         }),
                          vec.end());
                if (vec.size() == before)
                    return Result<ShowDocument>::fail(
                        ErrorCode::InvalidPatch,
                        "remove of missing " + op.section + "#" + op.id);
                if (vec.empty()) out.sections.erase(op.section);
                break;
            }
            case PatchOp::Kind::Upsert: {
                if (!op.entity || op.entity->section != op.section ||
                    op.entity->id != op.id)
                    return Result<ShowDocument>::fail(
                        ErrorCode::InvalidPatch, "malformed upsert op");
                auto& vec = out.sections[op.section];
                bool replaced = false;
                for (Entity& e : vec)
                    if (e.id == op.id) { e = *op.entity; replaced = true; }
                if (!replaced) vec.push_back(*op.entity);
                break;
            }
        }
    }
    out.canonicalize();
    return Result<ShowDocument>::success(std::move(out));
}

JsonValue patchToJson(const Patch& patch) {
    JsonValue ops(JsonValue::Array{});
    for (const PatchOp& op : patch.ops) {
        JsonValue o(JsonValue::Object{});
        o.set("op", JsonValue(op.kind == PatchOp::Kind::Upsert ? "upsert"
                              : op.kind == PatchOp::Kind::Remove ? "remove"
                                                                  : "settings"));
        o.set("section", JsonValue(op.section));
        o.set("id", JsonValue(op.id));
        if (op.entity) o.set("entity", op.entity->toJson());
        if (op.kind == PatchOp::Kind::SetSettings)
            o.set("settings", fieldsJson(op.settings));
        ops.push(std::move(o));
    }
    JsonValue out(JsonValue::Object{});
    out.set("ops", std::move(ops));
    return out;
}

Result<Patch> patchFromJson(const JsonValue& json) {
    const JsonValue* ops = json.find("ops");
    if (!ops || !ops->isArray())
        return Result<Patch>::fail(ErrorCode::InvalidPatch, "patch needs ops[]");
    Patch patch;
    for (const JsonValue& o : ops->asArray()) {
        const std::string kind =
            o.find("op") ? o.find("op")->asString() : std::string{};
        PatchOp op;
        op.section = o.find("section") ? o.find("section")->asString() : "";
        op.id = o.find("id") ? o.find("id")->asString() : "";
        if (kind == "settings") {
            op.kind = PatchOp::Kind::SetSettings;
            const JsonValue* s = o.find("settings");
            if (!s || !s->isObject())
                return Result<Patch>::fail(ErrorCode::InvalidPatch,
                                           "settings op needs object");
            for (const auto& [k, v] : s->asObject()) op.settings[k] = v;
        } else if (kind == "remove") {
            op.kind = PatchOp::Kind::Remove;
        } else if (kind == "upsert") {
            op.kind = PatchOp::Kind::Upsert;
            const JsonValue* ent = o.find("entity");
            if (!ent || !ent->isObject())
                return Result<Patch>::fail(ErrorCode::InvalidPatch,
                                           "upsert op needs entity object");
            Entity e;
            e.section = op.section;
            e.id = op.id;
            for (const auto& [k, v] : ent->asObject()) e.fields[k] = v;
            op.entity = std::move(e);
        } else {
            return Result<Patch>::fail(ErrorCode::InvalidPatch,
                                       "unknown patch op: " + kind);
        }
        patch.ops.push_back(std::move(op));
    }
    return Result<Patch>::success(std::move(patch));
}

// -------------------------------------------------------------------- merge
std::string conflictKey(const std::string& section, const std::string& id,
                        const std::string& field) {
    return section + "/" + id + "/" + field;
}

namespace {
// One mergeable unit: settings (section "settings", id "") or an entity.
struct Unit {
    std::string section;
    std::string id;
    std::optional<std::map<std::string, JsonValue>> base, ours, theirs;
};
std::optional<JsonValue> fieldOf(
    const std::optional<std::map<std::string, JsonValue>>& unit,
    const std::string& field) {
    if (!unit) return std::nullopt;
    const auto it = unit->find(field);
    return it == unit->end() ? std::nullopt
                             : std::optional<JsonValue>(it->second);
}
} // namespace

Result<MergeOutcome> merge3(const ShowDocument& base, const ShowDocument& ours,
                            const ShowDocument& theirs,
                            const MergeOptions& options) {
    auto ib = indexDoc(base);
    if (!ib) return Result<MergeOutcome>::fail(ib.error);
    auto io = indexDoc(ours);
    if (!io) return Result<MergeOutcome>::fail(io.error);
    auto it = indexDoc(theirs);
    if (!it) return Result<MergeOutcome>::fail(it.error);

    std::map<Key, Unit> units;
    units[Key{"settings", ""}] =
        Unit{"settings", "", base.settings, ours.settings, theirs.settings};
    auto collect = [&](const std::map<Key, const Entity*>& idx, int slot) {
        for (const auto& [k, e] : idx) {
            Unit& u = units[k];
            u.section = k.first;
            u.id = k.second;
            (slot == 0 ? u.base : slot == 1 ? u.ours : u.theirs) = e->fields;
        }
    };
    collect(*ib.value, 0);
    collect(*io.value, 1);
    collect(*it.value, 2);

    MergeOutcome outcome;
    ShowDocument merged;

    auto resolve = [&](Conflict& c) -> std::optional<JsonValue> {
        // Returns the winning value (nullopt = absent/deleted).
        switch (options.policy) {
            case MergePolicy::Ours:
                c.resolved = true; c.resolution = "ours"; return c.ours;
            case MergePolicy::Theirs:
                c.resolved = true; c.resolution = "theirs"; return c.theirs;
            case MergePolicy::Manual: {
                const auto m = options.manual.find(
                    conflictKey(c.section, c.id, c.field));
                if (m == options.manual.end()) return c.base; // unresolved
                c.resolved = true;
                switch (m->second.choice) {
                    case ManualResolution::Choice::Ours:
                        c.resolution = "ours"; return c.ours;
                    case ManualResolution::Choice::Theirs:
                        c.resolution = "theirs"; return c.theirs;
                    case ManualResolution::Choice::Base:
                        c.resolution = "base"; return c.base;
                    case ManualResolution::Choice::Custom:
                        c.resolution = "custom";
                        return m->second.custom.isNull()
                                   ? std::nullopt
                                   : std::optional<JsonValue>(m->second.custom);
                }
            }
        }
        return c.base;
    };

    for (const auto& [key, u] : units) {
        (void)key;
        std::optional<std::map<std::string, JsonValue>> result;
        const bool oursChanged = u.ours != u.base;
        const bool theirsChanged = u.theirs != u.base;
        if (!oursChanged && !theirsChanged) {
            result = u.base;
        } else if (oursChanged && !theirsChanged) {
            result = u.ours;
        } else if (!oursChanged && theirsChanged) {
            result = u.theirs;
        } else if (u.ours == u.theirs) {
            result = u.ours; // convergent change (incl. both deleted)
        } else if (!u.ours || !u.theirs) {
            // Delete vs modify (base must exist: one side deleted it).
            Conflict c{ConflictKind::DeleteVsModify, u.section, u.id, "",
                       u.base ? std::optional<JsonValue>(fieldsJson(*u.base))
                              : std::nullopt,
                       u.ours ? std::optional<JsonValue>(fieldsJson(*u.ours))
                              : std::nullopt,
                       u.theirs ? std::optional<JsonValue>(fieldsJson(*u.theirs))
                                : std::nullopt,
                       false, ""};
            const auto winner = resolve(c);
            if (winner && winner->isObject()) {
                std::map<std::string, JsonValue> fields;
                for (const auto& [fk, fv] : winner->asObject()) fields[fk] = fv;
                result = std::move(fields);
            } else if (winner) {
                result = u.base; // custom non-object: keep base, still resolved
            }
            outcome.conflicts.push_back(std::move(c));
        } else {
            // Both present and divergent: field-level three-way merge.
            const bool addAdd = !u.base.has_value();
            std::set<std::string> fields;
            for (const auto* side : {&u.base, &u.ours, &u.theirs})
                if (*side)
                    for (const auto& [fk, fv] : **side) { (void)fv; fields.insert(fk); }
            std::map<std::string, JsonValue> mergedFields;
            bool hadConflict = false;
            for (const std::string& f : fields) {
                const auto bv = fieldOf(u.base, f);
                const auto ov = fieldOf(u.ours, f);
                const auto tv = fieldOf(u.theirs, f);
                std::optional<JsonValue> winner;
                if (ov == tv) winner = ov;
                else if (ov == bv) { winner = tv; ++outcome.stats.autoMergedFields; }
                else if (tv == bv) { winner = ov; ++outcome.stats.autoMergedFields; }
                else {
                    hadConflict = true;
                    Conflict c{addAdd ? ConflictKind::AddAdd
                                      : ConflictKind::BothModified,
                               u.section, u.id, f, bv, ov, tv, false, ""};
                    winner = resolve(c);
                    outcome.conflicts.push_back(std::move(c));
                }
                if (winner) mergedFields[f] = *winner;
            }
            if (!hadConflict) ++outcome.stats.autoMergedEntities;
            result = std::move(mergedFields);
        }
        if (u.section == "settings") {
            merged.settings = result.value_or(
                std::map<std::string, JsonValue>{});
        } else if (result) {
            Entity e;
            e.section = u.section;
            e.id = u.id;
            e.fields = *result;
            merged.sections[u.section].push_back(std::move(e));
        }
    }
    merged.canonicalize();
    std::sort(outcome.conflicts.begin(), outcome.conflicts.end(),
              [](const Conflict& a, const Conflict& b) {
                  return std::tie(a.section, a.id, a.field) <
                         std::tie(b.section, b.id, b.field);
              });
    outcome.stats.conflicts = outcome.conflicts.size();
    outcome.stats.unresolved = static_cast<std::size_t>(std::count_if(
        outcome.conflicts.begin(), outcome.conflicts.end(),
        [](const Conflict& c) { return !c.resolved; }));
    outcome.ok = outcome.stats.unresolved == 0;
    outcome.document = merged;
    outcome.validation = validateShow(merged);

    auto fwd = makePatch(ours, merged);
    if (!fwd) return Result<MergeOutcome>::fail(fwd.error);
    auto inv = makePatch(merged, ours);
    if (!inv) return Result<MergeOutcome>::fail(inv.error);
    outcome.forward = *fwd.value;
    outcome.inverse = *inv.value;
    auto vsOurs = diffShows(ours, merged);
    if (vsOurs) {
        outcome.stats.entitiesAdded = vsOurs.value->stats.added;
        outcome.stats.entitiesRemoved = vsOurs.value->stats.removed;
        outcome.stats.entitiesChanged = vsOurs.value->stats.changed;
    }
    return Result<MergeOutcome>::success(std::move(outcome));
}

std::string explainMerge(const MergeOutcome& outcome) {
    std::string out = "merge " + std::string(outcome.ok ? "ok" : "UNRESOLVED") +
                      ": +" + std::to_string(outcome.stats.entitiesAdded) +
                      " -" + std::to_string(outcome.stats.entitiesRemoved) +
                      " ~" + std::to_string(outcome.stats.entitiesChanged) +
                      ", auto-merged " +
                      std::to_string(outcome.stats.autoMergedEntities) +
                      " entities/" +
                      std::to_string(outcome.stats.autoMergedFields) +
                      " fields, conflicts " +
                      std::to_string(outcome.stats.conflicts) + " (" +
                      std::to_string(outcome.stats.unresolved) +
                      " unresolved)\n";
    for (const Conflict& c : outcome.conflicts)
        out += "  ! " + std::string(conflictKindName(c.kind)) + ' ' +
               c.section + (c.id.empty() ? "" : "#" + c.id) +
               (c.field.empty() ? "" : "." + c.field) + " -> " +
               (c.resolved ? c.resolution : std::string("unresolved")) + '\n';
    return out;
}

// ------------------------------------------------------- JSON result shapes
JsonValue diffToJson(const DiffResult& diff) {
    JsonValue entries(JsonValue::Array{});
    for (const DiffEntry& e : diff.entries) {
        JsonValue o(JsonValue::Object{});
        o.set("kind", JsonValue(e.kind == DiffEntry::Kind::Added ? "added"
                                : e.kind == DiffEntry::Kind::Removed
                                    ? "removed" : "changed"));
        o.set("section", JsonValue(e.section));
        o.set("id", JsonValue(e.id));
        o.set("label", JsonValue(e.label));
        JsonValue fcs(JsonValue::Array{});
        for (const FieldChange& f : e.fieldChanges) {
            JsonValue fo(JsonValue::Object{});
            fo.set("field", JsonValue(f.field));
            fo.set("old", optJson(f.oldValue));
            fo.set("new", optJson(f.newValue));
            fo.set("oldAbsent", JsonValue(!f.oldValue.has_value()));
            fo.set("newAbsent", JsonValue(!f.newValue.has_value()));
            fcs.push(std::move(fo));
        }
        o.set("fieldChanges", std::move(fcs));
        entries.push(std::move(o));
    }
    JsonValue stats(JsonValue::Object{});
    stats.set("added", JsonValue(static_cast<long long>(diff.stats.added)));
    stats.set("removed", JsonValue(static_cast<long long>(diff.stats.removed)));
    stats.set("changed", JsonValue(static_cast<long long>(diff.stats.changed)));
    stats.set("unchanged",
              JsonValue(static_cast<long long>(diff.stats.unchanged)));
    stats.set("fieldChanges",
              JsonValue(static_cast<long long>(diff.stats.fieldChanges)));
    JsonValue out(JsonValue::Object{});
    out.set("entries", std::move(entries));
    out.set("stats", std::move(stats));
    out.set("explain", JsonValue(explainDiff(diff)));
    return out;
}

JsonValue validationToJson(const ValidationReport& report) {
    JsonValue issues(JsonValue::Array{});
    for (const ValidationIssue& i : report.issues) {
        JsonValue o(JsonValue::Object{});
        o.set("kind", JsonValue(i.kind == ValidationIssue::Kind::DuplicateId
                                    ? "duplicate-id"
                                : i.kind == ValidationIssue::Kind::MissingId
                                    ? "missing-id" : "dangling-reference"));
        o.set("section", JsonValue(i.section));
        o.set("id", JsonValue(i.id));
        o.set("field", JsonValue(i.field));
        o.set("detail", JsonValue(i.detail));
        issues.push(std::move(o));
    }
    JsonValue out(JsonValue::Object{});
    out.set("ok", JsonValue(report.ok()));
    out.set("issues", std::move(issues));
    return out;
}

JsonValue mergeToJson(const MergeOutcome& outcome) {
    JsonValue conflicts(JsonValue::Array{});
    for (const Conflict& c : outcome.conflicts) {
        JsonValue o(JsonValue::Object{});
        o.set("kind", JsonValue(conflictKindName(c.kind)));
        o.set("section", JsonValue(c.section));
        o.set("id", JsonValue(c.id));
        o.set("field", JsonValue(c.field));
        o.set("key", JsonValue(conflictKey(c.section, c.id, c.field)));
        o.set("base", optJson(c.base));
        o.set("ours", optJson(c.ours));
        o.set("theirs", optJson(c.theirs));
        o.set("resolved", JsonValue(c.resolved));
        o.set("resolution", JsonValue(c.resolution));
        conflicts.push(std::move(o));
    }
    JsonValue stats(JsonValue::Object{});
    const MergeStats& s = outcome.stats;
    stats.set("entitiesAdded", JsonValue(static_cast<long long>(s.entitiesAdded)));
    stats.set("entitiesRemoved",
              JsonValue(static_cast<long long>(s.entitiesRemoved)));
    stats.set("entitiesChanged",
              JsonValue(static_cast<long long>(s.entitiesChanged)));
    stats.set("autoMergedEntities",
              JsonValue(static_cast<long long>(s.autoMergedEntities)));
    stats.set("autoMergedFields",
              JsonValue(static_cast<long long>(s.autoMergedFields)));
    stats.set("conflicts", JsonValue(static_cast<long long>(s.conflicts)));
    stats.set("unresolved", JsonValue(static_cast<long long>(s.unresolved)));
    JsonValue out(JsonValue::Object{});
    out.set("ok", JsonValue(outcome.ok));
    out.set("document", documentToJson(outcome.document));
    out.set("conflicts", std::move(conflicts));
    out.set("stats", std::move(stats));
    out.set("forwardPatch", patchToJson(outcome.forward));
    out.set("inversePatch", patchToJson(outcome.inverse));
    out.set("validation", validationToJson(outcome.validation));
    out.set("explain", JsonValue(explainMerge(outcome)));
    return out;
}

} // namespace lumen::showdiff

// LUMEN history2 — document model, diff and patch implementation.
#include "lumen/history2/diff.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <set>

namespace lumen::history2 {
namespace {

std::vector<std::string> splitTab(const std::string& line) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (true) {
        const auto pos = line.find('\t', start);
        if (pos == std::string::npos) { out.push_back(line.substr(start)); break; }
        out.push_back(line.substr(start, pos - start));
        start = pos + 1;
    }
    return out;
}

std::vector<std::string> splitLines(const std::string& text) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start < text.size()) {
        const auto pos = text.find('\n', start);
        if (pos == std::string::npos) { out.push_back(text.substr(start)); break; }
        out.push_back(text.substr(start, pos - start));
        start = pos + 1;
    }
    return out;
}

bool ignored(const std::string& field, const DiffOptions& opt) {
    for (const auto& pat : opt.ignoreFields) {
        if (!pat.empty() && pat.back() == '*') {
            if (field.rfind(pat.substr(0, pat.size() - 1), 0) == 0) return true;
        } else if (field == pat) return true;
    }
    return false;
}

std::string jsonEscape(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else out += c;
        }
    }
    return out + "\"";
}

std::string optJson(const std::optional<std::string>& v) {
    return v ? jsonEscape(*v) : std::string("null");
}

void appendEntityLines(std::string& out, const char* tag, const Entity& e) {
    out += tag; out += '\t';
    out += escapeField(e.id); out += '\t';
    out += escapeField(e.kind); out += '\t';
    out += escapeField(e.name); out += '\t';
    out += std::to_string(e.fields.size()); out += '\n';
    for (const auto& [k, v] : e.fields) {
        out += "field\t"; out += escapeField(k); out += '\t';
        out += escapeField(v); out += '\n';
    }
}

// Parse an entity block starting at lines[i] (tag line + field lines).
bool parseEntityLines(const std::vector<std::string>& lines, std::size_t& i,
                      const char* tag, Entity& out, std::string& error) {
    if (i >= lines.size()) { error = "unexpected end in entity block"; return false; }
    const auto parts = splitTab(lines[i]);
    if (parts.size() != 5 || parts[0] != tag) { error = "bad entity line: " + lines[i]; return false; }
    std::size_t count = 0;
    try { count = static_cast<std::size_t>(std::stoull(parts[4])); }
    catch (...) { error = "bad field count"; return false; }
    if (!unescapeField(parts[1], out.id) || !unescapeField(parts[2], out.kind) ||
        !unescapeField(parts[3], out.name)) { error = "bad escape in entity line"; return false; }
    out.fields.clear();
    ++i;
    for (std::size_t f = 0; f < count; ++f, ++i) {
        if (i >= lines.size()) { error = "unexpected end in entity fields"; return false; }
        const auto fp = splitTab(lines[i]);
        std::string k, v;
        if (fp.size() != 3 || fp[0] != "field" || !unescapeField(fp[1], k) ||
            !unescapeField(fp[2], v)) { error = "bad field line: " + lines[i]; return false; }
        out.fields[k] = v;
    }
    return true;
}

std::vector<FieldChange> diffFields(const std::map<std::string, std::string>& a,
                                    const std::map<std::string, std::string>& b,
                                    const DiffOptions& opt) {
    // Both maps are sorted: merge-iterate instead of building a key set.
    std::vector<FieldChange> out;
    auto ia = a.begin(), ib = b.begin();
    while (ia != a.end() || ib != b.end()) {
        if (ib == b.end() || (ia != a.end() && ia->first < ib->first)) {
            if (!ignored(ia->first, opt))
                out.push_back({ia->first, ia->second, std::nullopt});
            ++ia;
        } else if (ia == a.end() || ib->first < ia->first) {
            if (!ignored(ib->first, opt))
                out.push_back({ib->first, std::nullopt, ib->second});
            ++ib;
        } else {
            if (ia->second != ib->second && !ignored(ia->first, opt))
                out.push_back({ia->first, ia->second, ib->second});
            ++ia; ++ib;
        }
    }
    return out;
}

} // namespace

// ------------------------------------------------------------- primitives --
std::string escapeField(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '\t': out += "\\t"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            default: out += c;
        }
    }
    return out;
}

bool unescapeField(const std::string& s, std::string& out) {
    out.clear();
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\') { out += s[i]; continue; }
        if (++i >= s.size()) return false;
        switch (s[i]) {
            case '\\': out += '\\'; break;
            case 't': out += '\t'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            default: return false;
        }
    }
    return true;
}

std::uint32_t crc32(const std::string& data) {
    static std::uint32_t table[256];
    static bool ready = false;
    if (!ready) {
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        ready = true;
    }
    std::uint32_t crc = 0xFFFFFFFFu;
    for (unsigned char c : data) crc = table[(crc ^ c) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

std::uint64_t fnv1a64(const std::string& data) {
    std::uint64_t h = 1469598103934665603ull;
    for (unsigned char c : data) { h ^= c; h *= 1099511628211ull; }
    return h;
}

std::string hex64(std::uint64_t v) {
    char buf[17];
    std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(v));
    return buf;
}
std::string hex32(std::uint32_t v) {
    char buf[9];
    std::snprintf(buf, sizeof buf, "%08x", v);
    return buf;
}

// --------------------------------------------------------------- document --
std::string Document::canonical() const {
    std::string out = "name\t" + escapeField(name) + "\n";
    for (const auto& [k, v] : settings) {
        out += "setting\t"; out += escapeField(k); out += '\t';
        out += escapeField(v); out += '\n';
    }
    for (const auto& [id, e] : entities) appendEntityLines(out, "entity", e);
    return out;
}

std::uint64_t Document::hash() const {
    // Streaming FNV-1a over exactly the canonical() byte sequence, without
    // materialising it (hashing is on the per-commit hot path).
    std::uint64_t h = 1469598103934665603ull;
    auto feed = [&h](const std::string& s) {
        for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; }
    };
    auto feedEscaped = [&feed](const std::string& s) {
        for (char c : s) {
            switch (c) {
                case '\\': feed("\\\\"); break;
                case '\t': feed("\\t"); break;
                case '\n': feed("\\n"); break;
                case '\r': feed("\\r"); break;
                default: feed(std::string(1, c));
            }
        }
    };
    feed("name\t"); feedEscaped(name); feed("\n");
    for (const auto& [k, v] : settings) {
        feed("setting\t"); feedEscaped(k); feed("\t"); feedEscaped(v); feed("\n");
    }
    for (const auto& [id, e] : entities) {
        feed("entity\t"); feedEscaped(e.id); feed("\t"); feedEscaped(e.kind);
        feed("\t"); feedEscaped(e.name); feed("\t");
        feed(std::to_string(e.fields.size())); feed("\n");
        for (const auto& [k, v] : e.fields) {
            feed("field\t"); feedEscaped(k); feed("\t"); feedEscaped(v); feed("\n");
        }
    }
    return h;
}

std::vector<Entity> Document::entitiesOfKind(const std::string& kind) const {
    std::vector<Entity> out;
    for (const auto& [id, e] : entities) if (e.kind == kind) out.push_back(e);
    return out;
}

std::string serializeDocument(const Document& doc) {
    std::string body = "LUMEN-DOC2 1\n" + doc.canonical();
    return body + "crc\t" + hex32(crc32(body)) + "\n";
}

bool parseDocument(const std::string& text, Document& out, std::string& error) {
    const auto lines = splitLines(text);
    if (lines.size() < 3 || lines[0] != "LUMEN-DOC2 1") {
        error = "not a LUMEN-DOC2 document"; return false;
    }
    // CRC line is last non-empty line; CRC covers everything before it.
    std::size_t crcLine = lines.size();
    while (crcLine > 0 && lines[crcLine - 1].empty()) --crcLine;
    if (crcLine == 0) { error = "empty document"; return false; }
    --crcLine;
    const auto cp = splitTab(lines[crcLine]);
    if (cp.size() != 2 || cp[0] != "crc") { error = "missing crc line"; return false; }
    std::string body;
    for (std::size_t i = 0; i < crcLine; ++i) { body += lines[i]; body += '\n'; }
    if (hex32(crc32(body)) != cp[1]) { error = "crc mismatch (corrupt document)"; return false; }

    Document doc;
    std::size_t i = 1;
    bool sawName = false;
    while (i < crcLine) {
        const auto parts = splitTab(lines[i]);
        if (parts.empty()) { error = "blank line in document"; return false; }
        if (parts[0] == "name" && parts.size() == 2) {
            if (!unescapeField(parts[1], doc.name)) { error = "bad name escape"; return false; }
            sawName = true; ++i;
        } else if (parts[0] == "setting" && parts.size() == 3) {
            std::string k, v;
            if (!unescapeField(parts[1], k) || !unescapeField(parts[2], v)) {
                error = "bad setting escape"; return false;
            }
            doc.settings[k] = v; ++i;
        } else if (parts[0] == "entity") {
            Entity e;
            if (!parseEntityLines(lines, i, "entity", e, error)) return false;
            if (e.id.empty()) { error = "entity with empty id"; return false; }
            if (!doc.entities.emplace(e.id, e).second) {
                error = "duplicate entity id: " + e.id; return false;
            }
        } else { error = "unknown document line: " + lines[i]; return false; }
    }
    if (!sawName) { error = "document has no name line"; return false; }
    out = std::move(doc);
    return true;
}

// ------------------------------------------------------------------- diff --
DocumentDiff diffDocuments(const Document& before, const Document& after,
                           const DiffOptions& options) {
    DocumentDiff d;
    if (before.name != after.name) { d.nameBefore = before.name; d.nameAfter = after.name; }
    if (!options.ignoreSettings)
        d.settingChanges = diffFields(before.settings, after.settings, options);

    auto ib = before.entities.begin(), ia = after.entities.begin();
    while (ib != before.entities.end() || ia != after.entities.end()) {
        if (ib == before.entities.end() ||
            (ia != after.entities.end() && ia->first < ib->first)) {
            d.entityChanges.push_back({ia->first, ia->second.kind,
                                       EntityChangeKind::Added, std::nullopt,
                                       ia->second, {}});
            ++ia;
            continue;
        }
        if (ia == after.entities.end() || ib->first < ia->first) {
            d.entityChanges.push_back({ib->first, ib->second.kind,
                                       EntityChangeKind::Removed, ib->second,
                                       std::nullopt, {}});
            ++ib;
            continue;
        }
        const std::string& id = ib->first;
        if (!(ib->second == ia->second)) {
            EntityChange c{id, ia->second.kind, EntityChangeKind::Modified,
                           ib->second, ia->second, {}};
            if (ib->second.name != ia->second.name)
                c.fieldChanges.push_back({"@name", ib->second.name, ia->second.name});
            if (ib->second.kind != ia->second.kind)
                c.fieldChanges.push_back({"@kind", ib->second.kind, ia->second.kind});
            auto fc = diffFields(ib->second.fields, ia->second.fields, options);
            c.fieldChanges.insert(c.fieldChanges.end(), fc.begin(), fc.end());
            // A change confined to ignored fields is not a change at all,
            // but keep the stored before/after honest if anything remains.
            if (!c.fieldChanges.empty()) d.entityChanges.push_back(std::move(c));
        }
        ++ib; ++ia;
    }
    return d;
}

std::size_t DocumentDiff::addedCount() const {
    return static_cast<std::size_t>(std::count_if(entityChanges.begin(), entityChanges.end(),
        [](const EntityChange& c) { return c.change == EntityChangeKind::Added; }));
}
std::size_t DocumentDiff::removedCount() const {
    return static_cast<std::size_t>(std::count_if(entityChanges.begin(), entityChanges.end(),
        [](const EntityChange& c) { return c.change == EntityChangeKind::Removed; }));
}
std::size_t DocumentDiff::modifiedCount() const {
    return static_cast<std::size_t>(std::count_if(entityChanges.begin(), entityChanges.end(),
        [](const EntityChange& c) { return c.change == EntityChangeKind::Modified; }));
}
std::size_t DocumentDiff::fieldChangeCount() const {
    std::size_t n = settingChanges.size();
    for (const auto& c : entityChanges) n += c.fieldChanges.size();
    return n;
}

std::string DocumentDiff::summary() const {
    if (empty()) return "no changes";
    std::map<std::string, std::array<std::size_t, 3>> byKind; // add/rem/mod
    for (const auto& c : entityChanges) {
        auto& a = byKind[c.kind.empty() ? "entity" : c.kind];
        a[c.change == EntityChangeKind::Added ? 0 :
          c.change == EntityChangeKind::Removed ? 1 : 2]++;
    }
    std::vector<std::string> parts;
    const char* verbs[3] = {"added", "removed", "changed"};
    for (const auto& [kind, a] : byKind)
        for (int i = 0; i < 3; ++i)
            if (a[i]) parts.push_back(std::to_string(a[i]) + " " + kind +
                                      (a[i] == 1 ? " " : "s ") + verbs[i]);
    if (!settingChanges.empty())
        parts.push_back(std::to_string(settingChanges.size()) + " setting" +
                        (settingChanges.size() == 1 ? "" : "s") + " changed");
    if (nameAfter) parts.push_back("show renamed");
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i) out += ", ";
        out += parts[i];
    }
    return out;
}

std::vector<std::string> DocumentDiff::lines(std::size_t maxLines) const {
    std::vector<std::string> out;
    auto push = [&](std::string s) {
        if (out.size() < maxLines) out.push_back(std::move(s));
    };
    if (nameAfter) push("~ show name: \"" + *nameBefore + "\" -> \"" + *nameAfter + "\"");
    for (const auto& c : settingChanges)
        push("~ setting " + c.field + ": " + (c.before ? *c.before : std::string("(unset)")) +
             " -> " + (c.after ? *c.after : std::string("(unset)")));
    for (const auto& c : entityChanges) {
        if (c.change == EntityChangeKind::Added)
            push("+ " + c.kind + " " + c.id + " \"" + (c.after ? c.after->name : "") + "\"");
        else if (c.change == EntityChangeKind::Removed)
            push("- " + c.kind + " " + c.id + " \"" + (c.before ? c.before->name : "") + "\"");
        else {
            push("~ " + c.kind + " " + c.id + " \"" + (c.after ? c.after->name : "") + "\"");
            for (const auto& f : c.fieldChanges)
                push("    " + f.field + ": " + (f.before ? *f.before : std::string("(unset)")) +
                     " -> " + (f.after ? *f.after : std::string("(unset)")));
        }
    }
    if (out.size() >= maxLines && maxLines > 0) out.push_back("... (truncated)");
    return out;
}

std::string DocumentDiff::toJson() const {
    std::string out = "{\"summary\":" + jsonEscape(summary());
    out += ",\"added\":" + std::to_string(addedCount());
    out += ",\"removed\":" + std::to_string(removedCount());
    out += ",\"modified\":" + std::to_string(modifiedCount());
    out += ",\"settings\":[";
    bool first = true;
    for (const auto& c : settingChanges) {
        if (!first) out += ",";
        first = false;
        out += "{\"field\":" + jsonEscape(c.field) + ",\"before\":" + optJson(c.before) +
               ",\"after\":" + optJson(c.after) + "}";
    }
    out += "],\"entities\":[";
    first = true;
    for (const auto& c : entityChanges) {
        if (!first) out += ",";
        first = false;
        out += "{\"id\":" + jsonEscape(c.id) + ",\"kind\":" + jsonEscape(c.kind) +
               ",\"change\":\"" +
               (c.change == EntityChangeKind::Added ? "added" :
                c.change == EntityChangeKind::Removed ? "removed" : "modified") +
               "\",\"fields\":[";
        bool ff = true;
        for (const auto& f : c.fieldChanges) {
            if (!ff) out += ",";
            ff = false;
            out += "{\"field\":" + jsonEscape(f.field) + ",\"before\":" + optJson(f.before) +
                   ",\"after\":" + optJson(f.after) + "}";
        }
        out += "]}";
    }
    return out + "]}";
}

PatchResult applyPatch(Document& doc, const DocumentDiff& patch, bool strict) {
    Document work = doc; // atomic: a failed patch changes nothing
    if (patch.nameAfter) {
        if (strict && patch.nameBefore && work.name != *patch.nameBefore)
            return {false, "patch base mismatch: show name"};
        work.name = *patch.nameAfter;
    }
    for (const auto& c : patch.settingChanges) {
        const auto it = work.settings.find(c.field);
        const std::optional<std::string> cur =
            it == work.settings.end() ? std::nullopt : std::optional<std::string>(it->second);
        if (strict && cur != c.before)
            return {false, "patch base mismatch: setting " + c.field};
        if (c.after) work.settings[c.field] = *c.after;
        else work.settings.erase(c.field);
    }
    for (const auto& c : patch.entityChanges) {
        const auto it = work.entities.find(c.id);
        switch (c.change) {
            case EntityChangeKind::Added:
                if (!c.after) return {false, "added change without entity: " + c.id};
                if (strict && it != work.entities.end())
                    return {false, "patch base mismatch: " + c.id + " already exists"};
                work.entities[c.id] = *c.after;
                break;
            case EntityChangeKind::Removed:
                if (strict && (it == work.entities.end() || !(it->second == *c.before)))
                    return {false, "patch base mismatch: removing " + c.id};
                work.entities.erase(c.id);
                break;
            case EntityChangeKind::Modified:
                if (!c.after) return {false, "modified change without entity: " + c.id};
                if (strict && (it == work.entities.end() || !(it->second == *c.before)))
                    return {false, "patch base mismatch: modifying " + c.id};
                work.entities[c.id] = *c.after;
                break;
        }
    }
    doc = std::move(work);
    return {true, {}};
}

DocumentDiff invertPatch(const DocumentDiff& patch) {
    DocumentDiff inv;
    inv.nameBefore = patch.nameAfter;
    inv.nameAfter = patch.nameBefore;
    for (const auto& c : patch.settingChanges)
        inv.settingChanges.push_back({c.field, c.after, c.before});
    for (const auto& c : patch.entityChanges) {
        EntityChange r;
        r.id = c.id; r.kind = c.kind;
        r.change = c.change == EntityChangeKind::Added ? EntityChangeKind::Removed :
                   c.change == EntityChangeKind::Removed ? EntityChangeKind::Added :
                                                           EntityChangeKind::Modified;
        r.before = c.after; r.after = c.before;
        for (const auto& f : c.fieldChanges)
            r.fieldChanges.push_back({f.field, f.after, f.before});
        inv.entityChanges.push_back(std::move(r));
    }
    return inv;
}

double similarity(const Document& a, const Document& b) {
    std::set<std::string> ids, keys;
    for (const auto& [id, e] : a.entities) ids.insert(id);
    for (const auto& [id, e] : b.entities) ids.insert(id);
    for (const auto& [k, v] : a.settings) keys.insert(k);
    for (const auto& [k, v] : b.settings) keys.insert(k);
    const double total = static_cast<double>(ids.size() + keys.size() + 1);
    double matched = (a.name == b.name) ? 1.0 : 0.0;
    for (const auto& id : ids) {
        const auto ia = a.entities.find(id), ib = b.entities.find(id);
        if (ia == a.entities.end() || ib == b.entities.end()) continue;
        if (ia->second == ib->second) { matched += 1.0; continue; }
        // Partial credit: fraction of name/kind/fields that still match.
        std::set<std::string> fields;
        for (const auto& [k, v] : ia->second.fields) fields.insert(k);
        for (const auto& [k, v] : ib->second.fields) fields.insert(k);
        double same = (ia->second.name == ib->second.name ? 1.0 : 0.0) +
                      (ia->second.kind == ib->second.kind ? 1.0 : 0.0);
        for (const auto& f : fields) {
            const auto fa = ia->second.fields.find(f), fb = ib->second.fields.find(f);
            if (fa != ia->second.fields.end() && fb != ib->second.fields.end() &&
                fa->second == fb->second)
                same += 1.0;
        }
        matched += same / static_cast<double>(fields.size() + 2);
    }
    for (const auto& k : keys) {
        const auto ia = a.settings.find(k), ib = b.settings.find(k);
        if (ia != a.settings.end() && ib != b.settings.end() && ia->second == ib->second)
            matched += 1.0;
    }
    return total > 0 ? matched / total : 1.0;
}

// ------------------------------------------------------------ patch text ---
namespace {
void appendOpt(std::string& out, const std::optional<std::string>& v) {
    out += '\t'; out += v ? '1' : '0'; out += '\t';
    if (v) out += escapeField(*v);
}
bool parseOpt(const std::vector<std::string>& p, std::size_t i,
              std::optional<std::string>& v) {
    if (i + 1 >= p.size()) return false;
    if (p[i] == "0") { v = std::nullopt; return true; }
    if (p[i] != "1") return false;
    std::string s;
    if (!unescapeField(p[i + 1], s)) return false;
    v = s;
    return true;
}
} // namespace

std::string serializePatch(const DocumentDiff& patch) {
    std::string out = "PATCH2 1\n";
    if (patch.nameAfter) {
        out += "name"; appendOpt(out, patch.nameBefore); appendOpt(out, patch.nameAfter);
        out += '\n';
    }
    for (const auto& c : patch.settingChanges) {
        out += "setting\t"; out += escapeField(c.field);
        appendOpt(out, c.before); appendOpt(out, c.after); out += '\n';
    }
    for (const auto& c : patch.entityChanges) {
        out += "change\t"; out += escapeField(c.id); out += '\t';
        out += escapeField(c.kind); out += '\t';
        out += c.change == EntityChangeKind::Added ? 'A' :
               c.change == EntityChangeKind::Removed ? 'R' : 'M';
        out += '\n';
        if (c.before) appendEntityLines(out, "before", *c.before);
        if (c.after) appendEntityLines(out, "after", *c.after);
        for (const auto& f : c.fieldChanges) {
            out += "fc\t"; out += escapeField(f.field);
            appendOpt(out, f.before); appendOpt(out, f.after); out += '\n';
        }
    }
    out += "end\n";
    return out;
}

bool parsePatch(const std::string& text, DocumentDiff& out, std::string& error) {
    const auto lines = splitLines(text);
    if (lines.empty() || lines[0] != "PATCH2 1") { error = "not a PATCH2 patch"; return false; }
    DocumentDiff d;
    std::size_t i = 1;
    while (i < lines.size()) {
        const auto p = splitTab(lines[i]);
        if (p.empty()) { error = "blank line in patch"; return false; }
        if (p[0] == "end") { out = std::move(d); return true; }
        if (p[0] == "name") {
            if (p.size() != 5 || !parseOpt(p, 1, d.nameBefore) || !parseOpt(p, 3, d.nameAfter)) {
                error = "bad patch name line"; return false;
            }
            ++i;
        } else if (p[0] == "setting") {
            FieldChange c;
            if (p.size() != 6 || !unescapeField(p[1], c.field) ||
                !parseOpt(p, 2, c.before) || !parseOpt(p, 4, c.after)) {
                error = "bad patch setting line"; return false;
            }
            d.settingChanges.push_back(std::move(c)); ++i;
        } else if (p[0] == "change") {
            EntityChange c;
            if (p.size() != 4 || !unescapeField(p[1], c.id) || !unescapeField(p[2], c.kind)) {
                error = "bad patch change line"; return false;
            }
            c.change = p[3] == "A" ? EntityChangeKind::Added :
                       p[3] == "R" ? EntityChangeKind::Removed : EntityChangeKind::Modified;
            if (p[3] != "A" && p[3] != "R" && p[3] != "M") {
                error = "bad patch change kind"; return false;
            }
            ++i;
            if (i < lines.size() && splitTab(lines[i])[0] == "before") {
                Entity e;
                if (!parseEntityLines(lines, i, "before", e, error)) return false;
                c.before = e;
            }
            if (i < lines.size() && splitTab(lines[i])[0] == "after") {
                Entity e;
                if (!parseEntityLines(lines, i, "after", e, error)) return false;
                c.after = e;
            }
            while (i < lines.size() && splitTab(lines[i])[0] == "fc") {
                const auto fp = splitTab(lines[i]);
                FieldChange f;
                if (fp.size() != 6 || !unescapeField(fp[1], f.field) ||
                    !parseOpt(fp, 2, f.before) || !parseOpt(fp, 4, f.after)) {
                    error = "bad patch field-change line"; return false;
                }
                c.fieldChanges.push_back(std::move(f)); ++i;
            }
            d.entityChanges.push_back(std::move(c));
        } else { error = "unknown patch line: " + lines[i]; return false; }
    }
    error = "patch missing end line";
    return false;
}

} // namespace lumen::history2

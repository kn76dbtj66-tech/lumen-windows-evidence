// Cmddata adoption in ShowEngine (S10.91 profile).
// Declared inert command-library layer: profile records are
// copied by identity (profile:default, command:name,
// macro:name, preset:name, template:name) into the live
// library only through the explicit session below. Command/
// macro/preset/template lines are static text: nothing is
// rendered or executed, expanded/rendered text is preview
// only, credential-like text is refused at commit, and
// cue/playback/programmer/output are untouched. TX OFF.
#include "lumen/engine/show_engine.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <exception>
#include <map>
#include <set>
#include <utility>

namespace lumen::engine {
namespace {

std::string trim(const std::string& text) {
    const std::size_t b = text.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    const std::size_t e = text.find_last_not_of(" \t\r\n");
    return text.substr(b, e - b + 1);
}
bool validUtf8(const std::string& text) {
    std::size_t i = 0;
    while (i < text.size()) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c < 0x80) { ++i; continue; }
        std::size_t extra = 0;
        std::uint32_t cp = 0;
        if ((c & 0xE0) == 0xC0) { extra = 1; cp = c & 0x1F; }
        else if ((c & 0xF0) == 0xE0) { extra = 2; cp = c & 0x0F; }
        else if ((c & 0xF8) == 0xF0) { extra = 3; cp = c & 0x07; }
        else return false;
        if (i + extra >= text.size()) return false;
        for (std::size_t k = 1; k <= extra; ++k) {
            const auto cc = static_cast<unsigned char>(text[i + k]);
            if ((cc & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (cc & 0x3F);
        }
        if ((extra == 1 && cp < 0x80) || (extra == 2 && cp < 0x800) ||
            (extra == 3 && cp < 0x10000) || cp > 0x10FFFF ||
            (cp >= 0xD800 && cp <= 0xDFFF))
            return false;
        i += extra + 1;
    }
    return true;
}
bool validText(const std::string& text, std::size_t cap,
               bool allowEmpty = false, bool allowNewline = false) {
    if (text.size() > cap || (!allowEmpty && text.empty()) ||
        !validUtf8(text))
        return false;
    for (const unsigned char c : text) {
        if (allowNewline && (c == '\n' || c == '\t')) continue;
        if (c < 0x20 || c == 0x7f) return false;
    }
    return true;
}
// No credential may enter the library: command text is the
// classic place a token/password would be pasted, and the
// snapshot/export would then carry it. Refuse credential-
// like markers (declared false positives: the words
// password/credential/bearer/private key anywhere).
bool credentialLike(const std::string& text) {
    std::string lower;
    lower.reserve(text.size());
    for (const unsigned char c : text)
        lower += static_cast<char>(std::tolower(c));
    static const char* markers[] = {
        "password", "passwd", "credential", "secret=", "secret:",
        "token=", "token:", "api_key", "apikey", "api-key",
        "authorization:", "bearer ", "private key", "iban"};
    for (const char* marker : markers)
        if (lower.find(marker) != std::string::npos) return true;
    const std::size_t scheme = lower.find("://");
    if (scheme != std::string::npos) {
        const std::size_t at = lower.find('@', scheme + 3);
        const std::size_t slash = lower.find('/', scheme + 3);
        if (at != std::string::npos &&
            (slash == std::string::npos || at < slash))
            return true;  // url with embedded userinfo
    }
    return false;
}
bool cleanText(const std::string& text, std::size_t cap,
               bool allowEmpty = false, bool allowNewline = false) {
    return validText(text, cap, allowEmpty, allowNewline) &&
           !credentialLike(text);
}
template <typename Item>
bool cleanMeta(const Item& item) {
    if (!cleanText(item.description, 512, true) ||
        !cleanText(item.note, 512, true))
        return false;
    for (const std::string& tag : item.tags)
        if (!cleanText(tag, 64)) return false;
    return true;
}
// Canonical library: engine caps + text/credential guards +
// exact core codec round-trip (validates names, duplicates,
// shared command/macro names, script lines, tags, registry
// order, safety row noExecute/txOff) + Registry construction.
bool canonicalLibrary(cmddata::Profile& library) {
    if (library.commands.size() > 256 ||
        library.macros.size() > 256 ||
        library.presets.size() > 256 ||
        library.templates.size() > 256)
        return false;
    std::size_t lines = 0;
    for (const auto& e : library.commands)
        if (!cleanMeta(e)) return false;
    for (const auto& e : library.macros) {
        if (!cleanMeta(e)) return false;
        lines += e.lines.size();
        for (const std::string& line : e.lines)
            if (!cleanText(line, 1024)) return false;
    }
    for (const auto& e : library.presets) {
        if (!cleanMeta(e)) return false;
        lines += e.lines.size();
        for (const std::string& line : e.lines)
            if (!cleanText(line, 1024)) return false;
    }
    for (const auto& e : library.templates)
        if (!cleanMeta(e) || !cleanText(e.body, 2048, false, true))
            return false;
    if (lines > 4096) return false;
    try {
        const std::string codec = cmddata::export_catalog(library);
        if (codec.size() > 512 * 1024) return false;
        cmddata::Profile restored = cmddata::import_catalog(codec);
        if (cmddata::export_catalog(restored) != codec)
            return false;
        (void)cmddata::Registry(restored);
        library = std::move(restored);
    } catch (const std::exception&) {
        return false;
    }
    return true;
}
bool canonicalSearch(CmddataSavedSearch& search) {
    search.text = trim(search.text);
    std::vector<std::string> tags;
    for (const std::string& tag : search.tags) {
        const std::string value = trim(tag);
        if (!value.empty()) tags.push_back(value);
    }
    try {
        search.tags = cmddata::normalize_tags(tags);
    } catch (const std::exception&) {
        return false;
    }
    return cleanText(search.text, 128, true) &&
           search.kindIdx >= -1 && search.kindIdx <= 3 &&
           search.sortIdx >= 0 && search.sortIdx <= 4;
}
bool canonicalProfile(CmddataProfile& profile) {
    profile.id = trim(profile.id);
    profile.name = trim(profile.name);
    if (!validText(profile.id, 64) ||
        !validText(profile.name, 128) ||
        profile.savedSearches.size() > 64 ||
        profile.teach.accepted > 1000000000u ||
        profile.teach.rejected > 1000000000u ||
        profile.teach.edited > 1000000000u ||
        profile.teach.rejected_signatures.size() > 64 ||
        !canonicalLibrary(profile.library))
        return false;
    std::set<std::string> signatures;
    for (std::string& sig : profile.teach.rejected_signatures) {
        sig = trim(sig);
        if (!cleanText(sig, 512) || !signatures.insert(sig).second)
            return false;
    }
    std::map<std::string, CmddataSavedSearch> searches;
    for (const auto& entry : profile.savedSearches) {
        const std::string name = trim(entry.first);
        CmddataSavedSearch search = entry.second;
        if (!cleanText(name, 64) || !canonicalSearch(search) ||
            !searches.emplace(name, search).second)
            return false;
    }
    profile.savedSearches = std::move(searches);
    return true;
}
std::string esc(const std::string& v) {
    std::string out;
    for (const char c : v) {
        switch (c) {
            case '%': out += "%25"; break;
            case ' ': out += "%20"; break;
            case '\n': out += "%0A"; break;
            case '\t': out += "%09"; break;
            case '\r': out += "%0D"; break;
            default: out += c;
        }
    }
    return out;
}
bool unesc(const std::string& v, std::string& out) {
    out.clear();
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v[i] != '%') { out += v[i]; continue; }
        if (i + 2 >= v.size()) return false;
        auto hex = [](char c) {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return -1;
        };
        const int hi = hex(v[i + 1]), lo = hex(v[i + 2]);
        if (hi < 0 || lo < 0) return false;
        out += static_cast<char>((hi << 4) | lo);
        i += 2;
    }
    return true;
}
std::vector<std::string> split(const std::string& line, char sep) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (true) {
        const std::size_t at = line.find(sep, start);
        if (at == std::string::npos) {
            out.push_back(line.substr(start));
            break;
        }
        out.push_back(line.substr(start, at - start));
        start = at + 1;
    }
    return out;
}
bool parseCount(const std::string& text, std::size_t& out) {
    if (text.empty() || text.size() > 10) return false;
    std::size_t value = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') return false;
        value = value * 10 + static_cast<std::size_t>(c - '0');
    }
    out = value;
    return true;
}
std::string jsonEscape(const std::string& s) {
    std::string out;
    for (const char c : s) {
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
    return out;
}
std::string quoted(const std::string& s) {
    return "\"" + jsonEscape(s) + "\"";
}
std::string joinList(const std::vector<std::string>& items,
                     const char* sep = ",") {
    std::string out;
    for (const std::string& item : items) {
        if (!out.empty()) out += sep;
        out += item;
    }
    return out;
}
// Length-prefixed field: exact record comparison, no
// separator collisions from arbitrary line text.
std::string field(const std::string& v) {
    return std::to_string(v.size()) + ":" + v;
}
template <typename Item>
std::string metaRecord(const char* kind, const Item& e,
                       std::size_t order) {
    return std::string(kind) + "\t" + field(e.name) + "\t" +
           field(e.description) + "\t" + field(joinList(e.tags)) +
           "\t" + field(e.note) + "\t" + (e.locked ? "1" : "0") +
           "\t" + (e.favorite ? "1" : "0") + "\t" +
           std::to_string(order);
}
std::string linesRecord(const std::vector<std::string>& lines) {
    std::string out = std::to_string(lines.size());
    for (const std::string& line : lines) out += "\t" + field(line);
    return out;
}
struct RecordInfo {
    std::string kind, id, name, record;
    bool locked = false;
};
std::vector<RecordInfo> recordsOf(const cmddata::Profile& library) {
    std::vector<RecordInfo> out;
    const std::vector<std::string> order =
        cmddata::registry_order(library);
    out.push_back({"profile", "default", library.name,
                   "profile\t" + field(library.name) + "\t" +
                       field(joinList(order)),
                   false});
    for (std::size_t i = 0; i < order.size(); ++i) {
        const std::size_t colon = order[i].find(':');
        const std::string kind = order[i].substr(0, colon);
        const std::string name = order[i].substr(colon + 1);
        if (kind == "command")
            for (const auto& e : library.commands)
                if (e.name == name)
                    out.push_back({kind, name, name,
                                   metaRecord("command", e, i),
                                   e.locked});
        if (kind == "macro")
            for (const auto& e : library.macros)
                if (e.name == name)
                    out.push_back({kind, name, name,
                                   metaRecord("macro", e, i) +
                                       "\t" + linesRecord(e.lines),
                                   e.locked});
        if (kind == "preset")
            for (const auto& e : library.presets)
                if (e.name == name)
                    out.push_back({kind, name, name,
                                   metaRecord("preset", e, i) +
                                       "\t" + linesRecord(e.lines),
                                   e.locked});
        if (kind == "template")
            for (const auto& e : library.templates)
                if (e.name == name)
                    out.push_back({kind, name, name,
                                   metaRecord("template", e, i) +
                                       "\t" + field(e.body),
                                   e.locked});
    }
    return out;
}
std::string encodeSnapshot(const CmddataProfile& profile,
                           const cmddata::Profile& live) {
    const std::string codec =
        cmddata::export_catalog(profile.library);
    const std::string liveCodec = cmddata::export_catalog(live);
    std::string out = "LUMEN-CMDDATA-UI/1\nP\t" + esc(profile.id) +
                      "\t" + esc(profile.name) + "\n";
    out += "profile " + std::to_string(codec.size()) + "\n" + codec;
    out += "live " + std::to_string(liveCodec.size()) + "\n" +
           liveCodec;
    out += "teach\t" + std::to_string(profile.teach.accepted) +
           "\t" + std::to_string(profile.teach.rejected) + "\t" +
           std::to_string(profile.teach.edited) + "\n";
    for (const std::string& sig :
         profile.teach.rejected_signatures)
        out += "rejected-signature\t" + esc(sig) + "\n";
    for (const auto& [name, search] : profile.savedSearches) {
        out += "saved-search\t" + esc(name) + "\t" +
               esc(search.text) + "\t" +
               std::to_string(search.kindIdx + 1) + "\t" +
               std::to_string(search.sortIdx) + "\t" +
               (search.favoritesOnly ? "1" : "0") + "\t" +
               (search.lockedOnly ? "1" : "0") + "\t" +
               std::to_string(search.tags.size());
        for (const std::string& tag : search.tags)
            out += "\t" + esc(tag);
        out += "\n";
    }
    out += "end\n";
    return out;
}
// Strip core x-teach/x-search snapshot records (bridge core
// snapshot format) off a catalog import, strictly.
bool stripRecords(const std::string& data, std::string& catalog,
                  bool& haveRecords, cmddata::TeachFeedback& teach,
                  std::map<std::string, CmddataSavedSearch>& saved) {
    haveRecords = false;
    catalog.clear();
    bool haveTeach = false;
    const std::vector<std::string> lines = split(data, '\n');
    for (std::size_t li = 0; li < lines.size(); ++li) {
        const std::string& line = lines[li];
        if (li + 1 == lines.size() && line.empty()) break;
        if (line.rfind("x-teach\t", 0) == 0) {
            const auto f = split(line, '\t');
            std::size_t a = 0, r = 0, e = 0, count = 0;
            if (haveTeach || f.size() < 5 ||
                !parseCount(f[1], a) || !parseCount(f[2], r) ||
                !parseCount(f[3], e) || !parseCount(f[4], count) ||
                f.size() != 5 + count)
                return false;
            teach.accepted = a;
            teach.rejected = r;
            teach.edited = e;
            teach.rejected_signatures.clear();
            for (std::size_t i = 0; i < count; ++i) {
                std::string sig;
                if (!unesc(f[5 + i], sig)) return false;
                teach.rejected_signatures.push_back(sig);
            }
            haveTeach = true;
            haveRecords = true;
        } else if (line.rfind("x-search\t", 0) == 0) {
            // Core order: name,text,kind_idx(-1..3),sort_idx,
            // tags_csv,favorites,locked.
            const auto f = split(line, '\t');
            if (f.size() != 8) return false;
            std::string name, tagsCsv;
            CmddataSavedSearch search;
            std::size_t sort = 0;
            int kind = -2;
            if (f[3] == "-1") kind = -1;
            else {
                std::size_t k = 0;
                if (parseCount(f[3], k) && k <= 3)
                    kind = static_cast<int>(k);
            }
            if (!unesc(f[1], name) || !unesc(f[2], search.text) ||
                kind < -1 || !parseCount(f[4], sort) || sort > 4 ||
                !unesc(f[5], tagsCsv) ||
                (f[6] != "0" && f[6] != "1") ||
                (f[7] != "0" && f[7] != "1"))
                return false;
            search.kindIdx = kind;
            search.sortIdx = static_cast<int>(sort);
            if (!tagsCsv.empty()) search.tags = split(tagsCsv, ',');
            search.favoritesOnly = f[6] == "1";
            search.lockedOnly = f[7] == "1";
            if (!saved.emplace(name, search).second) return false;
            haveRecords = true;
        } else {
            catalog += line;
            catalog += "\n";
        }
    }
    if (haveRecords && !haveTeach) {
        // Searches without teach: keep caller teach by
        // signalling through empty counters is wrong; treat
        // as malformed snapshot (core always writes teach).
        return false;
    }
    return true;
}
}  // namespace

std::string ShowEngine::cmddataSnapshotEncode() const {
    return encodeSnapshot(cmddataProfile_, cmddataLive_);
}
bool ShowEngine::cmddataSnapshotDecode(
    const std::string& text, CmddataProfile& profile,
    cmddata::Profile& live) const {
    // Cap is on the decoded snapshot; the SHOWEXEC hex line is
    // checked at 2 MiB before decode in show_engine.cpp.
    if (text.size() > 1024 * 1024) return false;
    const std::string header = "LUMEN-CMDDATA-UI/1\n";
    if (text.rfind(header, 0) != 0) return false;
    std::size_t pos = header.size();
    auto readLine = [&](std::string& line) {
        const std::size_t eol = text.find('\n', pos);
        if (eol == std::string::npos) return false;
        line = text.substr(pos, eol - pos);
        pos = eol + 1;
        return true;
    };
    CmddataProfile candidate;
    cmddata::Profile liveCandidate;
    liveCandidate.name = "Default";
    std::string line;
    if (!readLine(line)) return false;
    {
        const auto fields = split(line, '\t');
        if (fields.size() != 3 || fields[0] != "P" ||
            !unesc(fields[1], candidate.id) ||
            !unesc(fields[2], candidate.name))
            return false;
    }
    auto readSection = [&](const char* label, std::string& payload) {
        std::string head;
        if (!readLine(head)) return false;
        const std::string prefix = std::string(label) + " ";
        if (head.rfind(prefix, 0) != 0) return false;
        std::size_t len = 0;
        if (!parseCount(head.substr(prefix.size()), len) ||
            pos + len > text.size())
            return false;
        payload = text.substr(pos, len);
        pos += len;
        return true;
    };
    std::string codec, liveCodec;
    if (!readSection("profile", codec) ||
        !readSection("live", liveCodec))
        return false;
    try {
        candidate.library = cmddata::import_catalog(codec);
        liveCandidate = cmddata::import_catalog(liveCodec);
    } catch (const std::exception&) {
        return false;
    }
    bool haveTeach = false, haveEnd = false;
    while (pos < text.size()) {
        if (!readLine(line)) return false;
        if (line == "end") {
            haveEnd = pos == text.size();
            break;
        }
        const auto fields = split(line, '\t');
        if (fields.empty()) return false;
        auto flag = [](const std::string& v, bool& dst) {
            if (v == "0") { dst = false; return true; }
            if (v == "1") { dst = true; return true; }
            return false;
        };
        if (fields[0] == "teach" && fields.size() == 4 &&
            !haveTeach) {
            haveTeach = true;
            std::size_t a = 0, r = 0, e = 0;
            if (!parseCount(fields[1], a) ||
                !parseCount(fields[2], r) ||
                !parseCount(fields[3], e) || a > 1000000000u ||
                r > 1000000000u || e > 1000000000u)
                return false;
            candidate.teach.accepted = a;
            candidate.teach.rejected = r;
            candidate.teach.edited = e;
        } else if (fields[0] == "rejected-signature" &&
                   fields.size() == 2 && haveTeach) {
            std::string sig;
            if (!unesc(fields[1], sig)) return false;
            candidate.teach.rejected_signatures.push_back(sig);
        } else if (fields[0] == "saved-search" &&
                   fields.size() >= 8 && haveTeach) {
            std::string name;
            CmddataSavedSearch search;
            std::size_t kind = 0, sort = 0, tagCount = 0;
            if (!unesc(fields[1], name) ||
                !unesc(fields[2], search.text) ||
                !parseCount(fields[3], kind) || kind > 4 ||
                !parseCount(fields[4], sort) || sort > 4 ||
                !flag(fields[5], search.favoritesOnly) ||
                !flag(fields[6], search.lockedOnly) ||
                !parseCount(fields[7], tagCount) ||
                fields.size() != 8 + tagCount)
                return false;
            search.kindIdx = static_cast<int>(kind) - 1;
            search.sortIdx = static_cast<int>(sort);
            for (std::size_t i = 0; i < tagCount; ++i) {
                std::string value;
                if (!unesc(fields[8 + i], value)) return false;
                search.tags.push_back(value);
            }
            if (!candidate.savedSearches.emplace(name, search)
                     .second)
                return false;
        } else {
            return false;
        }
    }
    if (!haveTeach || !haveEnd || !canonicalProfile(candidate) ||
        !canonicalLibrary(liveCandidate))
        return false;
    profile = std::move(candidate);
    live = std::move(liveCandidate);
    return true;
}
void ShowEngine::cmddataResetState() {
    cmddataProfile_ = CmddataProfile{};
    cmddataLive_ = cmddata::Profile{};
    cmddataLive_.name = "Default";
    cmddataSearchText_.clear();
    cmddataKindIdx_ = -1;
    cmddataSortIdx_ = 3;
    cmddataSearchTags_.clear();
    cmddataFavoritesOnly_ = false;
    cmddataLockedOnly_ = false;
    cmddataBatch_ = cmddata::BatchResult{};
    cmddataBatchOp_.clear();
    cmddataBatchSet_ = false;
    cmddataImportResult_ = cmddata::ImportResult{};
    cmddataImportSet_ = false;
    cmddataProposal_ = cmddata::MacroProposal{};
    cmddataPreviewText_.clear();
    cmddataReportFormat_ = 0;
    try {
        cmddataReportText_ =
            cmddata::report(cmddataProfile_.library, 0);
    } catch (const std::exception&) {
        cmddataReportText_.clear();
    }
    cmddataExpansion_.clear();
    cmddataExpansionSource_.clear();
    cmddataRenderName_.clear();
    cmddataRenderText_.clear();
    cmddataCaptured_ = false;
    cmddataHasPreview_ = false;
    cmddataEntries_.clear();
    cmddataUndo_.clear();
    cmddataRedo_.clear();
    cmddataSessionUndo_.clear();
    cmddataSessionRedo_.clear();
}
void ShowEngine::cmddataCopyStateFrom(const ShowEngine& o) {
    cmddataProfile_ = o.cmddataProfile_;
    cmddataLive_ = o.cmddataLive_;
    cmddataSearchText_ = o.cmddataSearchText_;
    cmddataKindIdx_ = o.cmddataKindIdx_;
    cmddataSortIdx_ = o.cmddataSortIdx_;
    cmddataSearchTags_ = o.cmddataSearchTags_;
    cmddataFavoritesOnly_ = o.cmddataFavoritesOnly_;
    cmddataLockedOnly_ = o.cmddataLockedOnly_;
    cmddataBatch_ = o.cmddataBatch_;
    cmddataBatchOp_ = o.cmddataBatchOp_;
    cmddataBatchSet_ = o.cmddataBatchSet_;
    cmddataImportResult_ = o.cmddataImportResult_;
    cmddataImportSet_ = o.cmddataImportSet_;
    cmddataProposal_ = o.cmddataProposal_;
    cmddataPreviewText_ = o.cmddataPreviewText_;
    cmddataReportText_ = o.cmddataReportText_;
    cmddataReportFormat_ = o.cmddataReportFormat_;
    cmddataExpansion_ = o.cmddataExpansion_;
    cmddataExpansionSource_ = o.cmddataExpansionSource_;
    cmddataRenderName_ = o.cmddataRenderName_;
    cmddataRenderText_ = o.cmddataRenderText_;
    cmddataCaptured_ = o.cmddataCaptured_;
    cmddataHasPreview_ = o.cmddataHasPreview_;
    cmddataEntries_ = o.cmddataEntries_;
    cmddataUndo_ = o.cmddataUndo_;
    cmddataRedo_ = o.cmddataRedo_;
    cmddataSessionUndo_ = o.cmddataSessionUndo_;
    cmddataSessionRedo_ = o.cmddataSessionRedo_;
}
void ShowEngine::cmddataRestoreState(CmddataProfile profile,
                                     cmddata::Profile live) {
    cmddataResetState();
    cmddataProfile_ = std::move(profile);
    cmddataLive_ = std::move(live);
    try {
        cmddataReportText_ =
            cmddata::report(cmddataProfile_.library, 0);
    } catch (const std::exception&) {
        cmddataReportText_.clear();
    }
}
bool ShowEngine::commitCmddataProfile(CmddataProfile candidate) {
    if (!canonicalProfile(candidate)) return false;
    if (encodeSnapshot(cmddataProfile_, cmddataLive_) ==
        encodeSnapshot(candidate, cmddataLive_))
        return true;  // identical no-op: preview stays valid
    cmddataUndo_.push_back(cmddataProfile_);
    if (cmddataUndo_.size() > 32)
        cmddataUndo_.erase(cmddataUndo_.begin());
    cmddataRedo_.clear();
    cmddataProfile_ = std::move(candidate);
    if (cmddataCaptured_) cmddataHasPreview_ = false;
    try {
        cmddataReportText_ = cmddata::report(
            cmddataProfile_.library, cmddataReportFormat_);
    } catch (const std::exception&) {
    }
    bump(ChangeDomain::Cmddata);
    return true;
}
void ShowEngine::clearCmddataSession() {
    cmddataCaptured_ = false;
    cmddataHasPreview_ = false;
    cmddataEntries_.clear();
}
namespace {
template <typename Item>
bool setItem(cmddata::Profile& library,
             std::vector<Item> cmddata::Profile::*field, Item item,
             int kindIdx) {
    auto& items = library.*field;
    const auto it = std::find_if(
        items.begin(), items.end(),
        [&](const Item& x) { return x.name == item.name; });
    if (it == items.end()) {
        items.push_back(std::move(item));
        library.order.push_back(cmddata::entry_key(
            static_cast<cmddata::EntryKind>(kindIdx),
            items.back().name));
    } else {
        if (it->locked) return false;
        item.tags = it->tags;
        item.note = it->note;
        item.locked = it->locked;
        item.favorite = it->favorite;
        *it = std::move(item);
    }
    return true;
}
template <typename Item>
bool removeItem(cmddata::Profile& library,
                std::vector<Item> cmddata::Profile::*field,
                const std::string& name, const char* what) {
    auto& items = library.*field;
    const auto it = std::find_if(
        items.begin(), items.end(),
        [&](const Item& x) { return x.name == name; });
    if (it == items.end() || it->locked) return false;
    items.erase(it);
    library.order.erase(
        std::remove(library.order.begin(), library.order.end(),
                    std::string(what) + ":" + name),
        library.order.end());
    return true;
}
bool referenced(const cmddata::Profile& library,
                const std::string& name,
                const std::string& skipMacro) {
    auto scan = [&](const std::vector<std::string>& lines) {
        for (const std::string& line : lines) {
            try {
                for (const auto& parsed :
                     cmddata::parse_script(line))
                    if (parsed.command == name) return true;
            } catch (const std::exception&) {
            }
        }
        return false;
    };
    for (const auto& m : library.macros)
        if (m.name != skipMacro && scan(m.lines)) return true;
    for (const auto& p : library.presets)
        if (scan(p.lines)) return true;
    return false;
}
std::vector<std::string> cleanLines(
    const std::vector<std::string>& lines) {
    std::vector<std::string> out;
    for (const std::string& line : lines)
        if (!trim(line).empty()) out.push_back(trim(line));
    return out;
}
bool kindFromIdx(int kindIdx, cmddata::EntryKind& kind) {
    if (kindIdx < 0 || kindIdx > 3) return false;
    kind = static_cast<cmddata::EntryKind>(kindIdx);
    return true;
}
}  // namespace
bool ShowEngine::cmddataSetCommand(const std::string& name,
                                   const std::string& description) {
    CmddataProfile candidate = cmddataProfile_;
    cmddata::Command item;
    item.name = trim(name);
    item.description = description;
    if (!setItem(candidate.library, &cmddata::Profile::commands,
                 std::move(item), 0))
        return false;
    return commitCmddataProfile(std::move(candidate));
}
bool ShowEngine::cmddataRemoveCommand(const std::string& name) {
    const std::string key = trim(name);
    if (referenced(cmddataProfile_.library, key, "")) return false;
    CmddataProfile candidate = cmddataProfile_;
    if (!removeItem(candidate.library, &cmddata::Profile::commands,
                    key, "command"))
        return false;
    return commitCmddataProfile(std::move(candidate));
}
bool ShowEngine::cmddataSetMacro(
    const std::string& name, const std::string& description,
    const std::vector<std::string>& lines) {
    std::vector<std::string> cleaned = cleanLines(lines);
    if (cleaned.empty()) return false;
    CmddataProfile candidate = cmddataProfile_;
    cmddata::Macro item;
    item.name = trim(name);
    item.description = description;
    item.lines = std::move(cleaned);
    if (!setItem(candidate.library, &cmddata::Profile::macros,
                 std::move(item), 1))
        return false;
    return commitCmddataProfile(std::move(candidate));
}
bool ShowEngine::cmddataRemoveMacro(const std::string& name) {
    const std::string key = trim(name);
    if (referenced(cmddataProfile_.library, key, key)) return false;
    CmddataProfile candidate = cmddataProfile_;
    if (!removeItem(candidate.library, &cmddata::Profile::macros,
                    key, "macro"))
        return false;
    return commitCmddataProfile(std::move(candidate));
}
bool ShowEngine::cmddataSetPreset(
    const std::string& name, const std::string& description,
    const std::vector<std::string>& lines) {
    std::vector<std::string> cleaned = cleanLines(lines);
    if (cleaned.empty()) return false;
    CmddataProfile candidate = cmddataProfile_;
    cmddata::Preset item;
    item.name = trim(name);
    item.description = description;
    item.lines = std::move(cleaned);
    if (!setItem(candidate.library, &cmddata::Profile::presets,
                 std::move(item), 2))
        return false;
    return commitCmddataProfile(std::move(candidate));
}
bool ShowEngine::cmddataRemovePreset(const std::string& name) {
    CmddataProfile candidate = cmddataProfile_;
    if (!removeItem(candidate.library, &cmddata::Profile::presets,
                    trim(name), "preset"))
        return false;
    return commitCmddataProfile(std::move(candidate));
}
bool ShowEngine::cmddataExpandPreset(const std::string& name) {
    // Preview only: expansion text, never executed.
    const std::string key = trim(name);
    try {
        std::vector<cmddata::CommandLine> lines =
            cmddata::Registry(cmddataProfile_.library)
                .expand_script(cmddata::preset_script(
                    cmddataProfile_.library, key));
        cmddataExpansion_ = std::move(lines);
        cmddataExpansionSource_ = "preset " + key;
    } catch (const std::exception&) {
        return false;
    }
    bump(ChangeDomain::Cmddata);
    return true;
}
bool ShowEngine::cmddataSetTemplate(const std::string& name,
                                    const std::string& description,
                                    const std::string& body) {
    if (trim(body).empty()) return false;
    CmddataProfile candidate = cmddataProfile_;
    cmddata::Template item;
    item.name = trim(name);
    item.description = description;
    item.body = body;
    if (!setItem(candidate.library, &cmddata::Profile::templates,
                 std::move(item), 3))
        return false;
    return commitCmddataProfile(std::move(candidate));
}
bool ShowEngine::cmddataRemoveTemplate(const std::string& name) {
    CmddataProfile candidate = cmddataProfile_;
    if (!removeItem(candidate.library, &cmddata::Profile::templates,
                    trim(name), "template"))
        return false;
    return commitCmddataProfile(std::move(candidate));
}
bool ShowEngine::cmddataExpandScript(const std::string& script) {
    if (trim(script).empty() || credentialLike(script)) return false;
    try {
        cmddataExpansion_ =
            cmddata::Registry(cmddataProfile_.library)
                .expand_script(script);
        cmddataExpansionSource_ = trim(script);
    } catch (const std::exception&) {
        return false;
    }
    bump(ChangeDomain::Cmddata);
    return true;
}
bool ShowEngine::cmddataRenderTemplate(
    const std::string& name, const std::string& valuesCsv) {
    const std::string key = trim(name);
    const auto it = std::find_if(
        cmddataProfile_.library.templates.begin(),
        cmddataProfile_.library.templates.end(),
        [&](const cmddata::Template& t) { return t.name == key; });
    if (it == cmddataProfile_.library.templates.end() ||
        credentialLike(valuesCsv))
        return false;
    std::map<std::string, std::string, std::less<>> values;
    for (const std::string& pairRaw : split(valuesCsv, ',')) {
        const std::string pair = trim(pairRaw);
        if (pair.empty()) continue;
        const std::size_t eq = pair.find('=');
        if (eq == std::string::npos || eq == 0) return false;
        values[trim(pair.substr(0, eq))] =
            trim(pair.substr(eq + 1));
    }
    try {
        std::string rendered =
            cmddata::render_template(*it, values);
        if (credentialLike(rendered)) return false;
        cmddataRenderText_ = std::move(rendered);
        cmddataRenderName_ = key;
    } catch (const std::exception&) {
        return false;
    }
    bump(ChangeDomain::Cmddata);
    return true;
}
namespace {
template <typename Fn>
bool depthOp(ShowEngine& engine, CmddataProfile candidate, Fn&& fn,
             bool (ShowEngine::*commit)(CmddataProfile)) {
    try {
        fn(candidate.library);
    } catch (const std::exception&) {
        return false;
    }
    return (engine.*commit)(std::move(candidate));
}
}  // namespace
bool ShowEngine::cmddataSetLocked(int kindIdx,
                                  const std::string& name,
                                  bool value) {
    cmddata::EntryKind kind;
    if (!kindFromIdx(kindIdx, kind)) return false;
    const std::string key = trim(name);
    return depthOp(*this, cmddataProfile_,
                   [&](cmddata::Profile& p) {
                       cmddata::set_locked(p, kind, key, value);
                   },
                   &ShowEngine::commitCmddataProfile);
}
bool ShowEngine::cmddataSetFavorite(int kindIdx,
                                    const std::string& name,
                                    bool value) {
    cmddata::EntryKind kind;
    if (!kindFromIdx(kindIdx, kind)) return false;
    const std::string key = trim(name);
    return depthOp(*this, cmddataProfile_,
                   [&](cmddata::Profile& p) {
                       cmddata::set_favorite(p, kind, key, value);
                   },
                   &ShowEngine::commitCmddataProfile);
}
bool ShowEngine::cmddataSetNote(int kindIdx, const std::string& name,
                                const std::string& note) {
    cmddata::EntryKind kind;
    if (!kindFromIdx(kindIdx, kind)) return false;
    const std::string key = trim(name);
    return depthOp(*this, cmddataProfile_,
                   [&](cmddata::Profile& p) {
                       cmddata::set_note(p, kind, key, note);
                   },
                   &ShowEngine::commitCmddataProfile);
}
bool ShowEngine::cmddataSetTags(
    int kindIdx, const std::string& name,
    const std::vector<std::string>& tags) {
    cmddata::EntryKind kind;
    if (!kindFromIdx(kindIdx, kind)) return false;
    const std::string key = trim(name);
    std::vector<std::string> values;
    for (const std::string& tag : tags)
        if (!trim(tag).empty()) values.push_back(trim(tag));
    return depthOp(*this, cmddataProfile_,
                   [&](cmddata::Profile& p) {
                       cmddata::set_tags(p, kind, key, values);
                   },
                   &ShowEngine::commitCmddataProfile);
}
bool ShowEngine::cmddataMoveEntry(int kindIdx,
                                  const std::string& name,
                                  int newIndex) {
    cmddata::EntryKind kind;
    if (!kindFromIdx(kindIdx, kind) || newIndex < 0) return false;
    const std::string key = trim(name);
    return depthOp(*this, cmddataProfile_,
                   [&](cmddata::Profile& p) {
                       cmddata::move_entry(
                           p, kind, key,
                           static_cast<std::size_t>(newIndex));
                   },
                   &ShowEngine::commitCmddataProfile);
}
bool ShowEngine::cmddataRenameEntry(int kindIdx,
                                    const std::string& name,
                                    const std::string& newName) {
    cmddata::EntryKind kind;
    if (!kindFromIdx(kindIdx, kind)) return false;
    const std::string key = trim(name);
    const std::string renamed = trim(newName);
    return depthOp(*this, cmddataProfile_,
                   [&](cmddata::Profile& p) {
                       cmddata::rename_entry(p, kind, key, renamed);
                   },
                   &ShowEngine::commitCmddataProfile);
}
bool ShowEngine::cmddataDuplicateEntry(
    int kindIdx, const std::string& name,
    const std::string& newName) {
    cmddata::EntryKind kind;
    if (!kindFromIdx(kindIdx, kind)) return false;
    const std::string key = trim(name);
    const std::string copy = trim(newName);
    return depthOp(*this, cmddataProfile_,
                   [&](cmddata::Profile& p) {
                       cmddata::duplicate_entry(p, kind, key, copy);
                   },
                   &ShowEngine::commitCmddataProfile);
}
bool ShowEngine::cmddataAddPresetFromMacro(
    const std::string& name, const std::string& macroName) {
    const std::string preset = trim(name);
    const std::string macro = trim(macroName);
    return depthOp(*this, cmddataProfile_,
                   [&](cmddata::Profile& p) {
                       cmddata::add_preset_from_macro(p, preset,
                                                      macro);
                   },
                   &ShowEngine::commitCmddataProfile);
}
bool ShowEngine::cmddataAddTemplateFromPreset(
    const std::string& name, const std::string& presetName) {
    const std::string source = trim(name);
    const std::string preset = trim(presetName);
    return depthOp(*this, cmddataProfile_,
                   [&](cmddata::Profile& p) {
                       cmddata::add_template_from_preset(p, source,
                                                         preset);
                   },
                   &ShowEngine::commitCmddataProfile);
}
bool ShowEngine::cmddataBatch(const std::vector<std::string>& ids,
                              const std::string& op,
                              const std::string& valueText,
                              int valueInt) {
    CmddataProfile candidate = cmddataProfile_;
    std::vector<std::string> list;
    for (const std::string& id : ids)
        if (!trim(id).empty()) list.push_back(trim(id));
    cmddata::BatchResult result;
    try {
        result = cmddata::batch_entries(candidate.library, list,
                                        trim(op), valueText,
                                        valueInt);
    } catch (const std::exception&) {
        return false;
    }
    if (!result.valid) return false;
    if (!commitCmddataProfile(std::move(candidate))) return false;
    cmddataBatch_ = result;
    cmddataBatchOp_ = trim(op);
    cmddataBatchSet_ = true;
    bump(ChangeDomain::Cmddata);
    return true;
}
bool ShowEngine::cmddataReport(int format) {
    if (format < 0 || format > 2) return false;
    try {
        cmddataReportText_ =
            cmddata::report(cmddataProfile_.library, format);
    } catch (const std::exception&) {
        return false;
    }
    cmddataReportFormat_ = format;
    bump(ChangeDomain::Cmddata);
    return true;
}
bool ShowEngine::cmddataImportProfile(const std::string& encoded) {
    return cmddataImportData(encoded);
}
bool ShowEngine::cmddataImportData(const std::string& encoded) {
    if (encoded.size() > 512 * 1024) return false;
    std::string catalog;
    bool haveRecords = false;
    cmddata::TeachFeedback teach;
    std::map<std::string, CmddataSavedSearch> saved;
    if (!stripRecords(encoded, catalog, haveRecords, teach, saved))
        return false;
    CmddataProfile candidate = cmddataProfile_;
    try {
        candidate.library = cmddata::import_catalog(catalog);
    } catch (const std::exception&) {
        return false;
    }
    if (haveRecords) {
        candidate.teach = teach;
        candidate.savedSearches = saved;
    }
    if (!commitCmddataProfile(std::move(candidate))) return false;
    cmddataImportResult_ = cmddata::ImportResult{};
    cmddataImportResult_.valid = true;
    cmddataImportSet_ = true;
    cmddataExpansion_.clear();
    cmddataExpansionSource_.clear();
    cmddataRenderName_.clear();
    cmddataRenderText_.clear();
    bump(ChangeDomain::Cmddata);
    return true;
}
bool ShowEngine::cmddataImportPolicy(const std::string& encoded,
                                     int policy) {
    if (encoded.size() > 512 * 1024 || policy < 0 || policy > 3)
        return false;
    std::string catalog;
    bool haveRecords = false;
    cmddata::TeachFeedback teach;
    std::map<std::string, CmddataSavedSearch> saved;
    if (!stripRecords(encoded, catalog, haveRecords, teach, saved))
        return false;
    CmddataProfile candidate = cmddataProfile_;
    cmddata::ImportResult result;
    try {
        result = cmddata::import_policy(
            candidate.library, catalog,
            static_cast<cmddata::ImportPolicy>(policy));
    } catch (const std::exception&) {
        return false;
    }
    if (haveRecords) {
        candidate.teach = teach;
        candidate.savedSearches = saved;
    }
    if (!commitCmddataProfile(std::move(candidate))) return false;
    cmddataImportResult_ = result;
    cmddataImportSet_ = true;
    bump(ChangeDomain::Cmddata);
    return true;
}
std::string ShowEngine::cmddataExportData() const {
    try {
        return cmddata::export_catalog(cmddataProfile_.library);
    } catch (const std::exception&) {
        return {};
    }
}
bool ShowEngine::cmddataSetProfileName(const std::string& name) {
    CmddataProfile candidate = cmddataProfile_;
    candidate.library.name = trim(name);
    return commitCmddataProfile(std::move(candidate));
}
bool ShowEngine::cmddataRequestOutput(bool enabled) {
    // Interlock: lines are preview text, nothing to enable.
    return !enabled;
}
bool ShowEngine::cmddataSearch(
    const std::string& text, int kindIdx, int sortIdx,
    const std::vector<std::string>& tagsAny, bool favoritesOnly,
    bool lockedOnly) {
    CmddataSavedSearch search;
    search.text = text;
    search.kindIdx = kindIdx;
    search.sortIdx = sortIdx;
    search.tags = tagsAny;
    search.favoritesOnly = favoritesOnly;
    search.lockedOnly = lockedOnly;
    if (!canonicalSearch(search)) return false;
    cmddataSearchText_ = search.text;
    cmddataKindIdx_ = search.kindIdx;
    cmddataSortIdx_ = search.sortIdx;
    cmddataSearchTags_ = search.tags;
    cmddataFavoritesOnly_ = search.favoritesOnly;
    cmddataLockedOnly_ = search.lockedOnly;
    bump(ChangeDomain::Cmddata);
    return true;
}
bool ShowEngine::cmddataSaveSearch(const std::string& name) {
    CmddataProfile candidate = cmddataProfile_;
    CmddataSavedSearch search;
    search.text = cmddataSearchText_;
    search.kindIdx = cmddataKindIdx_;
    search.sortIdx = cmddataSortIdx_;
    search.tags = cmddataSearchTags_;
    search.favoritesOnly = cmddataFavoritesOnly_;
    search.lockedOnly = cmddataLockedOnly_;
    candidate.savedSearches[trim(name)] = search;
    return commitCmddataProfile(std::move(candidate));
}
bool ShowEngine::cmddataApplySavedSearch(const std::string& name) {
    const auto it =
        cmddataProfile_.savedSearches.find(trim(name));
    if (it == cmddataProfile_.savedSearches.end()) return false;
    cmddataSearchText_ = it->second.text;
    cmddataKindIdx_ = it->second.kindIdx;
    cmddataSortIdx_ = it->second.sortIdx;
    cmddataSearchTags_ = it->second.tags;
    cmddataFavoritesOnly_ = it->second.favoritesOnly;
    cmddataLockedOnly_ = it->second.lockedOnly;
    bump(ChangeDomain::Cmddata);
    return true;
}
bool ShowEngine::cmddataDeleteSavedSearch(const std::string& name) {
    CmddataProfile candidate = cmddataProfile_;
    if (!candidate.savedSearches.erase(trim(name))) return false;
    return commitCmddataProfile(std::move(candidate));
}
bool ShowEngine::cmddataPropose(const std::string& purpose,
                                const std::vector<std::string>& tags,
                                bool favorite) {
    cmddata::MacroRequest request;
    request.purpose = trim(purpose);
    for (const std::string& tag : tags)
        if (!trim(tag).empty()) request.tags.push_back(trim(tag));
    request.favorite = favorite;
    try {
        cmddataProposal_ = cmddata::propose_macro(
            cmddataProfile_.library, request, cmddataProfile_.teach);
        cmddataPreviewText_ =
            cmddataProposal_.valid
                ? cmddata::preview_macro(cmddataProfile_.library,
                                         cmddataProposal_.macro)
                : cmddataProposal_.explain;
    } catch (const std::exception&) {
        return false;
    }
    bump(ChangeDomain::Cmddata);
    return cmddataProposal_.valid;
}
bool ShowEngine::cmddataPreviewProposal(const std::string& name) {
    if (!cmddataProposal_.valid) return false;
    const std::string key = trim(name);
    if (!key.empty() && key != cmddataProposal_.macro.name)
        return false;
    cmddataPreviewText_ = cmddata::preview_macro(
        cmddataProfile_.library, cmddataProposal_.macro);
    bump(ChangeDomain::Cmddata);
    return true;
}
bool ShowEngine::cmddataApplyProposal(const std::string& name) {
    if (!cmddataProposal_.valid) return false;
    const std::string key = trim(name);
    if (!key.empty() && key != cmddataProposal_.macro.name)
        return false;
    const cmddata::Macro macro = cmddataProposal_.macro;
    CmddataProfile candidate = cmddataProfile_;
    // Validated profile-domain intent only: lines never
    // executed, live library untouched.
    if (std::find_if(candidate.library.macros.begin(),
                     candidate.library.macros.end(),
                     [&](const cmddata::Macro& m) {
                         return m.name == macro.name;
                     }) != candidate.library.macros.end())
        return false;
    candidate.library.macros.push_back(macro);
    candidate.library.order.push_back(cmddata::entry_key(
        cmddata::EntryKind::Macro, macro.name));
    if (!commitCmddataProfile(std::move(candidate))) return false;
    // Proposal stays valid for Teach (core semantics); a
    // second apply refuses (macro already exists).
    cmddataPreviewText_ =
        "applied as validated undoable intent; preview only, "
        "output blocked, TX OFF";
    bump(ChangeDomain::Cmddata);
    return true;
}
bool ShowEngine::cmddataTeachFeedback(int mode) {
    if (mode < 0 || mode > 2 || !cmddataProposal_.valid)
        return false;
    CmddataProfile candidate = cmddataProfile_;
    if (mode == 0) ++candidate.teach.accepted;
    else if (mode == 2) ++candidate.teach.edited;
    else {
        ++candidate.teach.rejected;
        const std::string sig =
            cmddata::macro_signature(cmddataProposal_.macro);
        if (std::find(candidate.teach.rejected_signatures.begin(),
                      candidate.teach.rejected_signatures.end(),
                      sig) ==
            candidate.teach.rejected_signatures.end())
            candidate.teach.rejected_signatures.push_back(sig);
    }
    if (!commitCmddataProfile(std::move(candidate))) return false;
    if (mode == 1) cmddataProposal_.valid = false;
    bump(ChangeDomain::Cmddata);
    return true;
}
std::vector<CmddataEntry> ShowEngine::buildCmddataEntries() const {
    std::vector<CmddataEntry> out;
    std::map<std::string, RecordInfo> liveByKey;
    for (const RecordInfo& r : recordsOf(cmddataLive_))
        liveByKey.emplace(r.kind + ":" + r.id, r);
    std::set<std::string> seen;
    for (const RecordInfo& r :
         recordsOf(cmddataProfile_.library)) {
        CmddataEntry entry;
        entry.kind = r.kind;
        entry.recordId = r.id;
        entry.name = r.name;
        entry.profileRecord = r.record;
        const std::string key = r.kind + ":" + r.id;
        seen.insert(key);
        const auto found = liveByKey.find(key);
        if (found == liveByKey.end()) {
            entry.role = "add";
            entry.changed = true;
        } else {
            entry.liveRecord = found->second.record;
            entry.liveLocked = found->second.locked;
            if (found->second.record == r.record) {
                entry.role = "already";
            } else if (found->second.locked) {
                entry.role = "locked-live";
                entry.changed = true;
            } else {
                entry.role = "update";
                entry.changed = true;
            }
        }
        out.push_back(std::move(entry));
    }
    for (const RecordInfo& r : recordsOf(cmddataLive_)) {
        if (seen.count(r.kind + ":" + r.id)) continue;
        CmddataEntry entry;
        entry.kind = r.kind;
        entry.recordId = r.id;
        entry.name = r.name;
        entry.liveRecord = r.record;
        entry.liveLocked = r.locked;
        entry.role = r.locked ? "locked-live" : "remove";
        entry.changed = true;
        out.push_back(std::move(entry));
    }
    return out;
}
CmddataEntry ShowEngine::cmddataEntryComputed(
    const CmddataEntry& stored) const {
    CmddataEntry entry = stored;
    std::optional<std::string> currentProfile, currentLive;
    for (const RecordInfo& r :
         recordsOf(cmddataProfile_.library))
        if (r.kind == entry.kind && r.id == entry.recordId)
            currentProfile = r.record;
    for (const RecordInfo& r : recordsOf(cmddataLive_))
        if (r.kind == entry.kind && r.id == entry.recordId)
            currentLive = r.record;
    entry.stale = cmddataHasPreview_ &&
                  (currentProfile != entry.profileRecord ||
                   currentLive != entry.liveRecord);
    entry.changed = cmddataHasPreview_ && entry.role != "already";
    return entry;
}
void ShowEngine::pushCmddataSessionUndo() {
    CmddataSnapshot snap;
    snap.captured = cmddataCaptured_;
    snap.hasPreview = cmddataHasPreview_;
    snap.entries = cmddataEntries_;
    snap.liveRestore = cmddataLive_;
    snap.liveGuard = cmddataLive_;
    snap.guardLive = false;
    cmddataSessionUndo_.push_back(std::move(snap));
    if (cmddataSessionUndo_.size() > 32)
        cmddataSessionUndo_.erase(cmddataSessionUndo_.begin());
    cmddataSessionRedo_.clear();
}
void ShowEngine::restoreCmddataSnapshot(
    const CmddataSnapshot& snap) {
    cmddataCaptured_ = snap.captured;
    cmddataHasPreview_ = snap.hasPreview;
    cmddataEntries_ = snap.entries;
    cmddataLive_ = snap.liveRestore;
    bump(ChangeDomain::Cmddata);
}
bool ShowEngine::cmddataCapture() {
    pushCmddataSessionUndo();
    cmddataEntries_ = buildCmddataEntries();
    cmddataCaptured_ = true;
    cmddataHasPreview_ = true;
    bump(ChangeDomain::Cmddata);
    return true;
}
bool ShowEngine::cmddataPreview() {
    if (!cmddataCaptured_) return false;
    pushCmddataSessionUndo();
    cmddataEntries_ = buildCmddataEntries();
    cmddataHasPreview_ = true;
    bump(ChangeDomain::Cmddata);
    return true;
}
bool ShowEngine::cmddataClearPreview() {
    if (!cmddataCaptured_ || !cmddataHasPreview_) return false;
    pushCmddataSessionUndo();
    cmddataHasPreview_ = false;
    bump(ChangeDomain::Cmddata);
    return true;
}
bool ShowEngine::cmddataApply() {
    if (!cmddataCaptured_ || !cmddataHasPreview_) return false;
    const CmddataState st = cmddataState();
    if (!st.canApply) return false;
    pushCmddataSessionUndo();
    // Atomic library copy only: live layer becomes the
    // profile library. Programmer, cue/playback, output and
    // any execution state are never touched (none exists).
    cmddataLive_ = cmddataProfile_.library;
    cmddataEntries_ = buildCmddataEntries();
    cmddataHasPreview_ = true;
    if (!cmddataSessionUndo_.empty()) {
        cmddataSessionUndo_.back().liveGuard = cmddataLive_;
        cmddataSessionUndo_.back().guardLive = true;
    }
    bump(ChangeDomain::Cmddata);
    return true;
}
bool ShowEngine::cmddataDiscard() {
    if (!cmddataCaptured_) return false;
    pushCmddataSessionUndo();
    clearCmddataSession();
    bump(ChangeDomain::Cmddata);
    return true;
}
bool ShowEngine::cmddataSessionUndo() {
    if (cmddataSessionUndo_.empty()) return false;
    const CmddataSnapshot snap = cmddataSessionUndo_.back();
    if (snap.guardLive &&
        cmddata::export_catalog(cmddataLive_) !=
            cmddata::export_catalog(snap.liveGuard))
        return false;
    CmddataSnapshot redo;
    redo.captured = cmddataCaptured_;
    redo.hasPreview = cmddataHasPreview_;
    redo.entries = cmddataEntries_;
    redo.liveRestore = cmddataLive_;
    redo.liveGuard = snap.liveRestore;
    redo.guardLive = snap.guardLive;
    cmddataSessionUndo_.pop_back();
    cmddataSessionRedo_.push_back(std::move(redo));
    if (cmddataSessionRedo_.size() > 32)
        cmddataSessionRedo_.erase(cmddataSessionRedo_.begin());
    restoreCmddataSnapshot(snap);
    return true;
}
bool ShowEngine::cmddataSessionRedo() {
    if (cmddataSessionRedo_.empty()) return false;
    const CmddataSnapshot snap = cmddataSessionRedo_.back();
    if (snap.guardLive &&
        cmddata::export_catalog(cmddataLive_) !=
            cmddata::export_catalog(snap.liveGuard))
        return false;
    CmddataSnapshot undo;
    undo.captured = cmddataCaptured_;
    undo.hasPreview = cmddataHasPreview_;
    undo.entries = cmddataEntries_;
    undo.liveRestore = cmddataLive_;
    undo.liveGuard = snap.liveRestore;
    undo.guardLive = snap.guardLive;
    cmddataSessionRedo_.pop_back();
    cmddataSessionUndo_.push_back(std::move(undo));
    if (cmddataSessionUndo_.size() > 32)
        cmddataSessionUndo_.erase(cmddataSessionUndo_.begin());
    restoreCmddataSnapshot(snap);
    return true;
}
bool ShowEngine::cmddataUndo() {
    if (cmddataUndo_.empty()) return false;
    cmddataRedo_.push_back(cmddataProfile_);
    cmddataProfile_ = cmddataUndo_.back();
    cmddataUndo_.pop_back();
    if (cmddataCaptured_) cmddataHasPreview_ = false;
    try {
        cmddataReportText_ = cmddata::report(
            cmddataProfile_.library, cmddataReportFormat_);
    } catch (const std::exception&) {
    }
    bump(ChangeDomain::Cmddata);
    return true;
}
bool ShowEngine::cmddataRedo() {
    if (cmddataRedo_.empty()) return false;
    cmddataUndo_.push_back(cmddataProfile_);
    cmddataProfile_ = cmddataRedo_.back();
    cmddataRedo_.pop_back();
    if (cmddataCaptured_) cmddataHasPreview_ = false;
    try {
        cmddataReportText_ = cmddata::report(
            cmddataProfile_.library, cmddataReportFormat_);
    } catch (const std::exception&) {
    }
    bump(ChangeDomain::Cmddata);
    return true;
}
CmddataState ShowEngine::cmddataState() const {
    CmddataState st;
    st.captured = cmddataCaptured_;
    st.hasPreview = cmddataCaptured_ && cmddataHasPreview_;
    st.profile = cmddataProfile_;
    st.live = cmddataLive_;
    st.canUndo = !cmddataUndo_.empty();
    st.canRedo = !cmddataRedo_.empty();
    st.canSessionUndo = !cmddataSessionUndo_.empty();
    st.canSessionRedo = !cmddataSessionRedo_.empty();
    st.batch = cmddataBatch_;
    st.batchOp = cmddataBatchSet_ ? cmddataBatchOp_ : "";
    st.importResult = cmddataImportResult_;
    st.proposal = cmddataProposal_;
    st.previewText = cmddataPreviewText_;
    st.reportText = cmddataReportText_;
    st.reportFormat = cmddataReportFormat_;
    st.expansion = cmddataExpansion_;
    st.expansionSource = cmddataExpansionSource_;
    st.renderName = cmddataRenderName_;
    st.renderText = cmddataRenderText_;
    if (!cmddataCaptured_) return st;
    std::set<std::string> capturedKeys;
    for (const CmddataEntry& stored : cmddataEntries_) {
        CmddataEntry entry = cmddataEntryComputed(stored);
        capturedKeys.insert(entry.kind + ":" + entry.recordId);
        if (st.hasPreview) {
            if (entry.changed) ++st.changedCount;
            if (entry.role == "already") ++st.alreadyCount;
            if (entry.role == "add") ++st.addCount;
            if (entry.role == "update") ++st.updateCount;
            if (entry.role == "remove") ++st.removeCount;
            if (entry.role == "locked-live") ++st.lockedCount;
            if (entry.stale) ++st.staleCount;
        }
        st.entries.push_back(std::move(entry));
    }
    if (st.hasPreview) {
        for (const RecordInfo& r :
             recordsOf(cmddataProfile_.library))
            if (!capturedKeys.count(r.kind + ":" + r.id))
                ++st.staleCount;
        for (const RecordInfo& r : recordsOf(cmddataLive_))
            if (!capturedKeys.count(r.kind + ":" + r.id))
                ++st.staleCount;
    }
    st.canApply = st.hasPreview && st.staleCount == 0 &&
                  st.lockedCount == 0 && st.changedCount > 0;
    return st;
}
std::string ShowEngine::cmddataStateJson() const {
    const CmddataState st = cmddataState();
    const cmddata::Profile& library = st.profile.library;
    const cmddata::CmdStats stats = cmddata::stats(library);
    cmddata::SearchQuery query;
    query.text = cmddataSearchText_;
    if (cmddataKindIdx_ >= 0)
        query.kind =
            static_cast<cmddata::EntryKind>(cmddataKindIdx_);
    query.order =
        static_cast<cmddata::SortOrder>(cmddataSortIdx_);
    query.tags_any = cmddataSearchTags_;
    query.favorites_only = cmddataFavoritesOnly_;
    query.locked_only = cmddataLockedOnly_;
    std::vector<cmddata::SearchEntry> shown;
    try {
        shown = cmddata::search_entries_ex(library, query);
    } catch (const std::exception&) {
    }
    auto detail = [&](const cmddata::SearchEntry& e) {
        if (e.kind == cmddata::EntryKind::Macro)
            for (const auto& m : library.macros)
                if (m.name == e.name)
                    return joinList(m.lines, " ; ");
        if (e.kind == cmddata::EntryKind::Preset)
            for (const auto& p : library.presets)
                if (p.name == e.name)
                    return joinList(p.lines, " ; ");
        if (e.kind == cmddata::EntryKind::Template)
            for (const auto& t : library.templates)
                if (t.name == e.name) return t.body;
        return std::string();
    };
    const std::string snapshot = cmddataSnapshotEncode();
    CmddataProfile restored;
    cmddata::Profile restoredLive;
    restoredLive.name = "Default";
    const bool codecOk =
        cmddataSnapshotDecode(snapshot, restored, restoredLive) &&
        encodeSnapshot(restored, restoredLive) == snapshot;
    const std::string stateExport = cmddataExportData();
    const std::size_t entryCount = library.commands.size() +
        library.macros.size() + library.presets.size() +
        library.templates.size();
    const std::size_t liveCount = st.live.commands.size() +
        st.live.macros.size() + st.live.presets.size() +
        st.live.templates.size();
    std::string out = "{\"txOff\":true,\"engineOwned\":true";
    out += ",\"physicalOutputEnabled\":false,\"priority\":40";
    out += ",\"catalogOrder\":40";
    out += ",\"layer\":\"command-library-inert\"";
    out += ",\"rendered\":false,\"programmerContribution\":false";
    out += ",\"noExecute\":true,\"executed\":false";
    out += ",\"executionPresent\":false";
    out += ",\"credentialsStored\":false,\"outputBlocked\":true";
    out += ",\"profileName\":" + quoted(library.name);
    out += ",\"commandCount\":" +
           std::to_string(library.commands.size());
    out += ",\"macroCount\":" + std::to_string(library.macros.size());
    out += ",\"presetCount\":" +
           std::to_string(library.presets.size());
    out += ",\"templateCount\":" +
           std::to_string(library.templates.size());
    out += ",\"entryCount\":" + std::to_string(entryCount);
    out += ",\"shownEntries\":" + std::to_string(shown.size());
    out += ",\"liveCount\":" + std::to_string(liveCount);
    out += ",\"liveCommandCount\":" +
           std::to_string(st.live.commands.size());
    out += ",\"liveMacroCount\":" +
           std::to_string(st.live.macros.size());
    out += ",\"livePresetCount\":" +
           std::to_string(st.live.presets.size());
    out += ",\"liveTemplateCount\":" +
           std::to_string(st.live.templates.size());
    out += ",\"lockedCount\":" + std::to_string(stats.locked);
    out += ",\"favoriteCount\":" + std::to_string(stats.favorites);
    out += ",\"issueCount\":" + std::to_string(stats.issue_count);
    out += ",\"teachAccepted\":" +
           std::to_string(st.profile.teach.accepted);
    out += ",\"teachRejected\":" +
           std::to_string(st.profile.teach.rejected);
    out += ",\"teachEdited\":" +
           std::to_string(st.profile.teach.edited);
    out += ",\"profileBytes\":" + std::to_string(stateExport.size());
    out += ",\"encodedBytes\":" + std::to_string(snapshot.size());
    out += ",\"snapshotBytes\":" + std::to_string(snapshot.size());
    out += ",\"exportBytes\":" + std::to_string(stateExport.size());
    out += ",\"stateBytes\":" + std::to_string(stateExport.size());
    out += ",\"codecOk\":" + std::string(codecOk ? "true" : "false");
    out += ",\"profileExport\":" + quoted(stateExport);
    out += ",\"stateExport\":" + quoted(stateExport);
    out += ",\"expansionSource\":" + quoted(st.expansionSource);
    out += ",\"renderName\":" + quoted(st.renderName);
    out += ",\"renderText\":" + quoted(st.renderText);
    out += ",\"registryOrder\":[";
    const std::vector<std::string> order =
        cmddata::registry_order(library);
    for (std::size_t i = 0; i < order.size(); ++i)
        out += (i ? "," : "") + quoted(order[i]);
    out += "],\"liveRegistryOrder\":[";
    const std::vector<std::string> liveOrder =
        cmddata::registry_order(st.live);
    for (std::size_t i = 0; i < liveOrder.size(); ++i)
        out += (i ? "," : "") + quoted(liveOrder[i]);
    out += "],\"profile\":{\"id\":" + quoted(st.profile.id) +
           ",\"name\":" + quoted(st.profile.name) + "}";
    out += ",\"diagnostics\":[";
    bool first = true;
    for (const std::string& d : stats.diagnostics) {
        if (!first) out += ",";
        first = false;
        out += quoted(d);
    }
    out += "],\"batch\":{\"valid\":" +
           std::string(cmddataBatchSet_ ? "true" : "false") +
           ",\"op\":" + quoted(st.batchOp) +
           ",\"changed\":" + std::to_string(st.batch.changed) +
           ",\"locked\":" + std::to_string(st.batch.locked) +
           ",\"missing\":" + std::to_string(st.batch.missing) +
           ",\"skipped\":" + std::to_string(st.batch.skipped) + "}";
    out += ",\"importResult\":{\"valid\":" +
           std::string(cmddataImportSet_ ? "true" : "false") +
           ",\"added\":" + std::to_string(st.importResult.added) +
           ",\"replaced\":" +
           std::to_string(st.importResult.replaced) +
           ",\"renamed\":" + std::to_string(st.importResult.renamed) +
           ",\"skipped\":" + std::to_string(st.importResult.skipped) +
           "}";
    out += ",\"reportFormat\":" + std::to_string(st.reportFormat);
    out += ",\"report\":" + quoted(st.reportText);
    out += ",\"reportText\":" + quoted(st.reportText);
    out += ",\"previewText\":" + quoted(st.previewText);
    out += ",\"teach\":{\"accepted\":" +
           std::to_string(st.profile.teach.accepted) +
           ",\"rejected\":" +
           std::to_string(st.profile.teach.rejected) +
           ",\"edited\":" +
           std::to_string(st.profile.teach.edited) + "}";
    out += ",\"savedSearches\":[";
    first = true;
    for (const auto& entry : st.profile.savedSearches) {
        out += std::string(first ? "" : ",") + "{\"name\":" +
               quoted(entry.first) + ",\"text\":" +
               quoted(entry.second.text) + "}";
        first = false;
    }
    out += "],\"proposal\":{\"valid\":" +
           std::string(st.proposal.valid ? "true" : "false") +
           ",\"name\":" + quoted(st.proposal.macro.name) +
           ",\"description\":" +
           quoted(st.proposal.macro.description) +
           ",\"linesText\":" +
           quoted(joinList(st.proposal.macro.lines, " ; ")) +
           ",\"score\":" + std::to_string(st.proposal.score) +
           ",\"rationale\":" + quoted(st.proposal.rationale) +
           ",\"explain\":" + quoted(st.proposal.explain) +
           ",\"preview\":" + quoted(st.previewText) + "}";
    out += ",\"entries\":[";
    first = true;
    for (const cmddata::SearchEntry& e : shown) {
        if (!first) out += ",";
        first = false;
        const char* kindName =
            e.kind == cmddata::EntryKind::Command ? "command"
            : e.kind == cmddata::EntryKind::Macro ? "macro"
            : e.kind == cmddata::EntryKind::Preset ? "preset"
                                                   : "template";
        out += "{\"kind\":" + quoted(kindName) +
               ",\"kindIdx\":" +
               std::to_string(static_cast<int>(e.kind)) +
               ",\"key\":" + quoted(cmddata::entry_key(e.kind, e.name)) +
               ",\"name\":" + quoted(e.name) +
               ",\"description\":" + quoted(e.description) +
               ",\"tagsText\":" + quoted(joinList(e.tags)) +
               ",\"note\":" + quoted(e.note) +
               ",\"locked\":" + (e.locked ? "true" : "false") +
               ",\"favorite\":" + (e.favorite ? "true" : "false") +
               ",\"detailText\":" + quoted(detail(e)) + "}";
    }
    out += "],\"expansion\":[";
    first = true;
    for (const cmddata::CommandLine& line : st.expansion) {
        if (!first) out += ",";
        first = false;
        std::string text = line.command;
        for (const std::string& arg : line.arguments)
            text += " " + arg;
        out += "{\"command\":" + quoted(line.command) +
               ",\"argumentsText\":" +
               quoted(joinList(line.arguments, " ")) +
               ",\"text\":" + quoted(text) + "}";
    }
    out += "],\"captured\":" +
           std::string(st.captured ? "true" : "false");
    out += ",\"hasPreview\":" +
           std::string(st.hasPreview ? "true" : "false");
    out += ",\"count\":" + std::to_string(st.entries.size());
    out += ",\"changed\":" + std::to_string(st.changedCount);
    out += ",\"already\":" + std::to_string(st.alreadyCount);
    out += ",\"add\":" + std::to_string(st.addCount);
    out += ",\"update\":" + std::to_string(st.updateCount);
    out += ",\"remove\":" + std::to_string(st.removeCount);
    out += ",\"lockedLive\":" + std::to_string(st.lockedCount);
    out += ",\"lockedLibrary\":" + std::to_string(st.lockedCount);
    out += ",\"sessionLockedCount\":" +
           std::to_string(st.lockedCount);
    out += ",\"stale\":" + std::to_string(st.staleCount);
    out += ",\"canApply\":" +
           std::string(st.canApply ? "true" : "false");
    out += ",\"canUndo\":" + std::string(st.canUndo ? "true" : "false");
    out += ",\"canRedo\":" + std::string(st.canRedo ? "true" : "false");
    out += ",\"canSessionUndo\":" +
           std::string(st.canSessionUndo ? "true" : "false");
    out += ",\"canSessionRedo\":" +
           std::string(st.canSessionRedo ? "true" : "false");
    out += ",\"profilePersisted\":true,\"livePersisted\":true";
    out += ",\"sessionPersisted\":false";
    out += ",\"rows\":[";
    bool firstRow = true;
    for (const CmddataEntry& entry : st.entries) {
        if (!firstRow) out += ",";
        firstRow = false;
        out += "{\"kind\":" + quoted(entry.kind);
        out += ",\"recordId\":" + quoted(entry.recordId);
        out += ",\"identity\":" +
               quoted(entry.kind + ":" + entry.recordId);
        out += ",\"name\":" + quoted(entry.name);
        out += ",\"profilePresent\":" +
               std::string(entry.profileRecord ? "true" : "false");
        out += ",\"livePresent\":" +
               std::string(entry.liveRecord ? "true" : "false");
        out += ",\"liveLocked\":" +
               std::string(entry.liveLocked ? "true" : "false");
        out += ",\"changed\":" +
               std::string(entry.changed ? "true" : "false");
        out += ",\"stale\":" +
               std::string(entry.stale ? "true" : "false");
        out += ",\"role\":" +
               quoted(st.hasPreview ? entry.role : std::string());
        out += "}";
    }
    out += "]}";
    return out;
}

}  // namespace lumen::engine

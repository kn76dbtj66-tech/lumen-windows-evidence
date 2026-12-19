// Macrodata adoption in ShowEngine (CP451, profile CP404).
// Declared inert macro-library layer: profile macros are copied by
// identity into the live layer only through the explicit session
// below. No macro/trigger is executed, no listener/scheduler/
// dispatcher exists, trigger type/value are opaque data and are
// never mapped to programmer values or commands. TX OFF.
#include "lumen/engine/show_engine.hpp"

#include <algorithm>
#include <cstdio>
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
               bool allowEmpty = false) {
    if (text.size() > cap || (!allowEmpty && text.empty()) ||
        !validUtf8(text))
        return false;
    for (const unsigned char c : text)
        if (c < 0x20 || c == 0x7f) return false;
    return true;
}
bool canonicalMacro(macrodata::Macro& m) {
    m.id = trim(m.id);
    m.name = trim(m.name);
    m.description = trim(m.description);
    m.note = trim(m.note);
    if (!validText(m.id, 128) || !validText(m.name, 128) ||
        !validText(m.description, 512, true) ||
        !validText(m.note, 512, true) || m.tags.size() > 32 ||
        m.triggers.size() > 64)
        return false;
    for (std::string& tag : m.tags) {
        tag = trim(tag);
        if (!validText(tag, 32)) return false;
    }
    for (macrodata::Trigger& t : m.triggers) {
        t.id = trim(t.id);
        t.type = trim(t.type);
        t.value = trim(t.value);
        if (!validText(t.id, 64) || !validText(t.type, 64) ||
            !validText(t.value, 256, true))
            return false;
    }
    return true;
}
bool canonicalQuery(macrodata::Query& q) {
    q.text = trim(q.text);
    q.tag = trim(q.tag);
    const int sort = static_cast<int>(q.sort_by);
    return validText(q.text, 128, true) && validText(q.tag, 32, true) &&
           sort >= 0 && sort <= 4;
}
bool canonicalProfile(MacrodataProfile& profile) {
    profile.id = trim(profile.id);
    profile.name = trim(profile.name);
    if (!validText(profile.id, 64) || !validText(profile.name, 128) ||
        profile.registry.size() > 256 ||
        profile.registry.templates().size() > 128 ||
        profile.registry.presets().size() > 64 ||
        profile.savedSearches.size() > 64 ||
        profile.teach.rejected_signatures.size() > 256 ||
        profile.teach.accepted > 1000000000u ||
        profile.teach.rejected > 1000000000u ||
        profile.teach.edited > 1000000000u)
        return false;
    macrodata::Registry registry;
    std::string error;
    for (macrodata::Macro m : profile.registry.all()) {
        if (!canonicalMacro(m) || !registry.add(std::move(m), &error))
            return false;
    }
    for (macrodata::MacroTemplate t : profile.registry.templates()) {
        t.id = trim(t.id);
        t.name = trim(t.name);
        if (!validText(t.id, 128) || !validText(t.name, 128) ||
            !canonicalMacro(t.macro) ||
            !registry.add_template(std::move(t), &error))
            return false;
    }
    for (macrodata::Preset preset : profile.registry.presets()) {
        preset.id = trim(preset.id);
        preset.name = trim(preset.name);
        preset.profile.id = trim(preset.profile.id);
        preset.profile.name = trim(preset.profile.name);
        if (!validText(preset.id, 128) ||
            !validText(preset.name, 128) ||
            !validText(preset.profile.id, 64) ||
            !validText(preset.profile.name, 128) ||
            preset.profile.macros.size() > 256)
            return false;
        for (macrodata::Macro& m : preset.profile.macros)
            if (!canonicalMacro(m)) return false;
        if (!registry.add_preset(std::move(preset), &error))
            return false;
    }
    profile.registry = std::move(registry);
    std::map<std::string, macrodata::Query> searches;
    for (const auto& entry : profile.savedSearches) {
        const std::string name = trim(entry.first);
        macrodata::Query q = entry.second;
        if (!validText(name, 64) || !canonicalQuery(q) ||
            !searches.emplace(name, q).second)
            return false;
    }
    profile.savedSearches = std::move(searches);
    for (const std::string& sig : profile.teach.rejected_signatures)
        if (!validText(sig, 4096)) return false;
    return true;
}
bool canonicalLive(std::vector<macrodata::Macro>& live) {
    if (live.size() > 256) return false;
    std::set<std::string> ids;
    for (macrodata::Macro& m : live) {
        if (!canonicalMacro(m) || !ids.insert(m.id).second)
            return false;
    }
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
std::string escList(const std::vector<std::string>& items) {
    if (items.empty()) return "-";
    std::string out;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i) out += ",";
        out += esc(items[i]);
    }
    return out;
}
bool unescList(const std::string& text, std::vector<std::string>& out) {
    out.clear();
    if (text == "-") return true;
    if (text.empty()) return false;
    for (const std::string& item : split(text, ',')) {
        std::string value;
        if (!unesc(item, value)) return false;
        out.push_back(value);
    }
    return true;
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
std::string macroJson(const macrodata::Macro& m) {
    std::string s = "{\"id\":" + quoted(m.id) +
        ",\"name\":" + quoted(m.name) +
        ",\"description\":" + quoted(m.description) +
        ",\"enabled\":" + (m.enabled ? "true" : "false") +
        ",\"locked\":" + (m.locked ? "true" : "false") +
        ",\"favorite\":" + (m.favorite ? "true" : "false") +
        ",\"note\":" + quoted(m.note) + ",\"tags\":[";
    for (std::size_t i = 0; i < m.tags.size(); ++i)
        s += (i ? "," : "") + quoted(m.tags[i]);
    s += "],\"triggers\":[";
    for (std::size_t i = 0; i < m.triggers.size(); ++i) {
        const auto& t = m.triggers[i];
        s += (i ? "," : "") + std::string("{\"id\":") + quoted(t.id) +
             ",\"type\":" + quoted(t.type) +
             ",\"value\":" + quoted(t.value) + ",\"enabled\":" +
             (t.enabled ? "true" : "false") + "}";
    }
    return s + "]}";
}
std::string encodeSnapshot(const MacrodataProfile& profile,
                           const std::vector<macrodata::Macro>& live) {
    std::string codec, liveCodec;
    const macrodata::Profile exported =
        profile.registry.export_profile(profile.id, profile.name);
    if (!macrodata::encode_profile(exported, codec).ok) return {};
    const macrodata::Profile liveProfile{"live", "Live", live};
    if (!macrodata::encode_profile(liveProfile, liveCodec).ok)
        return {};
    std::string out = "LUMEN-MACRODATA-UI/1\nP\t" + esc(profile.id) +
                      "\t" + esc(profile.name) + "\n";
    out += "profile " + std::to_string(codec.size()) + "\n" + codec;
    out += "live " + std::to_string(liveCodec.size()) + "\n" + liveCodec;
    for (const auto& t : profile.registry.templates()) {
        std::string one;
        const macrodata::Profile single{"template", t.name, {t.macro}};
        if (!macrodata::encode_profile(single, one).ok) return {};
        out += "template\t" + esc(t.id) + "\t" + esc(t.name) + "\t" +
               esc(one) + "\n";
    }
    for (const auto& preset : profile.registry.presets()) {
        std::string one;
        if (!macrodata::encode_profile(preset.profile, one).ok)
            return {};
        out += "preset\t" + esc(preset.id) + "\t" + esc(preset.name) +
               "\t" + esc(one) + "\n";
    }
    out += "teach\t" + std::to_string(profile.teach.accepted) + "\t" +
           std::to_string(profile.teach.rejected) + "\t" +
           std::to_string(profile.teach.edited) + "\t" +
           escList(profile.teach.rejected_signatures) + "\n";
    for (const auto& [name, q] : profile.savedSearches) {
        out += "saved-search\t" + esc(name) + "\t" + esc(q.text) +
               "\t" + esc(q.tag) + "\t" +
               std::to_string(q.enabled ? (*q.enabled ? 1 : 0) : -1) +
               "\t" + std::to_string(static_cast<int>(q.sort_by)) +
               "\t" + (q.ascending ? "1" : "0") + "\t" +
               (q.favorites_only ? "1" : "0") + "\t" +
               (q.locked_only ? "1" : "0") + "\n";
    }
    out += "end\n";
    return out;
}
}  // namespace

std::string ShowEngine::macrodataSnapshotEncode() const {
    return encodeSnapshot(macrodataProfile_, macrodataLive_);
}
bool ShowEngine::macrodataSnapshotDecode(
    const std::string& text, MacrodataProfile& profile,
    std::vector<macrodata::Macro>& live) const {
    if (text.size() > 1024 * 1024) return false;
    const std::string header = "LUMEN-MACRODATA-UI/1\n";
    if (text.rfind(header, 0) != 0) return false;
    std::size_t pos = header.size();
    auto readLine = [&](std::string& line) {
        const std::size_t eol = text.find('\n', pos);
        if (eol == std::string::npos) return false;
        line = text.substr(pos, eol - pos);
        pos = eol + 1;
        return true;
    };
    MacrodataProfile candidate;
    std::vector<macrodata::Macro> liveCandidate;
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
    macrodata::Profile decoded, liveDecoded;
    if (!macrodata::decode_profile(codec, decoded).ok ||
        decoded.id != candidate.id || decoded.name != candidate.name ||
        !macrodata::decode_profile(liveCodec, liveDecoded).ok ||
        liveDecoded.id != "live" || liveDecoded.name != "Live")
        return false;
    std::string error;
    for (macrodata::Macro& m : decoded.macros)
        if (!candidate.registry.add(std::move(m), &error))
            return false;
    liveCandidate = std::move(liveDecoded.macros);
    bool haveTeach = false, haveEnd = false;
    while (pos < text.size()) {
        if (!readLine(line)) return false;
        if (line == "end") {
            haveEnd = pos == text.size();
            break;
        }
        const auto fields = split(line, '\t');
        if (fields.empty()) return false;
        if ((fields[0] == "template" || fields[0] == "preset") &&
            fields.size() == 4 && !haveTeach) {
            std::string id, name, payload;
            macrodata::Profile single;
            if (!unesc(fields[1], id) || !unesc(fields[2], name) ||
                !unesc(fields[3], payload) ||
                !macrodata::decode_profile(payload, single).ok)
                return false;
            if (fields[0] == "template") {
                if (single.macros.size() != 1 ||
                    !candidate.registry.add_template(
                        {id, name, single.macros[0]}, &error))
                    return false;
            } else if (!candidate.registry.add_preset(
                           {id, name, single}, &error)) {
                return false;
            }
        } else if (fields[0] == "teach" && fields.size() == 5 &&
                   !haveTeach) {
            haveTeach = true;
            if (!parseCount(fields[1], candidate.teach.accepted) ||
                !parseCount(fields[2], candidate.teach.rejected) ||
                !parseCount(fields[3], candidate.teach.edited) ||
                !unescList(fields[4],
                           candidate.teach.rejected_signatures))
                return false;
        } else if (fields[0] == "saved-search" &&
                   fields.size() == 9 && haveTeach) {
            std::string name;
            macrodata::Query q;
            std::size_t sort = 0;
            if (!unesc(fields[1], name) || !unesc(fields[2], q.text) ||
                !unesc(fields[3], q.tag) ||
                (fields[4] != "-1" && fields[4] != "0" &&
                 fields[4] != "1") ||
                !parseCount(fields[5], sort) || sort > 4 ||
                (fields[6] != "0" && fields[6] != "1") ||
                (fields[7] != "0" && fields[7] != "1") ||
                (fields[8] != "0" && fields[8] != "1"))
                return false;
            if (fields[4] != "-1") q.enabled = fields[4] == "1";
            q.sort_by = static_cast<macrodata::SortField>(sort);
            q.ascending = fields[6] == "1";
            q.favorites_only = fields[7] == "1";
            q.locked_only = fields[8] == "1";
            if (!candidate.savedSearches.emplace(name, q).second)
                return false;
        } else {
            return false;
        }
    }
    if (!haveTeach || !haveEnd || !canonicalProfile(candidate) ||
        !canonicalLive(liveCandidate))
        return false;
    profile = std::move(candidate);
    live = std::move(liveCandidate);
    return true;
}
void ShowEngine::macrodataResetState() {
    macrodataProfile_ = MacrodataProfile{};
    macrodataLive_.clear();
    macrodataQuery_ = macrodata::Query{};
    macrodataBatch_ = macrodata::BatchResult{};
    macrodataImportResult_ = macrodata::ImportResult{};
    macrodataProposal_ = macrodata::MacroProposal{};
    macrodataPreviewText_.clear();
    macrodataReportText_.clear();
    macrodataCaptured_ = false;
    macrodataHasPreview_ = false;
    macrodataEntries_.clear();
    macrodataUndo_.clear();
    macrodataRedo_.clear();
    macrodataSessionUndo_.clear();
    macrodataSessionRedo_.clear();
}
void ShowEngine::macrodataCopyStateFrom(const ShowEngine& o) {
    macrodataProfile_ = o.macrodataProfile_;
    macrodataLive_ = o.macrodataLive_;
    macrodataQuery_ = o.macrodataQuery_;
    macrodataBatch_ = o.macrodataBatch_;
    macrodataImportResult_ = o.macrodataImportResult_;
    macrodataProposal_ = o.macrodataProposal_;
    macrodataPreviewText_ = o.macrodataPreviewText_;
    macrodataReportText_ = o.macrodataReportText_;
    macrodataCaptured_ = o.macrodataCaptured_;
    macrodataHasPreview_ = o.macrodataHasPreview_;
    macrodataEntries_ = o.macrodataEntries_;
    macrodataUndo_ = o.macrodataUndo_;
    macrodataRedo_ = o.macrodataRedo_;
    macrodataSessionUndo_ = o.macrodataSessionUndo_;
    macrodataSessionRedo_ = o.macrodataSessionRedo_;
}
void ShowEngine::macrodataRestoreState(
    MacrodataProfile profile, std::vector<macrodata::Macro> live) {
    macrodataResetState();
    macrodataProfile_ = std::move(profile);
    macrodataLive_ = std::move(live);
}
bool ShowEngine::commitMacrodataProfile(MacrodataProfile candidate) {
    if (!canonicalProfile(candidate)) return false;
    if (encodeSnapshot(macrodataProfile_, macrodataLive_) ==
        encodeSnapshot(candidate, macrodataLive_))
        return true;  // identical no-op: preview stays valid
    macrodataUndo_.push_back(macrodataProfile_);
    if (macrodataUndo_.size() > 32)
        macrodataUndo_.erase(macrodataUndo_.begin());
    macrodataRedo_.clear();
    macrodataProfile_ = std::move(candidate);
    if (macrodataCaptured_) macrodataHasPreview_ = false;
    bump(ChangeDomain::Macrodata);
    return true;
}
void ShowEngine::clearMacrodataSession() {
    macrodataCaptured_ = false;
    macrodataHasPreview_ = false;
    macrodataEntries_.clear();
}
bool ShowEngine::macrodataAddMacro(const macrodata::Macro& macro) {
    MacrodataProfile candidate = macrodataProfile_;
    macrodata::Macro item = macro;
    std::string error;
    if (!canonicalMacro(item) ||
        !candidate.registry.add(std::move(item), &error))
        return false;
    return commitMacrodataProfile(std::move(candidate));
}
bool ShowEngine::macrodataReplaceMacro(const macrodata::Macro& macro) {
    MacrodataProfile candidate = macrodataProfile_;
    macrodata::Macro item = macro;
    std::string error;
    if (!canonicalMacro(item) ||
        !candidate.registry.replace(std::move(item), &error))
        return false;
    return commitMacrodataProfile(std::move(candidate));
}
bool ShowEngine::macrodataRemoveMacro(const std::string& id) {
    MacrodataProfile candidate = macrodataProfile_;
    std::string error;
    if (!candidate.registry.erase(trim(id), &error)) return false;
    return commitMacrodataProfile(std::move(candidate));
}
bool ShowEngine::macrodataSetEnabled(const std::string& id, bool value) {
    MacrodataProfile candidate = macrodataProfile_;
    std::string error;
    if (!candidate.registry.set_enabled(trim(id), value, &error))
        return false;
    return commitMacrodataProfile(std::move(candidate));
}
bool ShowEngine::macrodataSetLocked(const std::string& id, bool value) {
    MacrodataProfile candidate = macrodataProfile_;
    std::string error;
    if (!candidate.registry.set_locked(trim(id), value, &error))
        return false;
    return commitMacrodataProfile(std::move(candidate));
}
bool ShowEngine::macrodataSetFavorite(const std::string& id, bool value) {
    MacrodataProfile candidate = macrodataProfile_;
    std::string error;
    if (!candidate.registry.set_favorite(trim(id), value, &error))
        return false;
    return commitMacrodataProfile(std::move(candidate));
}
bool ShowEngine::macrodataSetNote(const std::string& id,
                                  const std::string& note) {
    MacrodataProfile candidate = macrodataProfile_;
    std::string error;
    if (!candidate.registry.set_note(trim(id), trim(note), &error))
        return false;
    return commitMacrodataProfile(std::move(candidate));
}
bool ShowEngine::macrodataMoveMacro(const std::string& id, int newIndex) {
    if (newIndex < 0) return false;
    MacrodataProfile candidate = macrodataProfile_;
    std::string error;
    if (!candidate.registry.move(
            trim(id), static_cast<std::size_t>(newIndex), &error))
        return false;
    return commitMacrodataProfile(std::move(candidate));
}
bool ShowEngine::macrodataRenameMacro(const std::string& id,
                                      const std::string& newId) {
    MacrodataProfile candidate = macrodataProfile_;
    std::string error;
    if (!candidate.registry.rename_id(trim(id), trim(newId), &error))
        return false;
    return commitMacrodataProfile(std::move(candidate));
}
bool ShowEngine::macrodataDuplicateMacro(const std::string& id,
                                         const std::string& newId) {
    MacrodataProfile candidate = macrodataProfile_;
    std::string error;
    if (!candidate.registry.duplicate(trim(id), trim(newId), &error))
        return false;
    return commitMacrodataProfile(std::move(candidate));
}
bool ShowEngine::macrodataAddTemplate(const std::string& templateId,
                                      const std::string& name,
                                      const std::string& macroId) {
    MacrodataProfile candidate = macrodataProfile_;
    std::string error;
    if (!candidate.registry.add_template_from_macro(
            trim(templateId), trim(name), trim(macroId), &error))
        return false;
    return commitMacrodataProfile(std::move(candidate));
}
bool ShowEngine::macrodataInstantiateTemplate(
    const std::string& templateId, const std::string& newId) {
    MacrodataProfile candidate = macrodataProfile_;
    std::string error;
    if (!candidate.registry.instantiate_template(
            trim(templateId), trim(newId), nullptr, &error))
        return false;
    return commitMacrodataProfile(std::move(candidate));
}
bool ShowEngine::macrodataRemoveTemplate(const std::string& templateId) {
    MacrodataProfile candidate = macrodataProfile_;
    std::string error;
    if (!candidate.registry.erase_template(trim(templateId), &error))
        return false;
    return commitMacrodataProfile(std::move(candidate));
}
bool ShowEngine::macrodataRenameTemplate(const std::string& templateId,
                                         const std::string& newName) {
    MacrodataProfile candidate = macrodataProfile_;
    std::string error;
    if (!candidate.registry.rename_template(
            trim(templateId), trim(newName), &error))
        return false;
    return commitMacrodataProfile(std::move(candidate));
}
bool ShowEngine::macrodataApplyPreset(const std::string& presetId,
                                      bool replace) {
    MacrodataProfile candidate = macrodataProfile_;
    std::string error;
    if (!candidate.registry.apply_preset(trim(presetId), replace, &error))
        return false;
    return commitMacrodataProfile(std::move(candidate));
}
bool ShowEngine::macrodataBatch(const std::vector<std::string>& ids,
                                const std::string& op,
                                const std::string& valueText,
                                int valueInt) {
    if (ids.size() > 512) return false;
    std::vector<std::string> trimmed;
    for (const std::string& id : ids) trimmed.push_back(trim(id));
    MacrodataProfile candidate = macrodataProfile_;
    std::string error;
    macrodataBatch_ = candidate.registry.batch(
        trimmed, trim(op), valueText, valueInt, &error);
    if (!macrodataBatch_.valid) {
        bump(ChangeDomain::Macrodata);
        return false;
    }
    const bool ok = commitMacrodataProfile(std::move(candidate));
    if (ok) bump(ChangeDomain::Macrodata);
    return ok;
}
bool ShowEngine::macrodataReport(int format) {
    std::string error;
    auto report = macrodataProfile_.registry.report(format, &error);
    if (!report) return false;
    macrodataReportText_ = std::move(*report);
    bump(ChangeDomain::Macrodata);
    return true;
}
bool ShowEngine::macrodataImportData(const std::string& encoded,
                                     int policy) {
    if (encoded.size() > 1024 * 1024 || policy < 0 || policy > 3)
        return false;
    macrodata::Profile decoded;
    if (!macrodata::decode_profile(encoded, decoded).ok) {
        macrodataImportResult_ = macrodata::ImportResult{};
        bump(ChangeDomain::Macrodata);
        return false;
    }
    MacrodataProfile candidate = macrodataProfile_;
    std::string error;
    const bool ok = candidate.registry.import_profile_policy(
        decoded, static_cast<macrodata::ImportPolicy>(policy),
        &macrodataImportResult_, &error);
    if (!ok) {
        bump(ChangeDomain::Macrodata);
        return false;
    }
    const bool committed = commitMacrodataProfile(std::move(candidate));
    if (committed) bump(ChangeDomain::Macrodata);
    return committed;
}
std::string ShowEngine::macrodataExportData() const {
    std::string encoded;
    const macrodata::Profile exported =
        macrodataProfile_.registry.export_profile(
            macrodataProfile_.id, macrodataProfile_.name);
    return macrodata::encode_profile(exported, encoded).ok
               ? encoded
               : std::string();
}
bool ShowEngine::macrodataSetProfileName(const std::string& name) {
    MacrodataProfile candidate = macrodataProfile_;
    candidate.name = trim(name);
    return commitMacrodataProfile(std::move(candidate));
}
bool ShowEngine::macrodataSearch(const std::string& text,
                                 const std::string& tag,
                                 int enabledFilter, int sortIdx,
                                 bool descending, bool favoritesOnly,
                                 bool lockedOnly) {
    if (enabledFilter < -1 || enabledFilter > 1 || sortIdx < 0 ||
        sortIdx > 4)
        return false;
    macrodata::Query q;
    q.text = text;
    q.tag = tag;
    if (enabledFilter >= 0) q.enabled = enabledFilter != 0;
    q.sort_by = static_cast<macrodata::SortField>(sortIdx);
    q.ascending = !descending;
    q.favorites_only = favoritesOnly;
    q.locked_only = lockedOnly;
    if (!canonicalQuery(q)) return false;
    macrodataQuery_ = std::move(q);
    bump(ChangeDomain::Macrodata);
    return true;
}
bool ShowEngine::macrodataSaveSearch(const std::string& name) {
    MacrodataProfile candidate = macrodataProfile_;
    candidate.savedSearches[trim(name)] = macrodataQuery_;
    return commitMacrodataProfile(std::move(candidate));
}
bool ShowEngine::macrodataApplySavedSearch(const std::string& name) {
    const auto found =
        macrodataProfile_.savedSearches.find(trim(name));
    if (found == macrodataProfile_.savedSearches.end()) return false;
    macrodataQuery_ = found->second;
    bump(ChangeDomain::Macrodata);
    return true;
}
bool ShowEngine::macrodataDeleteSavedSearch(const std::string& name) {
    MacrodataProfile candidate = macrodataProfile_;
    if (candidate.savedSearches.erase(trim(name)) == 0) return false;
    return commitMacrodataProfile(std::move(candidate));
}
bool ShowEngine::macrodataPropose(const std::string& purpose,
                                  const std::vector<std::string>& tags,
                                  int triggerCount, bool enabled) {
    if (tags.size() > 32) return false;
    macrodata::MacroRequest request;
    request.purpose = trim(purpose);
    if (request.purpose.size() > 64) return false;
    for (const std::string& tag : tags) {
        request.tags.push_back(trim(tag));
        if (!validText(request.tags.back(), 32)) return false;
    }
    request.trigger_count = triggerCount;
    request.enabled = enabled;
    macrodataProposal_ = macrodata::propose_macro(
        macrodataProfile_.registry, request, macrodataProfile_.teach);
    macrodataPreviewText_.clear();
    bump(ChangeDomain::Macrodata);
    return macrodataProposal_.valid;
}
bool ShowEngine::macrodataPreviewProposal(const std::string& macroId) {
    if (!macrodataProposal_.valid) return false;
    macrodata::Macro candidate = macrodataProposal_.macro;
    const std::string id = trim(macroId);
    if (!id.empty()) candidate.id = id;
    if (!canonicalMacro(candidate)) return false;
    macrodataPreviewText_ =
        macrodata::preview_macro(macrodataProfile_.registry, candidate) +
        " · " + macrodataProposal_.explain;
    bump(ChangeDomain::Macrodata);
    return true;
}
bool ShowEngine::macrodataApplyProposal(const std::string& macroId) {
    if (!macrodataProposal_.valid) return false;
    macrodata::Macro candidate = macrodataProposal_.macro;
    const std::string id = trim(macroId);
    if (!id.empty()) candidate.id = id;
    candidate.locked = false;
    if (!macrodataAddMacro(candidate)) return false;
    macrodataPreviewText_ =
        "apply: macro " + candidate.id +
        " inserita nel profilo motore (annullabile), mai eseguita, "
        "layer macro-library solo con sessione esplicita, TX OFF";
    bump(ChangeDomain::Macrodata);
    return true;
}
bool ShowEngine::macrodataTeach(int mode) {
    if (mode < 0 || mode > 2) return false;
    MacrodataProfile candidate = macrodataProfile_;
    if (mode == 0) {
        ++candidate.teach.accepted;
    } else if (mode == 1) {
        ++candidate.teach.rejected;
        if (macrodataProposal_.valid) {
            candidate.teach.rejected_signatures.push_back(
                macrodata::macro_signature(macrodataProposal_.macro));
            while (candidate.teach.rejected_signatures.size() > 256)
                candidate.teach.rejected_signatures.erase(
                    candidate.teach.rejected_signatures.begin());
        }
    } else {
        ++candidate.teach.edited;
    }
    return commitMacrodataProfile(std::move(candidate));
}
std::vector<MacrodataEntry> ShowEngine::buildMacrodataEntries() const {
    std::vector<MacrodataEntry> out;
    std::map<std::string, macrodata::Macro> liveById;
    for (const macrodata::Macro& m : macrodataLive_)
        liveById.emplace(m.id, m);
    std::set<std::string> seen;
    for (const macrodata::Macro& m : macrodataProfile_.registry.all()) {
        MacrodataEntry e;
        e.macroId = m.id;
        e.name = m.name;
        e.profileMacro = m;
        const auto found = liveById.find(m.id);
        if (found != liveById.end()) e.liveMacro = found->second;
        seen.insert(m.id);
        if (!e.liveMacro) {
            e.role = "add";
            e.changed = true;
        } else if (*e.liveMacro == m) {
            e.role = "already";
        } else if (e.liveMacro->locked) {
            e.role = "locked-live";
            e.changed = true;
        } else {
            e.role = "update";
            e.changed = true;
        }
        out.push_back(std::move(e));
    }
    for (const macrodata::Macro& m : macrodataLive_) {
        if (seen.count(m.id)) continue;
        MacrodataEntry e;
        e.macroId = m.id;
        e.name = m.name;
        e.liveMacro = m;
        e.role = m.locked ? "locked-live" : "remove";
        e.changed = true;
        out.push_back(std::move(e));
    }
    return out;
}
MacrodataEntry ShowEngine::macrodataEntryComputed(
    const MacrodataEntry& stored) const {
    MacrodataEntry e = stored;
    const macrodata::Macro* profile =
        macrodataProfile_.registry.find(e.macroId);
    std::optional<macrodata::Macro> currentProfile;
    if (profile) currentProfile = *profile;
    std::optional<macrodata::Macro> currentLive;
    for (const macrodata::Macro& m : macrodataLive_)
        if (m.id == e.macroId) currentLive = m;
    e.stale = macrodataHasPreview_ &&
              (currentProfile != e.profileMacro ||
               currentLive != e.liveMacro);
    e.changed = macrodataHasPreview_ && e.role != "already";
    return e;
}
void ShowEngine::pushMacrodataSessionUndo() {
    MacrodataSnapshot snap;
    snap.captured = macrodataCaptured_;
    snap.hasPreview = macrodataHasPreview_;
    snap.entries = macrodataEntries_;
    snap.liveRestore = macrodataLive_;
    snap.liveGuard = macrodataLive_;
    snap.guardLive = false;
    macrodataSessionUndo_.push_back(std::move(snap));
    if (macrodataSessionUndo_.size() > 32)
        macrodataSessionUndo_.erase(macrodataSessionUndo_.begin());
    macrodataSessionRedo_.clear();
}
void ShowEngine::restoreMacrodataSnapshot(
    const MacrodataSnapshot& snap) {
    macrodataCaptured_ = snap.captured;
    macrodataHasPreview_ = snap.hasPreview;
    macrodataEntries_ = snap.entries;
    macrodataLive_ = snap.liveRestore;
    bump(ChangeDomain::Macrodata);
}
bool ShowEngine::macrodataCapture() {
    pushMacrodataSessionUndo();
    macrodataEntries_ = buildMacrodataEntries();
    macrodataCaptured_ = true;
    macrodataHasPreview_ = true;
    bump(ChangeDomain::Macrodata);
    return true;
}
bool ShowEngine::macrodataPreview() {
    if (!macrodataCaptured_) return false;
    pushMacrodataSessionUndo();
    macrodataEntries_ = buildMacrodataEntries();
    macrodataHasPreview_ = true;
    bump(ChangeDomain::Macrodata);
    return true;
}
bool ShowEngine::macrodataClearPreview() {
    if (!macrodataCaptured_ || !macrodataHasPreview_) return false;
    pushMacrodataSessionUndo();
    macrodataHasPreview_ = false;
    bump(ChangeDomain::Macrodata);
    return true;
}
bool ShowEngine::macrodataApply() {
    if (!macrodataCaptured_ || !macrodataHasPreview_) return false;
    const MacrodataState st = macrodataState();
    if (!st.canApply) return false;
    pushMacrodataSessionUndo();
    // Atomic data copy only: live layer becomes the profile macros.
    // Programmer, output layers and triggers are never touched.
    macrodataLive_ = macrodataProfile_.registry.all();
    macrodataEntries_ = buildMacrodataEntries();
    macrodataHasPreview_ = true;
    // The undo record now guards the applied live state: undo/redo
    // refuse if the live layer moved in the meantime (no-clobber).
    if (!macrodataSessionUndo_.empty()) {
        macrodataSessionUndo_.back().liveGuard = macrodataLive_;
        macrodataSessionUndo_.back().guardLive = true;
    }
    bump(ChangeDomain::Macrodata);
    return true;
}
bool ShowEngine::macrodataDiscard() {
    if (!macrodataCaptured_) return false;
    pushMacrodataSessionUndo();
    clearMacrodataSession();
    bump(ChangeDomain::Macrodata);
    return true;
}
bool ShowEngine::macrodataSessionUndo() {
    if (macrodataSessionUndo_.empty()) return false;
    const MacrodataSnapshot snap = macrodataSessionUndo_.back();
    if (snap.guardLive && macrodataLive_ != snap.liveGuard)
        return false;
    MacrodataSnapshot redo;
    redo.captured = macrodataCaptured_;
    redo.hasPreview = macrodataHasPreview_;
    redo.entries = macrodataEntries_;
    redo.liveRestore = macrodataLive_;
    redo.liveGuard = snap.liveRestore;
    redo.guardLive = snap.guardLive;
    macrodataSessionUndo_.pop_back();
    macrodataSessionRedo_.push_back(std::move(redo));
    if (macrodataSessionRedo_.size() > 32)
        macrodataSessionRedo_.erase(macrodataSessionRedo_.begin());
    restoreMacrodataSnapshot(snap);
    return true;
}
bool ShowEngine::macrodataSessionRedo() {
    if (macrodataSessionRedo_.empty()) return false;
    const MacrodataSnapshot snap = macrodataSessionRedo_.back();
    if (snap.guardLive && macrodataLive_ != snap.liveGuard)
        return false;
    MacrodataSnapshot undo;
    undo.captured = macrodataCaptured_;
    undo.hasPreview = macrodataHasPreview_;
    undo.entries = macrodataEntries_;
    undo.liveRestore = macrodataLive_;
    undo.liveGuard = snap.liveRestore;
    undo.guardLive = snap.guardLive;
    macrodataSessionRedo_.pop_back();
    macrodataSessionUndo_.push_back(std::move(undo));
    if (macrodataSessionUndo_.size() > 32)
        macrodataSessionUndo_.erase(macrodataSessionUndo_.begin());
    restoreMacrodataSnapshot(snap);
    return true;
}
bool ShowEngine::macrodataUndo() {
    if (macrodataUndo_.empty()) return false;
    macrodataRedo_.push_back(macrodataProfile_);
    macrodataProfile_ = macrodataUndo_.back();
    macrodataUndo_.pop_back();
    if (macrodataCaptured_) macrodataHasPreview_ = false;
    bump(ChangeDomain::Macrodata);
    return true;
}
bool ShowEngine::macrodataRedo() {
    if (macrodataRedo_.empty()) return false;
    macrodataUndo_.push_back(macrodataProfile_);
    macrodataProfile_ = macrodataRedo_.back();
    macrodataRedo_.pop_back();
    if (macrodataCaptured_) macrodataHasPreview_ = false;
    bump(ChangeDomain::Macrodata);
    return true;
}
MacrodataState ShowEngine::macrodataState() const {
    MacrodataState st;
    st.captured = macrodataCaptured_;
    st.hasPreview = macrodataCaptured_ && macrodataHasPreview_;
    st.profile = macrodataProfile_;
    st.live = macrodataLive_;
    st.canUndo = !macrodataUndo_.empty();
    st.canRedo = !macrodataRedo_.empty();
    st.canSessionUndo = !macrodataSessionUndo_.empty();
    st.canSessionRedo = !macrodataSessionRedo_.empty();
    st.batch = macrodataBatch_;
    st.importResult = macrodataImportResult_;
    st.proposal = macrodataProposal_;
    st.previewText = macrodataPreviewText_;
    st.reportText = macrodataReportText_;
    if (!macrodataCaptured_) return st;
    std::set<std::string> capturedIds;
    for (const MacrodataEntry& stored : macrodataEntries_) {
        MacrodataEntry e = macrodataEntryComputed(stored);
        capturedIds.insert(e.macroId);
        if (st.hasPreview) {
            if (e.changed) ++st.changedCount;
            if (e.role == "already") ++st.alreadyCount;
            if (e.role == "add") ++st.addCount;
            if (e.role == "update") ++st.updateCount;
            if (e.role == "remove") ++st.removeCount;
            if (e.role == "locked-live") ++st.lockedCount;
            if (e.stale) ++st.staleCount;
        }
        st.entries.push_back(std::move(e));
    }
    if (st.hasPreview) {
        // Identities outside the captured union moved too.
        for (const macrodata::Macro& m :
             macrodataProfile_.registry.all())
            if (!capturedIds.count(m.id)) ++st.staleCount;
        for (const macrodata::Macro& m : macrodataLive_)
            if (!capturedIds.count(m.id)) ++st.staleCount;
    }
    st.canApply = st.hasPreview && st.staleCount == 0 &&
                  st.lockedCount == 0 && st.changedCount > 0;
    return st;
}
std::string ShowEngine::macrodataStateJson() const {
    const MacrodataState st = macrodataState();
    const auto all = st.profile.registry.all();
    const auto shown = st.profile.registry.query(macrodataQuery_);
    const auto stats = st.profile.registry.stats();
    const std::string snapshot = macrodataSnapshotEncode();
    MacrodataProfile restored;
    std::vector<macrodata::Macro> restoredLive;
    const bool codecOk =
        macrodataSnapshotDecode(snapshot, restored, restoredLive) &&
        encodeSnapshot(restored, restoredLive) == snapshot;
    std::size_t enabledCount = 0, triggerCount = 0;
    for (const macrodata::Macro& m : all) {
        if (m.enabled) ++enabledCount;
        triggerCount += m.triggers.size();
    }
    std::string out = "{\"txOff\":true,\"engineOwned\":true";
    out += ",\"physicalOutputEnabled\":false,\"priority\":40";
    out += ",\"layer\":\"macro-library-inert\"";
    out += ",\"macroCount\":" + std::to_string(all.size());
    out += ",\"shownMacros\":" + std::to_string(shown.size());
    out += ",\"enabledCount\":" + std::to_string(enabledCount);
    out += ",\"triggerCount\":" + std::to_string(triggerCount);
    out += ",\"liveCount\":" + std::to_string(st.live.size());
    out += ",\"templateCount\":" +
           std::to_string(st.profile.registry.templates().size());
    out += ",\"presetCount\":" +
           std::to_string(st.profile.registry.presets().size());
    out += ",\"encodedBytes\":" + std::to_string(snapshot.size());
    out += ",\"snapshotBytes\":" + std::to_string(snapshot.size());
    out += ",\"exportBytes\":" +
           std::to_string(macrodataExportData().size());
    out += ",\"codecOk\":" + std::string(codecOk ? "true" : "false");
    out += ",\"lockedCount\":" + std::to_string(stats.locked);
    out += ",\"favoriteCount\":" + std::to_string(stats.favorites);
    out += ",\"issueCount\":" + std::to_string(stats.issue_count);
    out += ",\"diagnostics\":[";
    for (std::size_t i = 0; i < stats.diagnostics.size(); ++i)
        out += (i ? "," : "") + quoted(stats.diagnostics[i]);
    out += "],\"registryOrder\":[";
    const auto order = st.profile.registry.registry_order();
    for (std::size_t i = 0; i < order.size(); ++i)
        out += (i ? "," : "") + quoted(order[i]);
    out += "],\"profile\":{\"id\":" + quoted(st.profile.id) +
           ",\"name\":" + quoted(st.profile.name) + "}";
    out += ",\"macros\":[";
    for (std::size_t i = 0; i < shown.size(); ++i)
        out += (i ? "," : "") + macroJson(shown[i]);
    out += "],\"liveMacros\":[";
    for (std::size_t i = 0; i < st.live.size(); ++i)
        out += (i ? "," : "") + macroJson(st.live[i]);
    out += "],\"templates\":[";
    const auto templates = st.profile.registry.templates();
    for (std::size_t i = 0; i < templates.size(); ++i) {
        if (i) out += ",";
        out += "{\"id\":" + quoted(templates[i].id) +
               ",\"name\":" + quoted(templates[i].name) +
               ",\"macroName\":" + quoted(templates[i].macro.name) +
               ",\"macroId\":" + quoted(templates[i].macro.id) +
               ",\"triggerCount\":" +
               std::to_string(templates[i].macro.triggers.size()) + "}";
    }
    out += "],\"presets\":[";
    const auto presets = st.profile.registry.presets();
    for (std::size_t i = 0; i < presets.size(); ++i) {
        if (i) out += ",";
        out += "{\"id\":" + quoted(presets[i].id) +
               ",\"name\":" + quoted(presets[i].name) +
               ",\"macroCount\":" +
               std::to_string(presets[i].profile.macros.size()) + "}";
    }
    out += "],\"batch\":{\"valid\":" +
           std::string(st.batch.valid ? "true" : "false") +
           ",\"changed\":" + std::to_string(st.batch.changed) +
           ",\"locked\":" + std::to_string(st.batch.locked) +
           ",\"missing\":" + std::to_string(st.batch.missing) +
           ",\"skipped\":" + std::to_string(st.batch.skipped) + "}";
    out += ",\"importResult\":{\"valid\":" +
           std::string(st.importResult.valid ? "true" : "false") +
           ",\"added\":" + std::to_string(st.importResult.added) +
           ",\"replaced\":" + std::to_string(st.importResult.replaced) +
           ",\"renamed\":" + std::to_string(st.importResult.renamed) +
           ",\"skipped\":" + std::to_string(st.importResult.skipped) + "}";
    out += ",\"proposal\":{\"valid\":" +
           std::string(st.proposal.valid ? "true" : "false") +
           ",\"score\":" + std::to_string(st.proposal.score) +
           ",\"rationale\":" + quoted(st.proposal.rationale) +
           ",\"explain\":" + quoted(st.proposal.explain) +
           ",\"macro\":" + macroJson(st.proposal.macro) + "}";
    out += ",\"previewText\":" + quoted(st.previewText);
    out += ",\"reportText\":" + quoted(st.reportText);
    out += ",\"teachAccepted\":" +
           std::to_string(st.profile.teach.accepted);
    out += ",\"teachRejected\":" +
           std::to_string(st.profile.teach.rejected);
    out += ",\"teachEdited\":" + std::to_string(st.profile.teach.edited);
    out += ",\"savedSearches\":[";
    bool firstSaved = true;
    for (const auto& [name, q] : st.profile.savedSearches) {
        (void)q;
        out += (firstSaved ? "" : ",") + quoted(name);
        firstSaved = false;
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
    out += ",\"stale\":" + std::to_string(st.staleCount);
    out += ",\"canApply\":" + std::string(st.canApply ? "true" : "false");
    out += ",\"canUndo\":" + std::string(st.canUndo ? "true" : "false");
    out += ",\"canRedo\":" + std::string(st.canRedo ? "true" : "false");
    out += ",\"canSessionUndo\":" +
           std::string(st.canSessionUndo ? "true" : "false");
    out += ",\"canSessionRedo\":" +
           std::string(st.canSessionRedo ? "true" : "false");
    out += ",\"profilePersisted\":true,\"livePersisted\":true";
    out += ",\"sessionPersisted\":false,\"macrosExecuted\":false";
    out += ",\"rows\":[";
    bool first = true;
    for (const MacrodataEntry& e : st.entries) {
        if (!first) out += ",";
        first = false;
        out += "{\"macroId\":" + quoted(e.macroId);
        out += ",\"name\":" + quoted(e.name);
        out += ",\"profilePresent\":" +
               std::string(e.profileMacro ? "true" : "false");
        out += ",\"livePresent\":" +
               std::string(e.liveMacro ? "true" : "false");
        out += ",\"profileTriggers\":" +
               std::to_string(e.profileMacro
                                  ? e.profileMacro->triggers.size()
                                  : std::size_t{0});
        out += ",\"liveTriggers\":" +
               std::to_string(e.liveMacro
                                  ? e.liveMacro->triggers.size()
                                  : std::size_t{0});
        out += ",\"enabled\":" +
               std::string(e.profileMacro && e.profileMacro->enabled
                               ? "true"
                               : "false");
        out += ",\"changed\":" +
               std::string(e.changed ? "true" : "false");
        out += ",\"stale\":" + std::string(e.stale ? "true" : "false");
        out += ",\"role\":" +
               quoted(st.hasPreview ? e.role : std::string());
        out += "}";
    }
    out += "]}";
    return out;
}

}  // namespace lumen::engine

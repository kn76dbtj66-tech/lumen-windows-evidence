// Userdata adoption in ShowEngine (S27.91 profile).
// Declared inert user-library layer: profile records are copied
// by identity (kind:id) into the live layer only through the
// explicit session below. Locale/theme/preferences are descriptive
// data: nothing is rendered, no current operator/locale/theme is
// set, no login/authentication is performed, no credential is
// stored (core refuses credential-like preference keys; the
// SHOWEXEC snapshot is an envelope, not encryption), and saved
// session records trigger nothing. TX OFF.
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
// Canonical Store: engine caps + exact core codec round-trip
// (validates ids/names/locale/theme/tags/preference keys incl.
// credential-like refusal, session references/timestamps, order).
bool canonicalStore(userdata::Store& store) {
    if (store.profile_count() > 256 ||
        store.template_count() > 128 ||
        store.session_count() > 256)
        return false;
    const std::string codec = store.export_data();
    if (codec.size() > 512 * 1024) return false;
    userdata::Store restored;
    std::string error;
    if (!restored.import_data(codec, &error) ||
        restored.export_data() != codec)
        return false;
    store = std::move(restored);
    return true;
}
bool canonicalFilter(UserdataSavedSearch& search) {
    search.filter.text = trim(search.filter.text);
    search.filter.locale = trim(search.filter.locale);
    search.filter.tag = trim(search.filter.tag);
    return validText(search.filter.text, 128, true) &&
           validText(search.filter.locale, 32, true) &&
           validText(search.filter.tag, 64, true) &&
           search.sortIdx >= 0 && search.sortIdx <= 5;
}
bool canonicalProfile(UserdataProfile& profile) {
    profile.id = trim(profile.id);
    profile.name = trim(profile.name);
    if (!validText(profile.id, 64) ||
        !validText(profile.name, 128) ||
        profile.savedSearches.size() > 64 ||
        profile.teach.accepted > 1000000000u ||
        profile.teach.rejected > 1000000000u ||
        profile.teach.edited > 1000000000u ||
        profile.teach.rejected_signatures.size() > 64 ||
        !canonicalStore(profile.store))
        return false;
    std::set<std::string> signatures;
    for (std::string& sig : profile.teach.rejected_signatures) {
        sig = trim(sig);
        if (!validText(sig, 512) || !signatures.insert(sig).second)
            return false;
    }
    std::map<std::string, UserdataSavedSearch> searches;
    for (const auto& entry : profile.savedSearches) {
        const std::string name = trim(entry.first);
        UserdataSavedSearch search = entry.second;
        if (!validText(name, 64) || !canonicalFilter(search) ||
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
std::string prefsText(const userdata::StringMap& prefs) {
    std::string out;
    for (const auto& [key, value] : prefs) {
        if (!out.empty()) out += ";";
        out += key + "=" + value;
    }
    return out;
}
// Canonical record text per identity (exact comparison for
// session roles/stale; registry order is part of a profile
// record so a pure reorder previews as update).
std::string profileRecord(const userdata::Profile& p,
                          std::size_t order) {
    return "profile\t" + esc(p.id) + "\t" + esc(p.display_name) +
           "\t" + esc(p.locale) + "\t" + esc(p.theme) + "\t" +
           esc(joinList(p.tags)) + "\t" + esc(prefsText(p.preferences)) +
           "\t" + (p.locked ? "1" : "0") + "\t" +
           (p.favorite ? "1" : "0") + "\t" + esc(p.note) + "\t" +
           std::to_string(order);
}
std::string templateRecord(const userdata::ProfileTemplate& t) {
    return "template\t" + esc(t.id) + "\t" + esc(t.name) + "\t" +
           esc(t.locale) + "\t" + esc(t.theme) + "\t" +
           esc(joinList(t.tags)) + "\t" +
           esc(prefsText(t.preferences));
}
std::string sessionRecord(const userdata::Session& s) {
    return "session\t" + esc(s.id) + "\t" + esc(s.profile_id) +
           "\t" + esc(s.started_at) + "\t" + esc(s.last_seen_at);
}
struct RecordInfo {
    std::string kind, id, name, record;
    bool locked = false;
};
std::vector<RecordInfo> recordsOf(const userdata::Store& store) {
    std::vector<RecordInfo> out;
    const std::vector<userdata::Profile> profiles = store.profiles();
    for (std::size_t i = 0; i < profiles.size(); ++i)
        out.push_back({"profile", profiles[i].id,
                       profiles[i].display_name,
                       profileRecord(profiles[i], i),
                       profiles[i].locked});
    for (const userdata::ProfileTemplate& t : store.templates())
        out.push_back({"template", t.id, t.name,
                       templateRecord(t), false});
    for (const userdata::Session& s : store.sessions())
        out.push_back({"session", s.id, s.profile_id,
                       sessionRecord(s), false});
    return out;
}
std::string profileJson(const userdata::Profile& p,
                        std::size_t sessions) {
    std::string s = "{\"id\":" + quoted(p.id) +
        ",\"displayName\":" + quoted(p.display_name) +
        ",\"locale\":" + quoted(p.locale) +
        ",\"theme\":" + quoted(p.theme) +
        ",\"tagsText\":" + quoted(joinList(p.tags)) +
        ",\"preferencesText\":" + quoted(prefsText(p.preferences)) +
        ",\"locked\":" + (p.locked ? "true" : "false") +
        ",\"favorite\":" + (p.favorite ? "true" : "false") +
        ",\"note\":" + quoted(p.note) + ",\"tags\":[";
    for (std::size_t i = 0; i < p.tags.size(); ++i)
        s += (i ? "," : "") + quoted(p.tags[i]);
    s += "],\"sessionCount\":" + std::to_string(sessions) + "}";
    return s;
}
std::string encodeSnapshot(const UserdataProfile& profile,
                           const userdata::Store& live) {
    const std::string codec = profile.store.export_data();
    const std::string liveCodec = live.export_data();
    std::string out = "LUMEN-USERDATA-UI/1\nP\t" + esc(profile.id) +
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
        const userdata::ProfileFilter& f = search.filter;
        out += "saved-search\t" + esc(name) + "\t" + esc(f.text) +
               "\t" + esc(f.locale) + "\t" + esc(f.tag) + "\t" +
               std::to_string(search.sortIdx) + "\t" +
               (search.descending ? "1" : "0") + "\t" +
               (f.favorites_only ? "1" : "0") + "\t" +
               (f.locked_only ? "1" : "0") + "\t" +
               (f.has_sessions_only ? "1" : "0") + "\n";
    }
    out += "end\n";
    return out;
}
}  // namespace

std::string ShowEngine::userdataSnapshotEncode() const {
    return encodeSnapshot(userdataProfile_, userdataLive_);
}
bool ShowEngine::userdataSnapshotDecode(
    const std::string& text, UserdataProfile& profile,
    userdata::Store& live) const {
    // Cap is on the decoded snapshot; the SHOWEXEC hex line is
    // checked at 2 MiB before decode in show_engine.cpp.
    if (text.size() > 1024 * 1024) return false;
    const std::string header = "LUMEN-USERDATA-UI/1\n";
    if (text.rfind(header, 0) != 0) return false;
    std::size_t pos = header.size();
    auto readLine = [&](std::string& line) {
        const std::size_t eol = text.find('\n', pos);
        if (eol == std::string::npos) return false;
        line = text.substr(pos, eol - pos);
        pos = eol + 1;
        return true;
    };
    UserdataProfile candidate;
    userdata::Store liveCandidate;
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
    std::string error;
    if (!candidate.store.import_data(codec, &error) ||
        !liveCandidate.import_data(liveCodec, &error))
        return false;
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
                   fields.size() == 10 && haveTeach) {
            std::string name;
            UserdataSavedSearch search;
            std::size_t sort = 0;
            if (!unesc(fields[1], name) ||
                !unesc(fields[2], search.filter.text) ||
                !unesc(fields[3], search.filter.locale) ||
                !unesc(fields[4], search.filter.tag) ||
                !parseCount(fields[5], sort) || sort > 5 ||
                !flag(fields[6], search.descending) ||
                !flag(fields[7], search.filter.favorites_only) ||
                !flag(fields[8], search.filter.locked_only) ||
                !flag(fields[9], search.filter.has_sessions_only))
                return false;
            search.sortIdx = static_cast<int>(sort);
            if (!candidate.savedSearches.emplace(name, search)
                     .second)
                return false;
        } else {
            return false;
        }
    }
    if (!haveTeach || !haveEnd || !canonicalProfile(candidate) ||
        !canonicalStore(liveCandidate))
        return false;
    profile = std::move(candidate);
    live = std::move(liveCandidate);
    return true;
}
void ShowEngine::userdataResetState() {
    userdataProfile_ = UserdataProfile{};
    userdataLive_ = userdata::Store{};
    userdataFilter_ = userdata::ProfileFilter{};
    userdataSortIdx_ = 3;
    userdataDescending_ = false;
    userdataBatch_ = userdata::BatchResult{};
    userdataBatchOp_.clear();
    userdataBatchSet_ = false;
    userdataImportResult_ = userdata::ImportResult{};
    userdataImportSet_ = false;
    userdataProposal_ = userdata::ProfileProposal{};
    userdataPreviewText_.clear();
    userdataCodecPreviewValid_ = false;
    userdataCodecPreviewId_.clear();
    userdataCodecPreviewBytes_ = 0;
    userdataCodecPreviewDecodedOk_ = false;
    userdataReportFormat_ = 0;
    std::string error;
    const auto report = userdataProfile_.store.report(0, &error);
    userdataReportText_ = report ? *report : std::string();
    userdataCaptured_ = false;
    userdataHasPreview_ = false;
    userdataEntries_.clear();
    userdataUndo_.clear();
    userdataRedo_.clear();
    userdataSessionUndo_.clear();
    userdataSessionRedo_.clear();
}
void ShowEngine::userdataCopyStateFrom(const ShowEngine& o) {
    userdataProfile_ = o.userdataProfile_;
    userdataLive_ = o.userdataLive_;
    userdataFilter_ = o.userdataFilter_;
    userdataSortIdx_ = o.userdataSortIdx_;
    userdataDescending_ = o.userdataDescending_;
    userdataBatch_ = o.userdataBatch_;
    userdataBatchOp_ = o.userdataBatchOp_;
    userdataBatchSet_ = o.userdataBatchSet_;
    userdataImportResult_ = o.userdataImportResult_;
    userdataImportSet_ = o.userdataImportSet_;
    userdataProposal_ = o.userdataProposal_;
    userdataPreviewText_ = o.userdataPreviewText_;
    userdataCodecPreviewValid_ = o.userdataCodecPreviewValid_;
    userdataCodecPreviewId_ = o.userdataCodecPreviewId_;
    userdataCodecPreviewBytes_ = o.userdataCodecPreviewBytes_;
    userdataCodecPreviewDecodedOk_ =
        o.userdataCodecPreviewDecodedOk_;
    userdataReportText_ = o.userdataReportText_;
    userdataReportFormat_ = o.userdataReportFormat_;
    userdataCaptured_ = o.userdataCaptured_;
    userdataHasPreview_ = o.userdataHasPreview_;
    userdataEntries_ = o.userdataEntries_;
    userdataUndo_ = o.userdataUndo_;
    userdataRedo_ = o.userdataRedo_;
    userdataSessionUndo_ = o.userdataSessionUndo_;
    userdataSessionRedo_ = o.userdataSessionRedo_;
}
void ShowEngine::userdataRestoreState(UserdataProfile profile,
                                      userdata::Store live) {
    userdataResetState();
    userdataProfile_ = std::move(profile);
    userdataLive_ = std::move(live);
    std::string error;
    const auto report = userdataProfile_.store.report(0, &error);
    userdataReportText_ = report ? *report : std::string();
}
bool ShowEngine::commitUserdataProfile(UserdataProfile candidate) {
    if (!canonicalProfile(candidate)) return false;
    if (encodeSnapshot(userdataProfile_, userdataLive_) ==
        encodeSnapshot(candidate, userdataLive_))
        return true;  // identical no-op: preview stays valid
    userdataUndo_.push_back(userdataProfile_);
    if (userdataUndo_.size() > 32)
        userdataUndo_.erase(userdataUndo_.begin());
    userdataRedo_.clear();
    userdataProfile_ = std::move(candidate);
    if (userdataCaptured_) userdataHasPreview_ = false;
    userdataCodecPreviewValid_ = false;  // described old state
    std::string error;
    const auto report = userdataProfile_.store.report(
        userdataReportFormat_, &error);
    if (report) userdataReportText_ = *report;
    bump(ChangeDomain::Userdata);
    return true;
}
void ShowEngine::clearUserdataSession() {
    userdataCaptured_ = false;
    userdataHasPreview_ = false;
    userdataEntries_.clear();
}
bool ShowEngine::userdataSetProfile(
    const userdata::Profile& profile) {
    UserdataProfile candidate = userdataProfile_;
    userdata::Profile value = profile;
    value.id = trim(value.id);
    value.locale = trim(value.locale);
    value.theme = trim(value.theme);
    if (const auto existing =
            candidate.store.find_profile(value.id)) {
        value.locked = existing->locked;
        value.favorite = existing->favorite;
        value.note = existing->note;
    }
    std::string error;
    if (!candidate.store.put_profile(std::move(value), &error))
        return false;
    return commitUserdataProfile(std::move(candidate));
}
bool ShowEngine::userdataRemoveProfile(const std::string& id) {
    UserdataProfile candidate = userdataProfile_;
    const std::string pid = trim(id);
    if (!candidate.store.find_profile(pid)) return false;
    for (const userdata::Session& s : candidate.store.sessions())
        if (s.profile_id == pid) return false;  // referenced
    std::string error;
    if (!candidate.store.erase_profile(pid, &error)) return false;
    return commitUserdataProfile(std::move(candidate));
}
bool ShowEngine::userdataSetTemplate(
    const userdata::ProfileTemplate& value) {
    UserdataProfile candidate = userdataProfile_;
    userdata::ProfileTemplate next = value;
    next.id = trim(next.id);
    next.locale = trim(next.locale);
    next.theme = trim(next.theme);
    std::string error;
    if (!candidate.store.put_template(std::move(next), &error))
        return false;
    return commitUserdataProfile(std::move(candidate));
}
bool ShowEngine::userdataRemoveTemplate(const std::string& id) {
    UserdataProfile candidate = userdataProfile_;
    const std::string tid = trim(id);
    if (!candidate.store.find_template(tid)) return false;
    std::string error;
    if (!candidate.store.erase_template(tid, &error)) return false;
    return commitUserdataProfile(std::move(candidate));
}
bool ShowEngine::userdataApplyTemplate(
    const std::string& profileId, const std::string& templateId) {
    // Stored profile only: locale/theme/tags/preferences copied
    // as data; current operator/locale/theme never change.
    UserdataProfile candidate = userdataProfile_;
    std::string error;
    if (!candidate.store.apply_template(trim(profileId),
                                        trim(templateId), &error))
        return false;
    return commitUserdataProfile(std::move(candidate));
}
bool ShowEngine::userdataSetSession(
    const userdata::Session& session) {
    UserdataProfile candidate = userdataProfile_;
    userdata::Session value = session;
    value.id = trim(value.id);
    value.profile_id = trim(value.profile_id);
    value.started_at = trim(value.started_at);
    value.last_seen_at = trim(value.last_seen_at);
    std::string error;
    if (!candidate.store.put_session(std::move(value), &error))
        return false;
    return commitUserdataProfile(std::move(candidate));
}
bool ShowEngine::userdataRemoveSession(const std::string& id) {
    UserdataProfile candidate = userdataProfile_;
    const std::string sid = trim(id);
    if (!candidate.store.find_session(sid) ||
        !candidate.store.erase_session(sid))
        return false;
    return commitUserdataProfile(std::move(candidate));
}
bool ShowEngine::userdataPreviewProfileCodec(
    const std::string& id) {
    const auto profile =
        userdataProfile_.store.find_profile(trim(id));
    if (!profile) return false;
    const std::string encoded =
        userdata::Store::encode_profile(*profile);
    if (encoded.empty()) return false;
    std::string error;
    const auto decoded =
        userdata::Store::decode_profile(encoded, &error);
    userdataCodecPreviewDecodedOk_ =
        decoded && *decoded == *profile;
    userdataCodecPreviewId_ = profile->id;
    userdataCodecPreviewBytes_ = encoded.size();
    userdataCodecPreviewValid_ = true;
    bump(ChangeDomain::Userdata);
    return true;
}
bool ShowEngine::userdataSetLocked(const std::string& id,
                                   bool value) {
    UserdataProfile candidate = userdataProfile_;
    std::string error;
    if (!candidate.store.set_locked(trim(id), value, &error))
        return false;
    return commitUserdataProfile(std::move(candidate));
}
bool ShowEngine::userdataSetFavorite(const std::string& id,
                                     bool value) {
    UserdataProfile candidate = userdataProfile_;
    std::string error;
    if (!candidate.store.set_favorite(trim(id), value, &error))
        return false;
    return commitUserdataProfile(std::move(candidate));
}
bool ShowEngine::userdataSetNote(const std::string& id,
                                 const std::string& note) {
    UserdataProfile candidate = userdataProfile_;
    std::string error;
    if (!candidate.store.set_note(trim(id), note, &error))
        return false;
    return commitUserdataProfile(std::move(candidate));
}
bool ShowEngine::userdataMoveProfile(const std::string& id,
                                     int newIndex) {
    if (newIndex < 0) return false;
    UserdataProfile candidate = userdataProfile_;
    std::string error;
    if (!candidate.store.move(
            trim(id), static_cast<std::size_t>(newIndex), &error))
        return false;
    return commitUserdataProfile(std::move(candidate));
}
bool ShowEngine::userdataRenameProfile(const std::string& id,
                                       const std::string& newId) {
    UserdataProfile candidate = userdataProfile_;
    std::string error;
    if (!candidate.store.rename_id(trim(id), trim(newId), &error))
        return false;
    return commitUserdataProfile(std::move(candidate));
}
bool ShowEngine::userdataDuplicateProfile(
    const std::string& id, const std::string& newId) {
    UserdataProfile candidate = userdataProfile_;
    std::string error;
    if (!candidate.store.duplicate(trim(id), trim(newId), &error))
        return false;
    return commitUserdataProfile(std::move(candidate));
}
bool ShowEngine::userdataAddTemplateFromProfile(
    const std::string& templateId, const std::string& name,
    const std::string& profileId) {
    UserdataProfile candidate = userdataProfile_;
    std::string error;
    if (!candidate.store.add_template_from_profile(
            trim(templateId), name, trim(profileId), &error))
        return false;
    return commitUserdataProfile(std::move(candidate));
}
bool ShowEngine::userdataRenameTemplate(
    const std::string& templateId, const std::string& newName) {
    UserdataProfile candidate = userdataProfile_;
    std::string error;
    if (!candidate.store.rename_template(trim(templateId), newName,
                                         &error))
        return false;
    return commitUserdataProfile(std::move(candidate));
}
bool ShowEngine::userdataInstantiateTemplate(
    const std::string& templateId, const std::string& profileId,
    const std::string& displayName) {
    UserdataProfile candidate = userdataProfile_;
    std::string error;
    if (!candidate.store.instantiate_template(
            trim(templateId), trim(profileId), displayName, nullptr,
            &error))
        return false;
    return commitUserdataProfile(std::move(candidate));
}
bool ShowEngine::userdataBatch(
    const std::vector<std::string>& ids, const std::string& op,
    const std::string& valueText, int valueInt) {
    UserdataProfile candidate = userdataProfile_;
    std::vector<std::string> list;
    for (const std::string& id : ids)
        if (!trim(id).empty()) list.push_back(trim(id));
    std::string error;
    const userdata::BatchResult result = candidate.store.batch(
        list, trim(op), valueText, valueInt, &error);
    if (!result.valid) return false;
    userdataBatch_ = result;
    userdataBatchOp_ = trim(op);
    userdataBatchSet_ = true;
    const bool ok = commitUserdataProfile(std::move(candidate));
    if (ok) bump(ChangeDomain::Userdata);
    return ok;
}
bool ShowEngine::userdataReport(int format) {
    if (format < 0 || format > 2) return false;
    std::string error;
    const auto text =
        userdataProfile_.store.report(format, &error);
    if (!text) return false;
    userdataReportFormat_ = format;
    userdataReportText_ = *text;
    bump(ChangeDomain::Userdata);
    return true;
}
bool ShowEngine::userdataImportData(const std::string& encoded) {
    if (encoded.size() > 512 * 1024) return false;
    UserdataProfile candidate = userdataProfile_;
    std::string error;
    if (!candidate.store.import_data(encoded, &error))
        return false;
    userdataImportResult_ = userdata::ImportResult{};
    userdataImportResult_.valid = true;
    userdataImportSet_ = true;
    const bool ok = commitUserdataProfile(std::move(candidate));
    if (ok) bump(ChangeDomain::Userdata);
    return ok;
}
bool ShowEngine::userdataImportPolicy(const std::string& encoded,
                                      int policy) {
    if (encoded.size() > 512 * 1024 || policy < 0 || policy > 3)
        return false;
    UserdataProfile candidate = userdataProfile_;
    userdata::ImportResult result;
    std::string error;
    if (!candidate.store.import_policy(
            encoded, static_cast<userdata::ImportPolicy>(policy),
            &result, &error))
        return false;
    userdataImportResult_ = result;
    userdataImportSet_ = true;
    const bool ok = commitUserdataProfile(std::move(candidate));
    if (ok) bump(ChangeDomain::Userdata);
    return ok;
}
std::string ShowEngine::userdataExportData() const {
    return userdataProfile_.store.export_data();
}
bool ShowEngine::userdataSetProfileName(const std::string& name) {
    UserdataProfile candidate = userdataProfile_;
    candidate.name = name;
    return commitUserdataProfile(std::move(candidate));
}
bool ShowEngine::userdataSearch(const std::string& text,
                                const std::string& locale,
                                const std::string& tag,
                                int sortIdx, bool descending,
                                bool favoritesOnly, bool lockedOnly,
                                bool hasSessionsOnly) {
    UserdataSavedSearch search;
    search.filter.text = text;
    search.filter.locale = locale;
    search.filter.tag = tag;
    search.filter.favorites_only = favoritesOnly;
    search.filter.locked_only = lockedOnly;
    search.filter.has_sessions_only = hasSessionsOnly;
    search.sortIdx = sortIdx;
    search.descending = descending;
    if (!canonicalFilter(search)) return false;
    userdataFilter_ = search.filter;
    userdataSortIdx_ = search.sortIdx;
    userdataDescending_ = search.descending;
    bump(ChangeDomain::Userdata);
    return true;
}
bool ShowEngine::userdataSaveSearch(const std::string& name) {
    UserdataProfile candidate = userdataProfile_;
    UserdataSavedSearch search;
    search.filter = userdataFilter_;
    search.sortIdx = userdataSortIdx_;
    search.descending = userdataDescending_;
    candidate.savedSearches[trim(name)] = search;
    return commitUserdataProfile(std::move(candidate));
}
bool ShowEngine::userdataApplySavedSearch(
    const std::string& name) {
    const auto it =
        userdataProfile_.savedSearches.find(trim(name));
    if (it == userdataProfile_.savedSearches.end()) return false;
    userdataFilter_ = it->second.filter;
    userdataSortIdx_ = it->second.sortIdx;
    userdataDescending_ = it->second.descending;
    bump(ChangeDomain::Userdata);
    return true;
}
bool ShowEngine::userdataDeleteSavedSearch(
    const std::string& name) {
    UserdataProfile candidate = userdataProfile_;
    if (!candidate.savedSearches.erase(trim(name))) return false;
    return commitUserdataProfile(std::move(candidate));
}
bool ShowEngine::userdataPropose(
    const std::string& purpose,
    const std::vector<std::string>& tags, bool favorite,
    const std::string& locale) {
    userdata::ProfileRequest request;
    request.purpose = purpose;
    for (const std::string& tag : tags)
        request.tags.push_back(trim(tag));
    request.favorite = favorite;
    request.locale = trim(locale);
    userdataProposal_ = userdata::propose_profile(
        userdataProfile_.store, request, userdataProfile_.teach);
    userdataPreviewText_.clear();
    bump(ChangeDomain::Userdata);
    return userdataProposal_.valid;
}
bool ShowEngine::userdataPreviewProposal(
    const std::string& profileId) {
    if (!userdataProposal_.valid) return false;
    userdata::Profile candidate = userdataProposal_.profile;
    if (!trim(profileId).empty()) candidate.id = trim(profileId);
    userdataPreviewText_ = userdata::preview_profile(
        userdataProfile_.store, candidate);
    bump(ChangeDomain::Userdata);
    return true;
}
bool ShowEngine::userdataApplyProposal(
    const std::string& profileId) {
    if (!userdataProposal_.valid) return false;
    userdata::Profile candidate = userdataProposal_.profile;
    if (!trim(profileId).empty()) candidate.id = trim(profileId);
    if (userdataProfile_.store.find_profile(candidate.id))
        return false;
    UserdataProfile next = userdataProfile_;
    std::string error;
    // Validated profile-domain intent only: no login, no
    // credential, no session record, live layer untouched.
    if (!next.store.put_profile(candidate, &error)) return false;
    if (!commitUserdataProfile(std::move(next))) return false;
    userdataProposal_.valid = false;
    userdataPreviewText_.clear();
    bump(ChangeDomain::Userdata);
    return true;
}
bool ShowEngine::userdataTeachFeedback(int mode) {
    if (mode < 0 || mode > 2) return false;
    UserdataProfile candidate = userdataProfile_;
    if (mode == 0) ++candidate.teach.accepted;
    else if (mode == 2) ++candidate.teach.edited;
    else {
        ++candidate.teach.rejected;
        if (userdataProposal_.valid) {
            const std::string sig = userdata::profile_signature(
                userdataProposal_.profile);
            if (std::find(candidate.teach.rejected_signatures.begin(),
                          candidate.teach.rejected_signatures.end(),
                          sig) ==
                candidate.teach.rejected_signatures.end())
                candidate.teach.rejected_signatures.push_back(sig);
        }
    }
    if (!commitUserdataProfile(std::move(candidate))) return false;
    if (mode == 1) userdataProposal_.valid = false;
    bump(ChangeDomain::Userdata);
    return true;
}
std::vector<UserdataEntry>
ShowEngine::buildUserdataEntries() const {
    std::vector<UserdataEntry> out;
    std::map<std::string, RecordInfo> liveByKey;
    for (const RecordInfo& r : recordsOf(userdataLive_))
        liveByKey.emplace(r.kind + ":" + r.id, r);
    std::set<std::string> seen;
    for (const RecordInfo& r :
         recordsOf(userdataProfile_.store)) {
        UserdataEntry entry;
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
    for (const RecordInfo& r : recordsOf(userdataLive_)) {
        if (seen.count(r.kind + ":" + r.id)) continue;
        UserdataEntry entry;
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
UserdataEntry ShowEngine::userdataEntryComputed(
    const UserdataEntry& stored) const {
    UserdataEntry entry = stored;
    std::optional<std::string> currentProfile, currentLive;
    for (const RecordInfo& r :
         recordsOf(userdataProfile_.store))
        if (r.kind == entry.kind && r.id == entry.recordId)
            currentProfile = r.record;
    for (const RecordInfo& r : recordsOf(userdataLive_))
        if (r.kind == entry.kind && r.id == entry.recordId)
            currentLive = r.record;
    entry.stale = userdataHasPreview_ &&
                  (currentProfile != entry.profileRecord ||
                   currentLive != entry.liveRecord);
    entry.changed = userdataHasPreview_ && entry.role != "already";
    return entry;
}
void ShowEngine::pushUserdataSessionUndo() {
    UserdataSnapshot snap;
    snap.captured = userdataCaptured_;
    snap.hasPreview = userdataHasPreview_;
    snap.entries = userdataEntries_;
    snap.liveRestore = userdataLive_;
    snap.liveGuard = userdataLive_;
    snap.guardLive = false;
    userdataSessionUndo_.push_back(std::move(snap));
    if (userdataSessionUndo_.size() > 32)
        userdataSessionUndo_.erase(userdataSessionUndo_.begin());
    userdataSessionRedo_.clear();
}
void ShowEngine::restoreUserdataSnapshot(
    const UserdataSnapshot& snap) {
    userdataCaptured_ = snap.captured;
    userdataHasPreview_ = snap.hasPreview;
    userdataEntries_ = snap.entries;
    userdataLive_ = snap.liveRestore;
    bump(ChangeDomain::Userdata);
}
bool ShowEngine::userdataCapture() {
    pushUserdataSessionUndo();
    userdataEntries_ = buildUserdataEntries();
    userdataCaptured_ = true;
    userdataHasPreview_ = true;
    bump(ChangeDomain::Userdata);
    return true;
}
bool ShowEngine::userdataPreview() {
    if (!userdataCaptured_) return false;
    pushUserdataSessionUndo();
    userdataEntries_ = buildUserdataEntries();
    userdataHasPreview_ = true;
    bump(ChangeDomain::Userdata);
    return true;
}
bool ShowEngine::userdataClearPreview() {
    if (!userdataCaptured_ || !userdataHasPreview_) return false;
    pushUserdataSessionUndo();
    userdataHasPreview_ = false;
    bump(ChangeDomain::Userdata);
    return true;
}
bool ShowEngine::userdataApply() {
    if (!userdataCaptured_ || !userdataHasPreview_) return false;
    const UserdataState st = userdataState();
    if (!st.canApply) return false;
    pushUserdataSessionUndo();
    // Atomic data copy only: live layer becomes the profile
    // Store. Programmer, output, current operator/locale/theme
    // and auth state are never touched.
    userdataLive_ = userdataProfile_.store;
    userdataEntries_ = buildUserdataEntries();
    userdataHasPreview_ = true;
    if (!userdataSessionUndo_.empty()) {
        userdataSessionUndo_.back().liveGuard = userdataLive_;
        userdataSessionUndo_.back().guardLive = true;
    }
    bump(ChangeDomain::Userdata);
    return true;
}
bool ShowEngine::userdataDiscard() {
    if (!userdataCaptured_) return false;
    pushUserdataSessionUndo();
    clearUserdataSession();
    bump(ChangeDomain::Userdata);
    return true;
}
bool ShowEngine::userdataSessionUndo() {
    if (userdataSessionUndo_.empty()) return false;
    const UserdataSnapshot snap = userdataSessionUndo_.back();
    if (snap.guardLive &&
        userdataLive_.export_data() !=
            snap.liveGuard.export_data())
        return false;
    UserdataSnapshot redo;
    redo.captured = userdataCaptured_;
    redo.hasPreview = userdataHasPreview_;
    redo.entries = userdataEntries_;
    redo.liveRestore = userdataLive_;
    redo.liveGuard = snap.liveRestore;
    redo.guardLive = snap.guardLive;
    userdataSessionUndo_.pop_back();
    userdataSessionRedo_.push_back(std::move(redo));
    if (userdataSessionRedo_.size() > 32)
        userdataSessionRedo_.erase(userdataSessionRedo_.begin());
    restoreUserdataSnapshot(snap);
    return true;
}
bool ShowEngine::userdataSessionRedo() {
    if (userdataSessionRedo_.empty()) return false;
    const UserdataSnapshot snap = userdataSessionRedo_.back();
    if (snap.guardLive &&
        userdataLive_.export_data() !=
            snap.liveGuard.export_data())
        return false;
    UserdataSnapshot undo;
    undo.captured = userdataCaptured_;
    undo.hasPreview = userdataHasPreview_;
    undo.entries = userdataEntries_;
    undo.liveRestore = userdataLive_;
    undo.liveGuard = snap.liveRestore;
    undo.guardLive = snap.guardLive;
    userdataSessionRedo_.pop_back();
    userdataSessionUndo_.push_back(std::move(undo));
    if (userdataSessionUndo_.size() > 32)
        userdataSessionUndo_.erase(userdataSessionUndo_.begin());
    restoreUserdataSnapshot(snap);
    return true;
}
bool ShowEngine::userdataUndo() {
    if (userdataUndo_.empty()) return false;
    userdataRedo_.push_back(userdataProfile_);
    userdataProfile_ = userdataUndo_.back();
    userdataUndo_.pop_back();
    if (userdataCaptured_) userdataHasPreview_ = false;
    userdataCodecPreviewValid_ = false;
    std::string error;
    const auto report = userdataProfile_.store.report(
        userdataReportFormat_, &error);
    if (report) userdataReportText_ = *report;
    bump(ChangeDomain::Userdata);
    return true;
}
bool ShowEngine::userdataRedo() {
    if (userdataRedo_.empty()) return false;
    userdataUndo_.push_back(userdataProfile_);
    userdataProfile_ = userdataRedo_.back();
    userdataRedo_.pop_back();
    if (userdataCaptured_) userdataHasPreview_ = false;
    userdataCodecPreviewValid_ = false;
    std::string error;
    const auto report = userdataProfile_.store.report(
        userdataReportFormat_, &error);
    if (report) userdataReportText_ = *report;
    bump(ChangeDomain::Userdata);
    return true;
}
UserdataState ShowEngine::userdataState() const {
    UserdataState st;
    st.captured = userdataCaptured_;
    st.hasPreview = userdataCaptured_ && userdataHasPreview_;
    st.profile = userdataProfile_;
    st.live = userdataLive_;
    st.canUndo = !userdataUndo_.empty();
    st.canRedo = !userdataRedo_.empty();
    st.canSessionUndo = !userdataSessionUndo_.empty();
    st.canSessionRedo = !userdataSessionRedo_.empty();
    st.batch = userdataBatch_;
    st.batchOp = userdataBatchSet_ ? userdataBatchOp_ : "";
    st.importResult = userdataImportResult_;
    st.proposal = userdataProposal_;
    st.previewText = userdataPreviewText_;
    st.reportText = userdataReportText_;
    st.reportFormat = userdataReportFormat_;
    if (!userdataCaptured_) return st;
    std::set<std::string> capturedKeys;
    for (const UserdataEntry& stored : userdataEntries_) {
        UserdataEntry entry = userdataEntryComputed(stored);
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
             recordsOf(userdataProfile_.store))
            if (!capturedKeys.count(r.kind + ":" + r.id))
                ++st.staleCount;
        for (const RecordInfo& r : recordsOf(userdataLive_))
            if (!capturedKeys.count(r.kind + ":" + r.id))
                ++st.staleCount;
    }
    st.canApply = st.hasPreview && st.staleCount == 0 &&
                  st.lockedCount == 0 && st.changedCount > 0;
    return st;
}
std::string ShowEngine::userdataStateJson() const {
    const UserdataState st = userdataState();
    const userdata::Store& store = st.profile.store;
    const userdata::UserStats stats = store.stats();
    const std::vector<userdata::Profile> shown = store.search(
        userdataFilter_,
        static_cast<userdata::ProfileSort>(userdataSortIdx_),
        !userdataDescending_);
    const std::string snapshot = userdataSnapshotEncode();
    UserdataProfile restored;
    userdata::Store restoredLive;
    const bool codecOk =
        userdataSnapshotDecode(snapshot, restored, restoredLive) &&
        encodeSnapshot(restored, restoredLive) == snapshot;
    const std::string stateExport = store.export_data();
    std::string out = "{\"txOff\":true,\"engineOwned\":true";
    out += ",\"physicalOutputEnabled\":false,\"priority\":40";
    out += ",\"layer\":\"user-library-inert\"";
    out += ",\"rendered\":false,\"programmerContribution\":false";
    out += ",\"loginPerformed\":false,\"authPerformed\":false";
    out += ",\"credentialsStored\":false";
    out += ",\"currentOperatorSet\":false";
    out += ",\"profileCount\":" +
           std::to_string(store.profile_count());
    out += ",\"templateCount\":" +
           std::to_string(store.template_count());
    out += ",\"sessionCount\":" +
           std::to_string(store.session_count());
    out += ",\"shownProfiles\":" + std::to_string(shown.size());
    out += ",\"liveCount\":" +
           std::to_string(st.live.profile_count() +
                          st.live.template_count() +
                          st.live.session_count());
    out += ",\"liveProfileCount\":" +
           std::to_string(st.live.profile_count());
    out += ",\"lockedCount\":" + std::to_string(stats.locked);
    out += ",\"favoriteCount\":" + std::to_string(stats.favorites);
    out += ",\"issueCount\":" + std::to_string(stats.issue_count);
    out += ",\"teachAccepted\":" +
           std::to_string(st.profile.teach.accepted);
    out += ",\"teachRejected\":" +
           std::to_string(st.profile.teach.rejected);
    out += ",\"teachEdited\":" +
           std::to_string(st.profile.teach.edited);
    out += ",\"encodedBytes\":" + std::to_string(snapshot.size());
    out += ",\"snapshotBytes\":" + std::to_string(snapshot.size());
    out += ",\"exportBytes\":" + std::to_string(stateExport.size());
    out += ",\"stateBytes\":" + std::to_string(stateExport.size());
    out += ",\"codecOk\":" +
           std::string(codecOk ? "true" : "false");
    out += ",\"stateExport\":" + quoted(stateExport);
    out += ",\"registryOrder\":[";
    const std::vector<std::string> order = store.registry_order();
    for (std::size_t i = 0; i < order.size(); ++i)
        out += (i ? "," : "") + quoted(order[i]);
    out += "],\"profile\":{\"id\":" + quoted(st.profile.id) +
           ",\"name\":" + quoted(st.profile.name) + "}";
    out += ",\"profiles\":[";
    bool first = true;
    for (const userdata::Profile& p : shown) {
        if (!first) out += ",";
        first = false;
        std::size_t sessions = 0;
        for (const userdata::Session& s : store.sessions())
            if (s.profile_id == p.id) ++sessions;
        out += profileJson(p, sessions);
    }
    out += "],\"liveProfiles\":[";
    first = true;
    for (const userdata::Profile& p : st.live.profiles()) {
        if (!first) out += ",";
        first = false;
        std::size_t sessions = 0;
        for (const userdata::Session& s : st.live.sessions())
            if (s.profile_id == p.id) ++sessions;
        out += profileJson(p, sessions);
    }
    out += "],\"templates\":[";
    first = true;
    for (const userdata::ProfileTemplate& t : store.templates()) {
        if (!first) out += ",";
        first = false;
        out += "{\"id\":" + quoted(t.id) +
               ",\"name\":" + quoted(t.name) +
               ",\"locale\":" + quoted(t.locale) +
               ",\"theme\":" + quoted(t.theme) +
               ",\"tagsText\":" + quoted(joinList(t.tags)) +
               ",\"preferencesText\":" +
               quoted(prefsText(t.preferences)) + "}";
    }
    out += "],\"sessions\":[";
    first = true;
    for (const userdata::Session& s : store.sessions()) {
        if (!first) out += ",";
        first = false;
        const auto profile = store.find_profile(s.profile_id);
        out += "{\"id\":" + quoted(s.id) +
               ",\"profileId\":" + quoted(s.profile_id) +
               ",\"profileName\":" +
               quoted(profile ? profile->display_name
                              : std::string()) +
               ",\"startedAt\":" + quoted(s.started_at) +
               ",\"lastSeenAt\":" + quoted(s.last_seen_at) + "}";
    }
    out += "],\"diagnostics\":[";
    first = true;
    for (const std::string& d : stats.diagnostics) {
        if (!first) out += ",";
        first = false;
        out += quoted(d);
    }
    out += "],\"preview\":{\"valid\":" +
           std::string(userdataCodecPreviewValid_ ? "true"
                                                  : "false") +
           ",\"profileId\":" +
           quoted(userdataCodecPreviewValid_
                      ? userdataCodecPreviewId_
                      : std::string()) +
           ",\"encodedBytes\":" +
           std::to_string(userdataCodecPreviewValid_
                              ? userdataCodecPreviewBytes_
                              : 0) +
           ",\"header\":" +
           quoted(userdataCodecPreviewValid_
                      ? std::string("LUMEN-PROFILE-2")
                      : std::string()) +
           ",\"decodedOk\":" +
           std::string(userdataCodecPreviewValid_ &&
                               userdataCodecPreviewDecodedOk_
                           ? "true"
                           : "false") +
           "}";
    out += ",\"batch\":{\"valid\":" +
           std::string(userdataBatchSet_ ? "true" : "false") +
           ",\"op\":" + quoted(st.batchOp) +
           ",\"changed\":" + std::to_string(st.batch.changed) +
           ",\"locked\":" + std::to_string(st.batch.locked) +
           ",\"missing\":" + std::to_string(st.batch.missing) +
           ",\"skipped\":" + std::to_string(st.batch.skipped) + "}";
    out += ",\"importResult\":{\"valid\":" +
           std::string(userdataImportSet_ ? "true" : "false") +
           ",\"added\":" + std::to_string(st.importResult.added) +
           ",\"replaced\":" +
           std::to_string(st.importResult.replaced) +
           ",\"renamed\":" + std::to_string(st.importResult.renamed) +
           ",\"skipped\":" + std::to_string(st.importResult.skipped) +
           "}";
    out += ",\"reportFormat\":" + std::to_string(st.reportFormat);
    out += ",\"reportText\":" + quoted(st.reportText);
    out += ",\"previewText\":" + quoted(st.previewText);
    out += ",\"savedSearches\":[";
    first = true;
    for (const auto& entry : st.profile.savedSearches) {
        out += (first ? "" : ",") + quoted(entry.first);
        first = false;
    }
    out += "],\"proposal\":{\"valid\":" +
           std::string(st.proposal.valid ? "true" : "false") +
           ",\"score\":" + std::to_string(st.proposal.score) +
           ",\"rationale\":" + quoted(st.proposal.rationale) +
           ",\"explain\":" + quoted(st.proposal.explain) +
           ",\"profile\":{\"id\":" + quoted(st.proposal.profile.id) +
           ",\"displayName\":" +
           quoted(st.proposal.profile.display_name) +
           ",\"locale\":" + quoted(st.proposal.profile.locale) +
           ",\"theme\":" + quoted(st.proposal.profile.theme) +
           ",\"tagsText\":" +
           quoted(joinList(st.proposal.profile.tags)) + "}}";
    out += ",\"captured\":" +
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
    out += ",\"canApply\":" +
           std::string(st.canApply ? "true" : "false");
    out += ",\"canUndo\":" +
           std::string(st.canUndo ? "true" : "false");
    out += ",\"canRedo\":" +
           std::string(st.canRedo ? "true" : "false");
    out += ",\"canSessionUndo\":" +
           std::string(st.canSessionUndo ? "true" : "false");
    out += ",\"canSessionRedo\":" +
           std::string(st.canSessionRedo ? "true" : "false");
    out += ",\"profilePersisted\":true,\"livePersisted\":true";
    out += ",\"sessionPersisted\":false";
    out += ",\"rows\":[";
    bool firstRow = true;
    for (const UserdataEntry& entry : st.entries) {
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

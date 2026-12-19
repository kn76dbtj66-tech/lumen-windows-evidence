// Tcdata adoption in ShowEngine (S23.91 profile).
// Declared inert timecode-library layer: profile records are
// copied by identity (profile:default singleton, cue:id,
// template:id) into the live catalog only through the explicit
// session below. Encode profile/cues/templates are static
// catalog data: nothing is rendered, no timecode device/source/
// clock is read, no current position/transport exists, the
// enabled flag arms and fires nothing, and cue/playback/
// programmer/output are untouched. TX OFF.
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
// Canonical CueRegistry: engine caps + exact core codec
// round-trip (validates encode profile, cue/template timecodes
// incl. drop-frame numbers, locked/favorite/note/tags, order,
// safety row noDevice/txOff).
bool canonicalRegistry(tcdata::CueRegistry& registry) {
    if (registry.size() > 256 ||
        registry.templates().size() > 128)
        return false;
    const std::string codec = registry.export_text();
    if (codec.size() > 512 * 1024) return false;
    tcdata::CueRegistry restored;
    std::string error;
    if (!restored.import_text(codec, &error) ||
        restored.export_text() != codec)
        return false;
    registry = std::move(restored);
    return true;
}
bool structuralTimecode(const tcdata::Timecode& tc) {
    return tc.hours <= 99 && tc.minutes <= 59 &&
           tc.seconds <= 59 && tc.frames < 100;
}
bool canonicalFilter(TcdataSavedSearch& search) {
    search.filter.text = trim(search.filter.text);
    std::vector<std::string> tags;
    for (const std::string& tag : search.filter.tags_any) {
        const std::string value = trim(tag);
        if (!validText(value, 64)) return false;
        tags.push_back(value);
    }
    std::sort(tags.begin(), tags.end());
    tags.erase(std::unique(tags.begin(), tags.end()), tags.end());
    search.filter.tags_any = std::move(tags);
    return validText(search.filter.text, 128, true) &&
           search.sortIdx >= 0 && search.sortIdx <= 4 &&
           (!search.filter.from ||
            structuralTimecode(*search.filter.from)) &&
           (!search.filter.through ||
            structuralTimecode(*search.filter.through));
}
bool canonicalProfile(TcdataProfile& profile) {
    profile.id = trim(profile.id);
    profile.name = trim(profile.name);
    if (!validText(profile.id, 64) ||
        !validText(profile.name, 128) ||
        profile.savedSearches.size() > 64 ||
        profile.teach.accepted > 1000000000u ||
        profile.teach.rejected > 1000000000u ||
        profile.teach.edited > 1000000000u ||
        profile.teach.rejected_signatures.size() > 64 ||
        !canonicalRegistry(profile.registry))
        return false;
    std::set<std::string> signatures;
    for (std::string& sig : profile.teach.rejected_signatures) {
        sig = trim(sig);
        if (!validText(sig, 512) || !signatures.insert(sig).second)
            return false;
    }
    std::map<std::string, TcdataSavedSearch> searches;
    for (const auto& entry : profile.savedSearches) {
        const std::string name = trim(entry.first);
        TcdataSavedSearch search = entry.second;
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
std::string rawTimecode(const tcdata::Timecode& tc) {
    return std::to_string(tc.hours) + "," +
           std::to_string(tc.minutes) + "," +
           std::to_string(tc.seconds) + "," +
           std::to_string(tc.frames);
}
bool parseRawTimecode(const std::string& text,
                      tcdata::Timecode& tc) {
    if (text.empty()) return false;
    const auto fields = split(text, ',');
    if (fields.size() != 4) return false;
    std::size_t values[4] = {};
    for (int i = 0; i < 4; ++i)
        if (!parseCount(fields[i], values[i]) || values[i] > 99)
            return false;
    tc = {static_cast<std::uint32_t>(values[0]),
          static_cast<std::uint32_t>(values[1]),
          static_cast<std::uint32_t>(values[2]),
          static_cast<std::uint32_t>(values[3])};
    return structuralTimecode(tc);
}
std::string timecodeText(const tcdata::Timecode& tc,
                         const tcdata::EncodeProfile& profile) {
    std::string out;
    std::string error;
    if (tcdata::encode_timecode(tc, profile, out, &error))
        return out;
    return rawTimecode(tc);
}
std::string presetName(const tcdata::EncodeProfile& profile) {
    constexpr tcdata::ProfilePreset presets[] = {
        tcdata::ProfilePreset::Film24, tcdata::ProfilePreset::Pal25,
        tcdata::ProfilePreset::Ntsc30,
        tcdata::ProfilePreset::Ntsc2997,
        tcdata::ProfilePreset::Ntsc2997Drop,
        tcdata::ProfilePreset::Film60};
    for (const auto preset : presets)
        if (tcdata::profile_preset(preset) == profile)
            return std::string(tcdata::profile_preset_name(preset));
    return "custom";
}
// Canonical record text per identity (exact comparison for
// session roles/stale; registry order is part of a cue record
// so a pure reorder previews as update; raw timecode fields so
// an encode-profile change is the singleton row only).
std::string encodeProfileRecord(
    const tcdata::EncodeProfile& profile) {
    return "profile\t" + esc(tcdata::encode_profile(profile));
}
std::string cueRecord(const tcdata::Cue& cue, std::size_t order) {
    return "cue\t" + esc(cue.id) + "\t" + esc(cue.label) + "\t" +
           rawTimecode(cue.timecode) + "\t" +
           (cue.enabled ? "1" : "0") + "\t" +
           esc(joinList(cue.tags)) + "\t" +
           (cue.locked ? "1" : "0") + "\t" +
           (cue.favorite ? "1" : "0") + "\t" + esc(cue.note) +
           "\t" + std::to_string(order);
}
std::string templateRecord(const tcdata::CueTemplate& tpl) {
    return "template\t" + esc(tpl.id) + "\t" + esc(tpl.name) +
           "\t" + esc(tpl.label) + "\t" +
           rawTimecode(tpl.timecode) + "\t" +
           (tpl.enabled ? "1" : "0") + "\t" +
           esc(joinList(tpl.tags)) + "\t" +
           (tpl.locked ? "1" : "0") + "\t" +
           (tpl.favorite ? "1" : "0") + "\t" + esc(tpl.note);
}
struct RecordInfo {
    std::string kind, id, name, record;
    bool locked = false;
};
std::vector<RecordInfo> recordsOf(
    const tcdata::CueRegistry& registry) {
    std::vector<RecordInfo> out;
    out.push_back({"profile", "default",
                   presetName(registry.profile()) + " " +
                       std::to_string(registry.profile().fps_num) +
                       "/" +
                       std::to_string(registry.profile().fps_den) +
                       (registry.profile().drop_frame
                            ? " drop-frame"
                            : ""),
                   encodeProfileRecord(registry.profile()), false});
    const std::vector<std::string> order =
        registry.registry_order();
    for (std::size_t i = 0; i < order.size(); ++i) {
        const tcdata::Cue* cue = registry.find(order[i]);
        if (cue == nullptr) continue;
        out.push_back({"cue", cue->id, cue->label,
                       cueRecord(*cue, i), cue->locked});
    }
    for (const tcdata::CueTemplate& tpl : registry.templates())
        out.push_back({"template", tpl.id, tpl.name,
                       templateRecord(tpl), tpl.locked});
    return out;
}
std::string cueJson(const tcdata::Cue& cue,
                    const tcdata::EncodeProfile& profile) {
    return "{\"id\":" + quoted(cue.id) +
           ",\"label\":" + quoted(cue.label) +
           ",\"timecode\":" +
           quoted(timecodeText(cue.timecode, profile)) +
           ",\"enabled\":" + (cue.enabled ? "true" : "false") +
           ",\"locked\":" + (cue.locked ? "true" : "false") +
           ",\"favorite\":" + (cue.favorite ? "true" : "false") +
           ",\"note\":" + quoted(cue.note) +
           ",\"tagsText\":" + quoted(joinList(cue.tags)) + "}";
}
std::string encodeSnapshot(const TcdataProfile& profile,
                           const tcdata::CueRegistry& live) {
    const std::string codec = profile.registry.export_text();
    const std::string liveCodec = live.export_text();
    std::string out = "LUMEN-TCDATA-UI/1\nP\t" + esc(profile.id) +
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
        const tcdata::CueFilter& f = search.filter;
        out += "saved-search\t" + esc(name) + "\t" + esc(f.text) +
               "\t" +
               std::to_string(f.enabled
                                  ? (*f.enabled ? 1 : 0)
                                  : -1) +
               "\t" +
               (f.from ? rawTimecode(*f.from) : std::string()) +
               "\t" +
               (f.through ? rawTimecode(*f.through)
                          : std::string()) +
               "\t" + std::to_string(search.sortIdx) + "\t" +
               (search.descending ? "1" : "0") + "\t" +
               (f.favorites_only ? "1" : "0") + "\t" +
               (f.locked_only ? "1" : "0") + "\t" +
               std::to_string(f.tags_any.size());
        for (const std::string& tag : f.tags_any)
            out += "\t" + esc(tag);
        out += "\n";
    }
    out += "end\n";
    return out;
}
}  // namespace

std::string ShowEngine::tcdataSnapshotEncode() const {
    return encodeSnapshot(tcdataProfile_, tcdataLive_);
}
bool ShowEngine::tcdataSnapshotDecode(
    const std::string& text, TcdataProfile& profile,
    tcdata::CueRegistry& live) const {
    // Cap is on the decoded snapshot; the SHOWEXEC hex line is
    // checked at 2 MiB before decode in show_engine.cpp.
    if (text.size() > 1024 * 1024) return false;
    const std::string header = "LUMEN-TCDATA-UI/1\n";
    if (text.rfind(header, 0) != 0) return false;
    std::size_t pos = header.size();
    auto readLine = [&](std::string& line) {
        const std::size_t eol = text.find('\n', pos);
        if (eol == std::string::npos) return false;
        line = text.substr(pos, eol - pos);
        pos = eol + 1;
        return true;
    };
    TcdataProfile candidate;
    tcdata::CueRegistry liveCandidate;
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
    if (!candidate.registry.import_text(codec, &error) ||
        !liveCandidate.import_text(liveCodec, &error))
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
                   fields.size() >= 11 && haveTeach) {
            std::string name;
            TcdataSavedSearch search;
            std::size_t sort = 0, tagCount = 0;
            if (!unesc(fields[1], name) ||
                !unesc(fields[2], search.filter.text) ||
                !parseCount(fields[6], sort) || sort > 4 ||
                !flag(fields[7], search.descending) ||
                !flag(fields[8], search.filter.favorites_only) ||
                !flag(fields[9], search.filter.locked_only) ||
                !parseCount(fields[10], tagCount) ||
                fields.size() != 11 + tagCount)
                return false;
            if (fields[3] == "-1") {
                search.filter.enabled.reset();
            } else if (fields[3] == "0" || fields[3] == "1") {
                search.filter.enabled = fields[3] == "1";
            } else {
                return false;
            }
            if (!fields[4].empty()) {
                tcdata::Timecode tc;
                if (!parseRawTimecode(fields[4], tc)) return false;
                search.filter.from = tc;
            }
            if (!fields[5].empty()) {
                tcdata::Timecode tc;
                if (!parseRawTimecode(fields[5], tc)) return false;
                search.filter.through = tc;
            }
            for (std::size_t i = 0; i < tagCount; ++i) {
                std::string tag;
                if (!unesc(fields[11 + i], tag)) return false;
                search.filter.tags_any.push_back(tag);
            }
            search.sortIdx = static_cast<int>(sort);
            if (!candidate.savedSearches.emplace(name, search)
                     .second)
                return false;
        } else {
            return false;
        }
    }
    if (!haveTeach || !haveEnd || !canonicalProfile(candidate) ||
        !canonicalRegistry(liveCandidate))
        return false;
    profile = std::move(candidate);
    live = std::move(liveCandidate);
    return true;
}
void ShowEngine::tcdataResetState() {
    tcdataProfile_ = TcdataProfile{};
    tcdataLive_ = tcdata::CueRegistry(tcdata::EncodeProfile{});
    tcdataFilter_ = tcdata::CueFilter{};
    tcdataSortIdx_ = 2;
    tcdataDescending_ = false;
    tcdataBatch_ = tcdata::BatchResult{};
    tcdataBatchOp_.clear();
    tcdataBatchSet_ = false;
    tcdataImportResult_ = tcdata::ImportResult{};
    tcdataImportSet_ = false;
    tcdataProposal_ = tcdata::CueProposal{};
    tcdataPreviewText_.clear();
    tcdataReportFormat_ = 0;
    std::string error;
    const auto report = tcdataProfile_.registry.report(0, &error);
    tcdataReportText_ = report ? *report : std::string();
    tcdataCaptured_ = false;
    tcdataHasPreview_ = false;
    tcdataEntries_.clear();
    tcdataUndo_.clear();
    tcdataRedo_.clear();
    tcdataSessionUndo_.clear();
    tcdataSessionRedo_.clear();
}
void ShowEngine::tcdataCopyStateFrom(const ShowEngine& o) {
    tcdataProfile_ = o.tcdataProfile_;
    tcdataLive_ = o.tcdataLive_;
    tcdataFilter_ = o.tcdataFilter_;
    tcdataSortIdx_ = o.tcdataSortIdx_;
    tcdataDescending_ = o.tcdataDescending_;
    tcdataBatch_ = o.tcdataBatch_;
    tcdataBatchOp_ = o.tcdataBatchOp_;
    tcdataBatchSet_ = o.tcdataBatchSet_;
    tcdataImportResult_ = o.tcdataImportResult_;
    tcdataImportSet_ = o.tcdataImportSet_;
    tcdataProposal_ = o.tcdataProposal_;
    tcdataPreviewText_ = o.tcdataPreviewText_;
    tcdataReportText_ = o.tcdataReportText_;
    tcdataReportFormat_ = o.tcdataReportFormat_;
    tcdataCaptured_ = o.tcdataCaptured_;
    tcdataHasPreview_ = o.tcdataHasPreview_;
    tcdataEntries_ = o.tcdataEntries_;
    tcdataUndo_ = o.tcdataUndo_;
    tcdataRedo_ = o.tcdataRedo_;
    tcdataSessionUndo_ = o.tcdataSessionUndo_;
    tcdataSessionRedo_ = o.tcdataSessionRedo_;
}
void ShowEngine::tcdataRestoreState(TcdataProfile profile,
                                    tcdata::CueRegistry live) {
    tcdataResetState();
    tcdataProfile_ = std::move(profile);
    tcdataLive_ = std::move(live);
    std::string error;
    const auto report = tcdataProfile_.registry.report(0, &error);
    tcdataReportText_ = report ? *report : std::string();
}
bool ShowEngine::commitTcdataProfile(TcdataProfile candidate) {
    if (!canonicalProfile(candidate)) return false;
    if (encodeSnapshot(tcdataProfile_, tcdataLive_) ==
        encodeSnapshot(candidate, tcdataLive_))
        return true;  // identical no-op: preview stays valid
    tcdataUndo_.push_back(tcdataProfile_);
    if (tcdataUndo_.size() > 32)
        tcdataUndo_.erase(tcdataUndo_.begin());
    tcdataRedo_.clear();
    tcdataProfile_ = std::move(candidate);
    if (tcdataCaptured_) tcdataHasPreview_ = false;
    std::string error;
    const auto report = tcdataProfile_.registry.report(
        tcdataReportFormat_, &error);
    if (report) tcdataReportText_ = *report;
    bump(ChangeDomain::Tcdata);
    return true;
}
void ShowEngine::clearTcdataSession() {
    tcdataCaptured_ = false;
    tcdataHasPreview_ = false;
    tcdataEntries_.clear();
}
bool ShowEngine::tcdataSetEncodeProfilePreset(
    const std::string& name) {
    tcdata::EncodeProfile profile;
    if (!tcdata::profile_preset(trim(name), profile)) return false;
    TcdataProfile candidate = tcdataProfile_;
    std::string error;
    if (!candidate.registry.set_profile(profile, &error))
        return false;
    return commitTcdataProfile(std::move(candidate));
}
bool ShowEngine::tcdataSetEncodeProfile(int fpsNum, int fpsDen,
                                        bool dropFrame) {
    if (fpsNum < 0 || fpsDen < 0) return false;
    TcdataProfile candidate = tcdataProfile_;
    std::string error;
    if (!candidate.registry.set_profile(
            {static_cast<std::uint32_t>(fpsNum),
             static_cast<std::uint32_t>(fpsDen), dropFrame},
            &error))
        return false;
    return commitTcdataProfile(std::move(candidate));
}
bool ShowEngine::tcdataSetCue(const tcdata::Cue& cue) {
    TcdataProfile candidate = tcdataProfile_;
    tcdata::Cue value = cue;
    value.id = trim(value.id);
    if (const tcdata::Cue* existing =
            candidate.registry.find(value.id)) {
        value.locked = existing->locked;
        value.favorite = existing->favorite;
        value.note = existing->note;
    }
    std::string error;
    if (!candidate.registry.upsert(std::move(value), &error))
        return false;
    return commitTcdataProfile(std::move(candidate));
}
bool ShowEngine::tcdataRemoveCue(const std::string& id) {
    TcdataProfile candidate = tcdataProfile_;
    const std::string cid = trim(id);
    if (candidate.registry.find(cid) == nullptr ||
        !candidate.registry.erase(cid))
        return false;
    return commitTcdataProfile(std::move(candidate));
}
bool ShowEngine::tcdataApplyTemplate(
    const std::string& templateName, const std::string& cueId) {
    // Stored cue only: no clock/source is read, nothing fires.
    TcdataProfile candidate = tcdataProfile_;
    const std::string name = trim(templateName);
    std::string error;
    if (candidate.registry.find_template(name) != nullptr) {
        if (!candidate.registry.apply_user_template(
                name, trim(cueId), &error))
            return false;
        return commitTcdataProfile(std::move(candidate));
    }
    constexpr tcdata::CueTemplatePreset presets[] = {
        tcdata::CueTemplatePreset::Opening,
        tcdata::CueTemplatePreset::Intermission,
        tcdata::CueTemplatePreset::Finale};
    for (const auto preset : presets) {
        if (name == tcdata::cue_template_name(preset)) {
            if (!candidate.registry.add(
                    tcdata::cue_template(preset, trim(cueId)),
                    &error))
                return false;
            return commitTcdataProfile(std::move(candidate));
        }
    }
    return false;
}
bool ShowEngine::tcdataSetLocked(const std::string& id,
                                 bool value) {
    TcdataProfile candidate = tcdataProfile_;
    std::string error;
    if (!candidate.registry.set_locked(trim(id), value, &error))
        return false;
    return commitTcdataProfile(std::move(candidate));
}
bool ShowEngine::tcdataSetFavorite(const std::string& id,
                                   bool value) {
    TcdataProfile candidate = tcdataProfile_;
    std::string error;
    if (!candidate.registry.set_favorite(trim(id), value, &error))
        return false;
    return commitTcdataProfile(std::move(candidate));
}
bool ShowEngine::tcdataSetNote(const std::string& id,
                               const std::string& note) {
    TcdataProfile candidate = tcdataProfile_;
    std::string error;
    if (!candidate.registry.set_note(trim(id), note, &error))
        return false;
    return commitTcdataProfile(std::move(candidate));
}
bool ShowEngine::tcdataSetTags(
    const std::string& id, const std::vector<std::string>& tags) {
    TcdataProfile candidate = tcdataProfile_;
    std::vector<std::string> values;
    for (const std::string& tag : tags) {
        if (trim(tag).empty()) return false;
        values.push_back(trim(tag));
    }
    std::string error;
    if (!candidate.registry.set_tags(trim(id), values, &error))
        return false;
    return commitTcdataProfile(std::move(candidate));
}
bool ShowEngine::tcdataMoveCue(const std::string& id,
                               int newIndex) {
    if (newIndex < 0) return false;
    TcdataProfile candidate = tcdataProfile_;
    std::string error;
    if (!candidate.registry.move_cue(
            trim(id), static_cast<std::size_t>(newIndex), &error))
        return false;
    return commitTcdataProfile(std::move(candidate));
}
bool ShowEngine::tcdataRenameCue(const std::string& id,
                                 const std::string& newId) {
    TcdataProfile candidate = tcdataProfile_;
    std::string error;
    if (!candidate.registry.rename_cue(trim(id), trim(newId),
                                       &error))
        return false;
    return commitTcdataProfile(std::move(candidate));
}
bool ShowEngine::tcdataDuplicateCue(const std::string& id,
                                    const std::string& newId) {
    TcdataProfile candidate = tcdataProfile_;
    std::string error;
    if (!candidate.registry.duplicate_cue(trim(id), trim(newId),
                                          &error))
        return false;
    return commitTcdataProfile(std::move(candidate));
}
bool ShowEngine::tcdataSetTemplate(
    const tcdata::CueTemplate& value) {
    TcdataProfile candidate = tcdataProfile_;
    tcdata::CueTemplate next = value;
    next.id = trim(next.id);
    if (const tcdata::CueTemplate* existing =
            candidate.registry.find_template(next.id)) {
        next.locked = existing->locked;
        next.favorite = existing->favorite;
        next.note = existing->note;
    }
    std::string error;
    if (!candidate.registry.upsert_template(std::move(next),
                                            &error))
        return false;
    return commitTcdataProfile(std::move(candidate));
}
bool ShowEngine::tcdataRemoveTemplate(const std::string& id) {
    TcdataProfile candidate = tcdataProfile_;
    std::string error;
    if (!candidate.registry.erase_template(trim(id), &error))
        return false;
    return commitTcdataProfile(std::move(candidate));
}
bool ShowEngine::tcdataRenameTemplate(
    const std::string& templateId, const std::string& newName) {
    TcdataProfile candidate = tcdataProfile_;
    std::string error;
    if (!candidate.registry.rename_template(trim(templateId),
                                            newName, &error))
        return false;
    return commitTcdataProfile(std::move(candidate));
}
bool ShowEngine::tcdataAddTemplateFromCue(
    const std::string& templateId, const std::string& name,
    const std::string& cueId) {
    TcdataProfile candidate = tcdataProfile_;
    std::string error;
    if (!candidate.registry.add_template_from_cue(
            trim(templateId), name, trim(cueId), &error))
        return false;
    return commitTcdataProfile(std::move(candidate));
}
bool ShowEngine::tcdataBatch(const std::vector<std::string>& ids,
                             const std::string& op,
                             const std::string& valueText,
                             int valueInt) {
    TcdataProfile candidate = tcdataProfile_;
    std::vector<std::string> list;
    for (const std::string& id : ids)
        if (!trim(id).empty()) list.push_back(trim(id));
    std::string error;
    const tcdata::BatchResult result =
        candidate.registry.batch_cues(list, trim(op), valueText,
                                      valueInt, &error);
    if (!result.valid) return false;
    tcdataBatch_ = result;
    tcdataBatchOp_ = trim(op);
    tcdataBatchSet_ = true;
    const bool ok = commitTcdataProfile(std::move(candidate));
    if (ok) bump(ChangeDomain::Tcdata);
    return ok;
}
bool ShowEngine::tcdataReport(int format) {
    if (format < 0 || format > 2) return false;
    std::string error;
    const auto text =
        tcdataProfile_.registry.report(format, &error);
    if (!text) return false;
    tcdataReportFormat_ = format;
    tcdataReportText_ = *text;
    bump(ChangeDomain::Tcdata);
    return true;
}
bool ShowEngine::tcdataImportData(const std::string& encoded) {
    if (encoded.size() > 512 * 1024) return false;
    TcdataProfile candidate = tcdataProfile_;
    std::string error;
    if (!candidate.registry.import_text(encoded, &error))
        return false;
    tcdataImportResult_ = tcdata::ImportResult{};
    tcdataImportResult_.valid = true;
    tcdataImportSet_ = true;
    const bool ok = commitTcdataProfile(std::move(candidate));
    if (ok) bump(ChangeDomain::Tcdata);
    return ok;
}
bool ShowEngine::tcdataImportPolicy(const std::string& encoded,
                                    int policy) {
    if (encoded.size() > 512 * 1024 || policy < 0 || policy > 3)
        return false;
    TcdataProfile candidate = tcdataProfile_;
    tcdata::ImportResult result;
    std::string error;
    if (!candidate.registry.import_policy(
            encoded, static_cast<tcdata::ImportPolicy>(policy),
            &result, &error))
        return false;
    tcdataImportResult_ = result;
    tcdataImportSet_ = true;
    const bool ok = commitTcdataProfile(std::move(candidate));
    if (ok) bump(ChangeDomain::Tcdata);
    return ok;
}
std::string ShowEngine::tcdataExportData() const {
    return tcdataProfile_.registry.export_text();
}
bool ShowEngine::tcdataSetProfileName(const std::string& name) {
    TcdataProfile candidate = tcdataProfile_;
    candidate.name = name;
    return commitTcdataProfile(std::move(candidate));
}
bool ShowEngine::tcdataRequestOutput(bool enabled) {
    // Interlock: no device/source/clock exists to enable.
    return !enabled;
}
bool ShowEngine::tcdataSearch(const std::string& text,
                              int enabledIdx,
                              const std::string& fromText,
                              const std::string& throughText,
                              const std::vector<std::string>& tags,
                              int sortIdx, bool descending,
                              bool favoritesOnly, bool lockedOnly) {
    if (enabledIdx < -1 || enabledIdx > 1 || sortIdx < 0 ||
        sortIdx > 4)
        return false;
    TcdataSavedSearch search;
    search.filter.text = text;
    if (enabledIdx >= 0) search.filter.enabled = enabledIdx == 1;
    std::string error;
    const auto& profile = tcdataProfile_.registry.profile();
    if (!trim(fromText).empty()) {
        tcdata::Timecode tc;
        if (!tcdata::decode_timecode(trim(fromText), profile, tc,
                                     &error))
            return false;
        search.filter.from = tc;
    }
    if (!trim(throughText).empty()) {
        tcdata::Timecode tc;
        if (!tcdata::decode_timecode(trim(throughText), profile,
                                     tc, &error))
            return false;
        search.filter.through = tc;
    }
    for (const std::string& tag : tags)
        if (!trim(tag).empty())
            search.filter.tags_any.push_back(trim(tag));
    search.filter.favorites_only = favoritesOnly;
    search.filter.locked_only = lockedOnly;
    search.sortIdx = sortIdx;
    search.descending = descending;
    if (!canonicalFilter(search)) return false;
    tcdataFilter_ = search.filter;
    tcdataSortIdx_ = search.sortIdx;
    tcdataDescending_ = search.descending;
    bump(ChangeDomain::Tcdata);
    return true;
}
bool ShowEngine::tcdataSaveSearch(const std::string& name) {
    TcdataProfile candidate = tcdataProfile_;
    TcdataSavedSearch search;
    search.filter = tcdataFilter_;
    search.sortIdx = tcdataSortIdx_;
    search.descending = tcdataDescending_;
    candidate.savedSearches[trim(name)] = search;
    return commitTcdataProfile(std::move(candidate));
}
bool ShowEngine::tcdataApplySavedSearch(const std::string& name) {
    const auto it =
        tcdataProfile_.savedSearches.find(trim(name));
    if (it == tcdataProfile_.savedSearches.end()) return false;
    tcdataFilter_ = it->second.filter;
    tcdataSortIdx_ = it->second.sortIdx;
    tcdataDescending_ = it->second.descending;
    bump(ChangeDomain::Tcdata);
    return true;
}
bool ShowEngine::tcdataDeleteSavedSearch(const std::string& name) {
    TcdataProfile candidate = tcdataProfile_;
    if (!candidate.savedSearches.erase(trim(name))) return false;
    return commitTcdataProfile(std::move(candidate));
}
bool ShowEngine::tcdataPropose(
    const std::string& purpose,
    const std::vector<std::string>& tags, bool favorite) {
    tcdata::CueRequest request;
    request.purpose = purpose;
    for (const std::string& tag : tags)
        if (!trim(tag).empty()) request.tags.push_back(trim(tag));
    request.favorite = favorite;
    tcdataProposal_ = tcdata::propose_cue(
        tcdataProfile_.registry, request, tcdataProfile_.teach);
    tcdataPreviewText_ =
        tcdataProposal_.valid
            ? tcdata::preview_cue(tcdataProfile_.registry,
                                  tcdataProposal_.cue)
            : std::string();
    bump(ChangeDomain::Tcdata);
    return tcdataProposal_.valid;
}
bool ShowEngine::tcdataPreviewProposal(const std::string& cueId) {
    if (!tcdataProposal_.valid) return false;
    tcdata::Cue candidate = tcdataProposal_.cue;
    if (!trim(cueId).empty()) candidate.id = trim(cueId);
    tcdataPreviewText_ =
        tcdata::preview_cue(tcdataProfile_.registry, candidate);
    bump(ChangeDomain::Tcdata);
    return true;
}
bool ShowEngine::tcdataApplyProposal(const std::string& cueId) {
    if (!tcdataProposal_.valid) return false;
    tcdata::Cue cue = tcdataProposal_.cue;
    if (!trim(cueId).empty()) cue.id = trim(cueId);
    cue.locked = false;
    TcdataProfile next = tcdataProfile_;
    std::string error;
    // Validated profile-domain intent only: no cue fired, live
    // catalog untouched, no clock/source/device read.
    if (!next.registry.add(std::move(cue), &error)) return false;
    if (!commitTcdataProfile(std::move(next))) return false;
    tcdataProposal_.valid = false;
    tcdataPreviewText_.clear();
    bump(ChangeDomain::Tcdata);
    return true;
}
bool ShowEngine::tcdataTeachFeedback(int mode) {
    if (mode < 0 || mode > 2) return false;
    TcdataProfile candidate = tcdataProfile_;
    if (mode == 0) ++candidate.teach.accepted;
    else if (mode == 2) ++candidate.teach.edited;
    else {
        ++candidate.teach.rejected;
        if (tcdataProposal_.valid) {
            const std::string sig =
                tcdata::cue_signature(tcdataProposal_.cue);
            if (std::find(candidate.teach.rejected_signatures.begin(),
                          candidate.teach.rejected_signatures.end(),
                          sig) ==
                candidate.teach.rejected_signatures.end())
                candidate.teach.rejected_signatures.push_back(sig);
        }
    }
    if (!commitTcdataProfile(std::move(candidate))) return false;
    if (mode == 1) tcdataProposal_.valid = false;
    bump(ChangeDomain::Tcdata);
    return true;
}
std::vector<TcdataEntry> ShowEngine::buildTcdataEntries() const {
    std::vector<TcdataEntry> out;
    std::map<std::string, RecordInfo> liveByKey;
    for (const RecordInfo& r : recordsOf(tcdataLive_))
        liveByKey.emplace(r.kind + ":" + r.id, r);
    std::set<std::string> seen;
    for (const RecordInfo& r :
         recordsOf(tcdataProfile_.registry)) {
        TcdataEntry entry;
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
    for (const RecordInfo& r : recordsOf(tcdataLive_)) {
        if (seen.count(r.kind + ":" + r.id)) continue;
        TcdataEntry entry;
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
TcdataEntry ShowEngine::tcdataEntryComputed(
    const TcdataEntry& stored) const {
    TcdataEntry entry = stored;
    std::optional<std::string> currentProfile, currentLive;
    for (const RecordInfo& r :
         recordsOf(tcdataProfile_.registry))
        if (r.kind == entry.kind && r.id == entry.recordId)
            currentProfile = r.record;
    for (const RecordInfo& r : recordsOf(tcdataLive_))
        if (r.kind == entry.kind && r.id == entry.recordId)
            currentLive = r.record;
    entry.stale = tcdataHasPreview_ &&
                  (currentProfile != entry.profileRecord ||
                   currentLive != entry.liveRecord);
    entry.changed = tcdataHasPreview_ && entry.role != "already";
    return entry;
}
void ShowEngine::pushTcdataSessionUndo() {
    TcdataSnapshot snap;
    snap.captured = tcdataCaptured_;
    snap.hasPreview = tcdataHasPreview_;
    snap.entries = tcdataEntries_;
    snap.liveRestore = tcdataLive_;
    snap.liveGuard = tcdataLive_;
    snap.guardLive = false;
    tcdataSessionUndo_.push_back(std::move(snap));
    if (tcdataSessionUndo_.size() > 32)
        tcdataSessionUndo_.erase(tcdataSessionUndo_.begin());
    tcdataSessionRedo_.clear();
}
void ShowEngine::restoreTcdataSnapshot(const TcdataSnapshot& snap) {
    tcdataCaptured_ = snap.captured;
    tcdataHasPreview_ = snap.hasPreview;
    tcdataEntries_ = snap.entries;
    tcdataLive_ = snap.liveRestore;
    bump(ChangeDomain::Tcdata);
}
bool ShowEngine::tcdataCapture() {
    pushTcdataSessionUndo();
    tcdataEntries_ = buildTcdataEntries();
    tcdataCaptured_ = true;
    tcdataHasPreview_ = true;
    bump(ChangeDomain::Tcdata);
    return true;
}
bool ShowEngine::tcdataPreview() {
    if (!tcdataCaptured_) return false;
    pushTcdataSessionUndo();
    tcdataEntries_ = buildTcdataEntries();
    tcdataHasPreview_ = true;
    bump(ChangeDomain::Tcdata);
    return true;
}
bool ShowEngine::tcdataClearPreview() {
    if (!tcdataCaptured_ || !tcdataHasPreview_) return false;
    pushTcdataSessionUndo();
    tcdataHasPreview_ = false;
    bump(ChangeDomain::Tcdata);
    return true;
}
bool ShowEngine::tcdataApply() {
    if (!tcdataCaptured_ || !tcdataHasPreview_) return false;
    const TcdataState st = tcdataState();
    if (!st.canApply) return false;
    pushTcdataSessionUndo();
    // Atomic catalog copy only: live layer becomes the profile
    // CueRegistry. Programmer, cue/playback, output and any
    // clock/source/device state are never touched (none exists).
    tcdataLive_ = tcdataProfile_.registry;
    tcdataEntries_ = buildTcdataEntries();
    tcdataHasPreview_ = true;
    if (!tcdataSessionUndo_.empty()) {
        tcdataSessionUndo_.back().liveGuard = tcdataLive_;
        tcdataSessionUndo_.back().guardLive = true;
    }
    bump(ChangeDomain::Tcdata);
    return true;
}
bool ShowEngine::tcdataDiscard() {
    if (!tcdataCaptured_) return false;
    pushTcdataSessionUndo();
    clearTcdataSession();
    bump(ChangeDomain::Tcdata);
    return true;
}
bool ShowEngine::tcdataSessionUndo() {
    if (tcdataSessionUndo_.empty()) return false;
    const TcdataSnapshot snap = tcdataSessionUndo_.back();
    if (snap.guardLive &&
        tcdataLive_.export_text() != snap.liveGuard.export_text())
        return false;
    TcdataSnapshot redo;
    redo.captured = tcdataCaptured_;
    redo.hasPreview = tcdataHasPreview_;
    redo.entries = tcdataEntries_;
    redo.liveRestore = tcdataLive_;
    redo.liveGuard = snap.liveRestore;
    redo.guardLive = snap.guardLive;
    tcdataSessionUndo_.pop_back();
    tcdataSessionRedo_.push_back(std::move(redo));
    if (tcdataSessionRedo_.size() > 32)
        tcdataSessionRedo_.erase(tcdataSessionRedo_.begin());
    restoreTcdataSnapshot(snap);
    return true;
}
bool ShowEngine::tcdataSessionRedo() {
    if (tcdataSessionRedo_.empty()) return false;
    const TcdataSnapshot snap = tcdataSessionRedo_.back();
    if (snap.guardLive &&
        tcdataLive_.export_text() != snap.liveGuard.export_text())
        return false;
    TcdataSnapshot undo;
    undo.captured = tcdataCaptured_;
    undo.hasPreview = tcdataHasPreview_;
    undo.entries = tcdataEntries_;
    undo.liveRestore = tcdataLive_;
    undo.liveGuard = snap.liveRestore;
    undo.guardLive = snap.guardLive;
    tcdataSessionRedo_.pop_back();
    tcdataSessionUndo_.push_back(std::move(undo));
    if (tcdataSessionUndo_.size() > 32)
        tcdataSessionUndo_.erase(tcdataSessionUndo_.begin());
    restoreTcdataSnapshot(snap);
    return true;
}
bool ShowEngine::tcdataUndo() {
    if (tcdataUndo_.empty()) return false;
    tcdataRedo_.push_back(tcdataProfile_);
    tcdataProfile_ = tcdataUndo_.back();
    tcdataUndo_.pop_back();
    if (tcdataCaptured_) tcdataHasPreview_ = false;
    std::string error;
    const auto report = tcdataProfile_.registry.report(
        tcdataReportFormat_, &error);
    if (report) tcdataReportText_ = *report;
    bump(ChangeDomain::Tcdata);
    return true;
}
bool ShowEngine::tcdataRedo() {
    if (tcdataRedo_.empty()) return false;
    tcdataUndo_.push_back(tcdataProfile_);
    tcdataProfile_ = tcdataRedo_.back();
    tcdataRedo_.pop_back();
    if (tcdataCaptured_) tcdataHasPreview_ = false;
    std::string error;
    const auto report = tcdataProfile_.registry.report(
        tcdataReportFormat_, &error);
    if (report) tcdataReportText_ = *report;
    bump(ChangeDomain::Tcdata);
    return true;
}
TcdataState ShowEngine::tcdataState() const {
    TcdataState st;
    st.captured = tcdataCaptured_;
    st.hasPreview = tcdataCaptured_ && tcdataHasPreview_;
    st.profile = tcdataProfile_;
    st.live = tcdataLive_;
    st.canUndo = !tcdataUndo_.empty();
    st.canRedo = !tcdataRedo_.empty();
    st.canSessionUndo = !tcdataSessionUndo_.empty();
    st.canSessionRedo = !tcdataSessionRedo_.empty();
    st.batch = tcdataBatch_;
    st.batchOp = tcdataBatchSet_ ? tcdataBatchOp_ : "";
    st.importResult = tcdataImportResult_;
    st.proposal = tcdataProposal_;
    st.previewText = tcdataPreviewText_;
    st.reportText = tcdataReportText_;
    st.reportFormat = tcdataReportFormat_;
    if (!tcdataCaptured_) return st;
    std::set<std::string> capturedKeys;
    for (const TcdataEntry& stored : tcdataEntries_) {
        TcdataEntry entry = tcdataEntryComputed(stored);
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
             recordsOf(tcdataProfile_.registry))
            if (!capturedKeys.count(r.kind + ":" + r.id))
                ++st.staleCount;
        for (const RecordInfo& r : recordsOf(tcdataLive_))
            if (!capturedKeys.count(r.kind + ":" + r.id))
                ++st.staleCount;
    }
    st.canApply = st.hasPreview && st.staleCount == 0 &&
                  st.lockedCount == 0 && st.changedCount > 0;
    return st;
}
std::string ShowEngine::tcdataStateJson() const {
    const TcdataState st = tcdataState();
    const tcdata::CueRegistry& registry = st.profile.registry;
    const tcdata::TcStats stats = registry.stats();
    const auto shown = registry.query(
        tcdataFilter_,
        static_cast<tcdata::SortField>(tcdataSortIdx_),
        tcdataDescending_ ? tcdata::SortDirection::Descending
                          : tcdata::SortDirection::Ascending);
    const tcdata::EncodeProfile& profile = registry.profile();
    const std::string snapshot = tcdataSnapshotEncode();
    TcdataProfile restored;
    tcdata::CueRegistry restoredLive;
    const bool codecOk =
        tcdataSnapshotDecode(snapshot, restored, restoredLive) &&
        encodeSnapshot(restored, restoredLive) == snapshot;
    const std::string stateExport = registry.export_text();
    std::string out = "{\"txOff\":true,\"engineOwned\":true";
    out += ",\"physicalOutputEnabled\":false,\"priority\":40";
    out += ",\"catalogOrder\":40";
    out += ",\"layer\":\"timecode-library-inert\"";
    out += ",\"rendered\":false,\"programmerContribution\":false";
    out += ",\"noDevice\":true,\"deviceRead\":false";
    out += ",\"sourceRead\":false,\"clockRead\":false";
    out += ",\"cueFired\":false,\"currentPositionPresent\":false";
    out += ",\"transportPresent\":false";
    out += ",\"cueCount\":" + std::to_string(registry.size());
    out += ",\"enabledCount\":" + std::to_string(stats.enabled);
    out += ",\"shownCues\":" + std::to_string(shown.size());
    out += ",\"fpsNum\":" + std::to_string(profile.fps_num);
    out += ",\"fpsDen\":" + std::to_string(profile.fps_den);
    out += ",\"dropFrame\":" +
           std::string(profile.drop_frame ? "true" : "false");
    out += ",\"presetName\":" + quoted(presetName(profile));
    out += ",\"profileEncoded\":" +
           quoted(tcdata::encode_profile(profile));
    out += ",\"templateCount\":" + std::to_string(stats.templates);
    out += ",\"liveCount\":" +
           std::to_string(1 + st.live.size() +
                          st.live.templates().size());
    out += ",\"liveCueCount\":" + std::to_string(st.live.size());
    out += ",\"liveTemplateCount\":" +
           std::to_string(st.live.templates().size());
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
    const std::vector<std::string> order =
        registry.registry_order();
    for (std::size_t i = 0; i < order.size(); ++i)
        out += (i ? "," : "") + quoted(order[i]);
    out += "],\"liveRegistryOrder\":[";
    const std::vector<std::string> liveOrder =
        st.live.registry_order();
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
           std::string(tcdataBatchSet_ ? "true" : "false") +
           ",\"op\":" + quoted(st.batchOp) +
           ",\"changed\":" + std::to_string(st.batch.changed) +
           ",\"locked\":" + std::to_string(st.batch.locked) +
           ",\"missing\":" + std::to_string(st.batch.missing) +
           ",\"skipped\":" + std::to_string(st.batch.skipped) + "}";
    out += ",\"importResult\":{\"valid\":" +
           std::string(tcdataImportSet_ ? "true" : "false") +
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
           std::string(st.proposal.valid ? "true" : "false");
    if (st.proposal.valid) {
        out += ",\"score\":" + std::to_string(st.proposal.score);
        out += ",\"rationale\":" + quoted(st.proposal.rationale);
        out += ",\"explain\":" + quoted(st.proposal.explain);
        out += ",\"preview\":" + quoted(st.previewText);
        out += ",\"cue\":" + cueJson(st.proposal.cue, profile);
    }
    out += "},\"presets\":[";
    constexpr tcdata::ProfilePreset presets[] = {
        tcdata::ProfilePreset::Film24, tcdata::ProfilePreset::Pal25,
        tcdata::ProfilePreset::Ntsc30,
        tcdata::ProfilePreset::Ntsc2997,
        tcdata::ProfilePreset::Ntsc2997Drop,
        tcdata::ProfilePreset::Film60};
    first = true;
    for (const auto preset : presets) {
        if (!first) out += ",";
        first = false;
        const tcdata::EncodeProfile p =
            tcdata::profile_preset(preset);
        out += "{\"name\":" +
               quoted(std::string(
                   tcdata::profile_preset_name(preset))) +
               ",\"fpsNum\":" + std::to_string(p.fps_num) +
               ",\"fpsDen\":" + std::to_string(p.fps_den) +
               ",\"dropFrame\":" +
               (p.drop_frame ? "true" : "false") + "}";
    }
    out += "],\"templates\":[";
    constexpr tcdata::CueTemplatePreset templatePresets[] = {
        tcdata::CueTemplatePreset::Opening,
        tcdata::CueTemplatePreset::Intermission,
        tcdata::CueTemplatePreset::Finale};
    first = true;
    for (const auto preset : templatePresets) {
        if (!first) out += ",";
        first = false;
        const tcdata::Cue cue =
            tcdata::cue_template(preset, "template");
        out += "{\"name\":" +
               quoted(std::string(
                   tcdata::cue_template_name(preset))) +
               ",\"id\":" +
               quoted(std::string(
                   tcdata::cue_template_name(preset))) +
               ",\"kind\":\"preset\",\"label\":" + quoted(cue.label) +
               ",\"enabled\":true,\"locked\":false,"
               "\"favorite\":false,\"note\":\"\",\"tagsText\":" +
               quoted(joinList(cue.tags)) + ",\"timecode\":" +
               quoted(timecodeText(cue.timecode, profile)) + "}";
    }
    for (const tcdata::CueTemplate& tpl : registry.templates()) {
        out += ",{\"name\":" + quoted(tpl.name) +
               ",\"id\":" + quoted(tpl.id) +
               ",\"kind\":\"user\",\"label\":" + quoted(tpl.label) +
               ",\"enabled\":" + (tpl.enabled ? "true" : "false") +
               ",\"locked\":" + (tpl.locked ? "true" : "false") +
               ",\"favorite\":" + (tpl.favorite ? "true" : "false") +
               ",\"note\":" + quoted(tpl.note) +
               ",\"tagsText\":" + quoted(joinList(tpl.tags)) +
               ",\"timecode\":" +
               quoted(timecodeText(tpl.timecode, profile)) + "}";
    }
    out += "],\"cues\":[";
    first = true;
    for (const tcdata::Cue& cue : shown) {
        if (!first) out += ",";
        first = false;
        out += cueJson(cue, profile);
    }
    out += "],\"liveCues\":[";
    first = true;
    for (const std::string& id : liveOrder) {
        const tcdata::Cue* cue = st.live.find(id);
        if (cue == nullptr) continue;
        if (!first) out += ",";
        first = false;
        out += cueJson(*cue, st.live.profile());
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
    for (const TcdataEntry& entry : st.entries) {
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

// Beatdata adoption in ShowEngine (S22.91 profile).
// Declared inert beat-library layer: profile records are
// copied by identity (profile:id, preset:id) into the live
// catalog only through the explicit session below. Track
// profiles/beat grids/presets are static catalog data:
// nothing is rendered, no audio device/file is read or
// analysed, no playback/current-track/beat phase exists, and
// cue/playback/programmer/output are untouched. TX OFF.
#include "lumen/engine/show_engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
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
// Canonical Catalog: engine caps + exact core codec round-trip
// (validates profiles/grids/presets, locked/favorite/note/
// tags, registry/preset order, safety row noAudioDevice/txOff).
bool canonicalCatalog(beatdata::Catalog& catalog) {
    if (catalog.profile_count() > 256 ||
        catalog.presets().size() > 128)
        return false;
    std::size_t grids = 0;
    for (const beatdata::Profile& p : catalog.profiles())
        grids += p.grids.size();
    if (grids > 1024) return false;
    const std::string codec = catalog.export_catalog();
    if (codec.size() > 512 * 1024) return false;
    beatdata::Catalog restored;
    std::string error;
    if (!restored.import_catalog(codec, &error) ||
        restored.export_catalog() != codec)
        return false;
    catalog = std::move(restored);
    return true;
}
bool canonicalFilter(BeatdataSavedSearch& search) {
    beatdata::Filter& f = search.filter;
    f.text = trim(f.text);
    if (f.tag) {
        f.tag = trim(*f.tag);
        if (f.tag->empty()) f.tag.reset();
        else if (!validText(*f.tag, 64)) return false;
    }
    std::vector<std::string> tags;
    for (const std::string& tag : f.tags_any) {
        const std::string value = trim(tag);
        if (!validText(value, 64)) return false;
        tags.push_back(value);
    }
    std::sort(tags.begin(), tags.end());
    tags.erase(std::unique(tags.begin(), tags.end()), tags.end());
    f.tags_any = std::move(tags);
    auto bpmOk = [](const std::optional<double>& v) {
        return !v || (std::isfinite(*v) && *v >= 0.0 &&
                      *v <= 10000.0);
    };
    return validText(f.text, 128, true) && search.sortIdx >= 0 &&
           search.sortIdx <= 6 && bpmOk(f.min_bpm) &&
           bpmOk(f.max_bpm) &&
           (!f.min_duration_ms || !f.max_duration_ms ||
            *f.min_duration_ms <= *f.max_duration_ms) &&
           (!f.min_bpm || !f.max_bpm || *f.min_bpm <= *f.max_bpm);
}
bool canonicalProfile(BeatdataProfile& profile) {
    profile.id = trim(profile.id);
    profile.name = trim(profile.name);
    if (!validText(profile.id, 64) ||
        !validText(profile.name, 128) ||
        profile.savedSearches.size() > 64 ||
        profile.teach.accepted > 1000000000u ||
        profile.teach.rejected > 1000000000u ||
        profile.teach.edited > 1000000000u ||
        profile.teach.rejected_signatures.size() > 64 ||
        !canonicalCatalog(profile.catalog))
        return false;
    std::set<std::string> signatures;
    for (std::string& sig : profile.teach.rejected_signatures) {
        sig = trim(sig);
        if (!validText(sig, 512) || !signatures.insert(sig).second)
            return false;
    }
    std::map<std::string, BeatdataSavedSearch> searches;
    for (const auto& entry : profile.savedSearches) {
        const std::string name = trim(entry.first);
        BeatdataSavedSearch search = entry.second;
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
bool parseI64(const std::string& text, std::int64_t& out) {
    if (text.empty() || text.size() > 19) return false;
    const bool neg = text[0] == '-';
    std::size_t value = 0;
    if (!parseCount(text.substr(neg ? 1 : 0), value) ||
        value > 9000000000000000000ull)
        return false;
    out = neg ? -static_cast<std::int64_t>(value)
              : static_cast<std::int64_t>(value);
    return true;
}
bool parseDouble(const std::string& text, double& out) {
    if (text.empty() || text.size() > 32) return false;
    char* end = nullptr;
    out = std::strtod(text.c_str(), &end);
    return end != text.c_str() && *end == '\0' &&
           std::isfinite(out);
}
std::string num(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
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
std::string gridRecord(const beatdata::BeatGrid& g) {
    std::string markers;
    for (std::size_t i = 0; i < g.beat_markers_ms.size(); ++i) {
        if (i) markers += ",";
        markers += std::to_string(g.beat_markers_ms[i]);
    }
    return esc(g.id) + ":" + num(g.bpm) + ":" +
           std::to_string(g.beats_per_bar) + ":" +
           std::to_string(g.offset_ms) + ":" + num(g.confidence) +
           ":" + markers;
}
// Canonical record text per identity (exact comparison for
// session roles/stale; registry/preset order is part of a
// record so a pure reorder previews as update).
std::string profileRecord(const beatdata::Profile& p,
                          std::size_t order) {
    std::string grids;
    for (const beatdata::BeatGrid& g : p.grids) {
        if (!grids.empty()) grids += ";";
        grids += gridRecord(g);
    }
    return "profile\t" + esc(p.id) + "\t" + esc(p.title) + "\t" +
           esc(p.artist) + "\t" + std::to_string(p.duration_ms) +
           "\t" + esc(joinList(p.tags)) + "\t" + esc(p.notes) +
           "\t" + (p.locked ? "1" : "0") + "\t" +
           (p.favorite ? "1" : "0") + "\t" + grids + "\t" +
           std::to_string(order);
}
std::string presetRecord(const beatdata::BeatGridPreset& p,
                         std::size_t order) {
    return "preset\t" + esc(p.id) + "\t" + esc(p.name) + "\t" +
           num(p.bpm) + "\t" + std::to_string(p.beats_per_bar) +
           "\t" + std::to_string(p.offset_ms) + "\t" +
           num(p.confidence) + "\t" + esc(joinList(p.tags)) +
           "\t" + (p.locked ? "1" : "0") + "\t" +
           (p.favorite ? "1" : "0") + "\t" + esc(p.note) + "\t" +
           std::to_string(order);
}
struct RecordInfo {
    std::string kind, id, name, record;
    bool locked = false;
};
std::vector<RecordInfo> recordsOf(const beatdata::Catalog& catalog) {
    std::vector<RecordInfo> out;
    const std::vector<std::string> order =
        catalog.registry_order();
    for (std::size_t i = 0; i < order.size(); ++i) {
        const beatdata::Profile* p =
            catalog.find_profile(order[i]);
        if (p == nullptr) continue;
        out.push_back({"profile", p->id, p->title,
                       profileRecord(*p, i), p->locked});
    }
    const std::vector<std::string> presetOrder =
        catalog.preset_order();
    for (std::size_t i = 0; i < presetOrder.size(); ++i) {
        const beatdata::BeatGridPreset* p =
            catalog.find_preset(presetOrder[i]);
        if (p == nullptr) continue;
        out.push_back({"preset", p->id, p->name,
                       presetRecord(*p, i), p->locked});
    }
    return out;
}
std::string gridJson(const beatdata::BeatGrid& g) {
    std::string markers;
    for (std::size_t i = 0; i < g.beat_markers_ms.size(); ++i) {
        if (i) markers += ",";
        markers += std::to_string(g.beat_markers_ms[i]);
    }
    return "{\"id\":" + quoted(g.id) +
           ",\"bpm\":" + num(g.bpm) +
           ",\"beatsPerBar\":" + std::to_string(g.beats_per_bar) +
           ",\"offsetMs\":" + std::to_string(g.offset_ms) +
           ",\"confidence\":" + num(g.confidence) +
           ",\"markersText\":" + quoted(markers) +
           ",\"markerCount\":" +
           std::to_string(g.beat_markers_ms.size()) + "}";
}
std::string profileJson(const beatdata::Profile& p) {
    double bpmMin = 0;
    for (const beatdata::BeatGrid& g : p.grids)
        bpmMin = bpmMin == 0 ? g.bpm : std::min(bpmMin, g.bpm);
    std::string exported;
    beatdata::encode_profile(p, exported);
    std::string out = "{\"id\":" + quoted(p.id) +
        ",\"title\":" + quoted(p.title) +
        ",\"artist\":" + quoted(p.artist) +
        ",\"durationMs\":" + std::to_string(p.duration_ms) +
        ",\"locked\":" + (p.locked ? "true" : "false") +
        ",\"favorite\":" + (p.favorite ? "true" : "false") +
        ",\"notes\":" + quoted(p.notes) +
        ",\"tagsText\":" + quoted(joinList(p.tags)) +
        ",\"bpmMin\":" + num(bpmMin) +
        ",\"gridCount\":" + std::to_string(p.grids.size()) +
        ",\"export\":" + quoted(exported) + ",\"grids\":[";
    bool first = true;
    for (const beatdata::BeatGrid& g : p.grids) {
        if (!first) out += ",";
        first = false;
        out += gridJson(g);
    }
    return out + "]}";
}
std::string presetJson(const beatdata::BeatGridPreset& p) {
    return "{\"id\":" + quoted(p.id) +
           ",\"name\":" + quoted(p.name) +
           ",\"bpm\":" + num(p.bpm) +
           ",\"beatsPerBar\":" + std::to_string(p.beats_per_bar) +
           ",\"offsetMs\":" + std::to_string(p.offset_ms) +
           ",\"confidence\":" + num(p.confidence) +
           ",\"locked\":" + (p.locked ? "true" : "false") +
           ",\"favorite\":" + (p.favorite ? "true" : "false") +
           ",\"note\":" + quoted(p.note) +
           ",\"tagsText\":" + quoted(joinList(p.tags)) + "}";
}
std::string encodeSnapshot(const BeatdataProfile& profile,
                           const beatdata::Catalog& live) {
    const std::string codec = profile.catalog.export_catalog();
    const std::string liveCodec = live.export_catalog();
    std::string out = "LUMEN-BEATDATA-UI/1\nP\t" + esc(profile.id) +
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
        const beatdata::Filter& f = search.filter;
        out += "saved-search\t" + esc(name) + "\t" + esc(f.text) +
               "\t" + esc(f.tag ? *f.tag : std::string()) + "\t" +
               (f.min_duration_ms
                    ? std::to_string(*f.min_duration_ms)
                    : std::string("-1")) +
               "\t" +
               (f.max_duration_ms
                    ? std::to_string(*f.max_duration_ms)
                    : std::string("-1")) +
               "\t" + (f.min_bpm ? num(*f.min_bpm)
                                 : std::string("-1")) +
               "\t" + (f.max_bpm ? num(*f.max_bpm)
                                 : std::string("-1")) +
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

std::string ShowEngine::beatdataSnapshotEncode() const {
    return encodeSnapshot(beatdataProfile_, beatdataLive_);
}
bool ShowEngine::beatdataSnapshotDecode(
    const std::string& text, BeatdataProfile& profile,
    beatdata::Catalog& live) const {
    // Cap is on the decoded snapshot; the SHOWEXEC hex line is
    // checked at 2 MiB before decode in show_engine.cpp.
    if (text.size() > 1024 * 1024) return false;
    const std::string header = "LUMEN-BEATDATA-UI/1\n";
    if (text.rfind(header, 0) != 0) return false;
    std::size_t pos = header.size();
    auto readLine = [&](std::string& line) {
        const std::size_t eol = text.find('\n', pos);
        if (eol == std::string::npos) return false;
        line = text.substr(pos, eol - pos);
        pos = eol + 1;
        return true;
    };
    BeatdataProfile candidate;
    beatdata::Catalog liveCandidate;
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
    if (!candidate.catalog.import_catalog(codec, &error) ||
        !liveCandidate.import_catalog(liveCodec, &error))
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
                   fields.size() >= 13 && haveTeach) {
            std::string name;
            BeatdataSavedSearch search;
            std::size_t sort = 0, tagCount = 0;
            std::int64_t minMs = -1, maxMs = -1;
            double minBpm = -1, maxBpm = -1;
            std::string tag;
            if (!unesc(fields[1], name) ||
                !unesc(fields[2], search.filter.text) ||
                !unesc(fields[3], tag) ||
                !parseI64(fields[4], minMs) || minMs < -1 ||
                !parseI64(fields[5], maxMs) || maxMs < -1 ||
                !parseDouble(fields[6], minBpm) ||
                !parseDouble(fields[7], maxBpm) ||
                !parseCount(fields[8], sort) || sort > 6 ||
                !flag(fields[9], search.descending) ||
                !flag(fields[10], search.filter.favorites_only) ||
                !flag(fields[11], search.filter.locked_only) ||
                !parseCount(fields[12], tagCount) ||
                fields.size() != 13 + tagCount)
                return false;
            if (!tag.empty()) search.filter.tag = tag;
            if (minMs >= 0)
                search.filter.min_duration_ms =
                    static_cast<std::uint64_t>(minMs);
            if (maxMs >= 0)
                search.filter.max_duration_ms =
                    static_cast<std::uint64_t>(maxMs);
            if (minBpm >= 0) search.filter.min_bpm = minBpm;
            else if (minBpm != -1) return false;
            if (maxBpm >= 0) search.filter.max_bpm = maxBpm;
            else if (maxBpm != -1) return false;
            for (std::size_t i = 0; i < tagCount; ++i) {
                std::string value;
                if (!unesc(fields[13 + i], value)) return false;
                search.filter.tags_any.push_back(value);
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
        !canonicalCatalog(liveCandidate))
        return false;
    profile = std::move(candidate);
    live = std::move(liveCandidate);
    return true;
}
void ShowEngine::beatdataResetState() {
    beatdataProfile_ = BeatdataProfile{};
    beatdataLive_ = beatdata::Catalog{};
    beatdataFilter_ = beatdata::Filter{};
    beatdataSortIdx_ = 1;
    beatdataDescending_ = false;
    beatdataBatch_ = beatdata::BatchResult{};
    beatdataBatchOp_.clear();
    beatdataBatchSet_ = false;
    beatdataImportResult_ = beatdata::ImportResult{};
    beatdataImportSet_ = false;
    beatdataProposal_ = beatdata::ProfileProposal{};
    beatdataPreviewText_.clear();
    beatdataReportFormat_ = 0;
    std::string error;
    const auto report = beatdataProfile_.catalog.report(0, &error);
    beatdataReportText_ = report ? *report : std::string();
    beatdataCaptured_ = false;
    beatdataHasPreview_ = false;
    beatdataEntries_.clear();
    beatdataUndo_.clear();
    beatdataRedo_.clear();
    beatdataSessionUndo_.clear();
    beatdataSessionRedo_.clear();
}
void ShowEngine::beatdataCopyStateFrom(const ShowEngine& o) {
    beatdataProfile_ = o.beatdataProfile_;
    beatdataLive_ = o.beatdataLive_;
    beatdataFilter_ = o.beatdataFilter_;
    beatdataSortIdx_ = o.beatdataSortIdx_;
    beatdataDescending_ = o.beatdataDescending_;
    beatdataBatch_ = o.beatdataBatch_;
    beatdataBatchOp_ = o.beatdataBatchOp_;
    beatdataBatchSet_ = o.beatdataBatchSet_;
    beatdataImportResult_ = o.beatdataImportResult_;
    beatdataImportSet_ = o.beatdataImportSet_;
    beatdataProposal_ = o.beatdataProposal_;
    beatdataPreviewText_ = o.beatdataPreviewText_;
    beatdataReportText_ = o.beatdataReportText_;
    beatdataReportFormat_ = o.beatdataReportFormat_;
    beatdataCaptured_ = o.beatdataCaptured_;
    beatdataHasPreview_ = o.beatdataHasPreview_;
    beatdataEntries_ = o.beatdataEntries_;
    beatdataUndo_ = o.beatdataUndo_;
    beatdataRedo_ = o.beatdataRedo_;
    beatdataSessionUndo_ = o.beatdataSessionUndo_;
    beatdataSessionRedo_ = o.beatdataSessionRedo_;
}
void ShowEngine::beatdataRestoreState(BeatdataProfile profile,
                                      beatdata::Catalog live) {
    beatdataResetState();
    beatdataProfile_ = std::move(profile);
    beatdataLive_ = std::move(live);
    std::string error;
    const auto report = beatdataProfile_.catalog.report(0, &error);
    beatdataReportText_ = report ? *report : std::string();
}
bool ShowEngine::commitBeatdataProfile(BeatdataProfile candidate) {
    if (!canonicalProfile(candidate)) return false;
    if (encodeSnapshot(beatdataProfile_, beatdataLive_) ==
        encodeSnapshot(candidate, beatdataLive_))
        return true;  // identical no-op: preview stays valid
    beatdataUndo_.push_back(beatdataProfile_);
    if (beatdataUndo_.size() > 32)
        beatdataUndo_.erase(beatdataUndo_.begin());
    beatdataRedo_.clear();
    beatdataProfile_ = std::move(candidate);
    if (beatdataCaptured_) beatdataHasPreview_ = false;
    std::string error;
    const auto report = beatdataProfile_.catalog.report(
        beatdataReportFormat_, &error);
    if (report) beatdataReportText_ = *report;
    bump(ChangeDomain::Beatdata);
    return true;
}
void ShowEngine::clearBeatdataSession() {
    beatdataCaptured_ = false;
    beatdataHasPreview_ = false;
    beatdataEntries_.clear();
}
bool ShowEngine::beatdataSetProfile(
    const std::string& id, const std::string& title,
    const std::string& artist, std::int64_t durationMs,
    const std::vector<std::string>& tags, const std::string& notes) {
    if (durationMs < 0) return false;
    BeatdataProfile candidate = beatdataProfile_;
    beatdata::Profile profile;
    profile.id = trim(id);
    profile.title = title;
    profile.artist = artist;
    profile.duration_ms = static_cast<std::uint64_t>(durationMs);
    for (const std::string& tag : tags) {
        if (trim(tag).empty()) return false;
        profile.tags.push_back(trim(tag));
    }
    profile.notes = notes;
    if (const beatdata::Profile* existing =
            candidate.catalog.find_profile(profile.id)) {
        profile.grids = existing->grids;
        profile.locked = existing->locked;
        profile.favorite = existing->favorite;
    }
    std::string error;
    if (!candidate.catalog.upsert_profile(std::move(profile),
                                          &error))
        return false;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataRemoveProfile(const std::string& id) {
    BeatdataProfile candidate = beatdataProfile_;
    const std::string cid = trim(id);
    if (candidate.catalog.find_profile(cid) == nullptr ||
        !candidate.catalog.erase_profile(cid))
        return false;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataSetGrid(const std::string& profileId,
                                 const beatdata::BeatGrid& grid) {
    BeatdataProfile candidate = beatdataProfile_;
    const beatdata::Profile* existing =
        candidate.catalog.find_profile(trim(profileId));
    if (existing == nullptr) return false;
    beatdata::Profile next = *existing;
    beatdata::BeatGrid value = grid;
    value.id = trim(value.id);
    bool replaced = false;
    for (beatdata::BeatGrid& g : next.grids)
        if (g.id == value.id) { g = value; replaced = true; }
    if (!replaced) next.grids.push_back(std::move(value));
    std::string error;
    if (!candidate.catalog.upsert_profile(std::move(next), &error))
        return false;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataRemoveGrid(const std::string& profileId,
                                    const std::string& gridId) {
    BeatdataProfile candidate = beatdataProfile_;
    const beatdata::Profile* existing =
        candidate.catalog.find_profile(trim(profileId));
    if (existing == nullptr) return false;
    beatdata::Profile next = *existing;
    const std::string key = trim(gridId);
    const std::size_t before = next.grids.size();
    next.grids.erase(
        std::remove_if(next.grids.begin(), next.grids.end(),
                       [&](const beatdata::BeatGrid& g) {
                           return g.id == key;
                       }),
        next.grids.end());
    if (next.grids.size() == before) return false;
    std::string error;
    if (!candidate.catalog.upsert_profile(std::move(next), &error))
        return false;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataSetPreset(
    const beatdata::BeatGridPreset& value) {
    BeatdataProfile candidate = beatdataProfile_;
    beatdata::BeatGridPreset next = value;
    next.id = trim(next.id);
    std::vector<std::string> tags;
    for (const std::string& tag : next.tags) {
        if (trim(tag).empty()) return false;
        tags.push_back(trim(tag));
    }
    next.tags = std::move(tags);
    if (const beatdata::BeatGridPreset* existing =
            candidate.catalog.find_preset(next.id)) {
        next.locked = existing->locked;
        next.favorite = existing->favorite;
        next.note = existing->note;
    }
    std::string error;
    if (!candidate.catalog.upsert_preset(std::move(next), &error))
        return false;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataRemovePreset(const std::string& id) {
    BeatdataProfile candidate = beatdataProfile_;
    std::string error;
    if (!candidate.catalog.erase_preset(trim(id), &error))
        return false;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataApplyPreset(const std::string& profileId,
                                     const std::string& presetId,
                                     const std::string& gridId) {
    // Stored grid only: no audio is analysed or played.
    BeatdataProfile candidate = beatdataProfile_;
    std::string error;
    if (!candidate.catalog.apply_preset(trim(profileId),
                                        trim(presetId),
                                        trim(gridId), &error))
        return false;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataSetLocked(const std::string& id,
                                   bool value) {
    BeatdataProfile candidate = beatdataProfile_;
    std::string error;
    if (!candidate.catalog.set_locked(trim(id), value, &error))
        return false;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataSetFavorite(const std::string& id,
                                     bool value) {
    BeatdataProfile candidate = beatdataProfile_;
    std::string error;
    if (!candidate.catalog.set_favorite(trim(id), value, &error))
        return false;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataSetNote(const std::string& id,
                                 const std::string& note) {
    BeatdataProfile candidate = beatdataProfile_;
    std::string error;
    if (!candidate.catalog.set_note(trim(id), note, &error))
        return false;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataSetTags(
    const std::string& id, const std::vector<std::string>& tags) {
    BeatdataProfile candidate = beatdataProfile_;
    std::vector<std::string> values;
    for (const std::string& tag : tags) {
        if (trim(tag).empty()) return false;
        values.push_back(trim(tag));
    }
    std::string error;
    if (!candidate.catalog.set_tags(trim(id), values, &error))
        return false;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataMoveProfile(const std::string& id,
                                     int newIndex) {
    if (newIndex < 0) return false;
    BeatdataProfile candidate = beatdataProfile_;
    std::string error;
    if (!candidate.catalog.move_profile(
            trim(id), static_cast<std::size_t>(newIndex), &error))
        return false;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataRenameProfile(const std::string& id,
                                       const std::string& newId) {
    BeatdataProfile candidate = beatdataProfile_;
    std::string error;
    if (!candidate.catalog.rename_profile(trim(id), trim(newId),
                                          &error))
        return false;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataDuplicateProfile(
    const std::string& id, const std::string& newId) {
    BeatdataProfile candidate = beatdataProfile_;
    std::string error;
    if (!candidate.catalog.duplicate_profile(trim(id), trim(newId),
                                             &error))
        return false;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataSetPresetLocked(const std::string& id,
                                         bool value) {
    BeatdataProfile candidate = beatdataProfile_;
    std::string error;
    if (!candidate.catalog.set_preset_locked(trim(id), value,
                                             &error))
        return false;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataSetPresetFavorite(const std::string& id,
                                           bool value) {
    BeatdataProfile candidate = beatdataProfile_;
    std::string error;
    if (!candidate.catalog.set_preset_favorite(trim(id), value,
                                               &error))
        return false;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataSetPresetNote(const std::string& id,
                                       const std::string& note) {
    BeatdataProfile candidate = beatdataProfile_;
    std::string error;
    if (!candidate.catalog.set_preset_note(trim(id), note, &error))
        return false;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataMovePreset(const std::string& id,
                                    int newIndex) {
    if (newIndex < 0) return false;
    BeatdataProfile candidate = beatdataProfile_;
    std::string error;
    if (!candidate.catalog.move_preset(
            trim(id), static_cast<std::size_t>(newIndex), &error))
        return false;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataRenamePreset(const std::string& id,
                                      const std::string& newName) {
    BeatdataProfile candidate = beatdataProfile_;
    std::string error;
    if (!candidate.catalog.rename_preset(trim(id), newName, &error))
        return false;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataDuplicatePreset(const std::string& id,
                                         const std::string& newId) {
    BeatdataProfile candidate = beatdataProfile_;
    std::string error;
    if (!candidate.catalog.duplicate_preset(trim(id), trim(newId),
                                            &error))
        return false;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataAddPresetFromGrid(
    const std::string& presetId, const std::string& name,
    const std::string& profileId, const std::string& gridId) {
    BeatdataProfile candidate = beatdataProfile_;
    std::string error;
    if (!candidate.catalog.add_preset_from_grid(
            trim(presetId), name, trim(profileId), trim(gridId),
            &error))
        return false;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataBatch(const std::vector<std::string>& ids,
                               const std::string& op,
                               const std::string& valueText,
                               int valueInt) {
    BeatdataProfile candidate = beatdataProfile_;
    std::vector<std::string> list;
    for (const std::string& id : ids)
        if (!trim(id).empty()) list.push_back(trim(id));
    std::string error;
    const beatdata::BatchResult result =
        candidate.catalog.batch_profiles(list, trim(op), valueText,
                                         valueInt, &error);
    if (!result.valid) return false;
    beatdataBatch_ = result;
    beatdataBatchOp_ = trim(op);
    beatdataBatchSet_ = true;
    const bool ok = commitBeatdataProfile(std::move(candidate));
    if (ok) bump(ChangeDomain::Beatdata);
    return ok;
}
bool ShowEngine::beatdataReport(int format) {
    if (format < 0 || format > 2) return false;
    std::string error;
    const auto text =
        beatdataProfile_.catalog.report(format, &error);
    if (!text) return false;
    beatdataReportFormat_ = format;
    beatdataReportText_ = *text;
    bump(ChangeDomain::Beatdata);
    return true;
}
bool ShowEngine::beatdataImportProfile(const std::string& encoded) {
    if (encoded.size() > 512 * 1024) return false;
    BeatdataProfile candidate = beatdataProfile_;
    std::string error;
    if (!candidate.catalog.import_profile(encoded, &error))
        return false;
    beatdataImportResult_ = beatdata::ImportResult{};
    beatdataImportResult_.valid = true;
    beatdataImportSet_ = true;
    const bool ok = commitBeatdataProfile(std::move(candidate));
    if (ok) bump(ChangeDomain::Beatdata);
    return ok;
}
bool ShowEngine::beatdataImportData(const std::string& encoded) {
    if (encoded.size() > 512 * 1024) return false;
    BeatdataProfile candidate = beatdataProfile_;
    std::string error;
    if (!candidate.catalog.import_catalog(encoded, &error))
        return false;
    beatdataImportResult_ = beatdata::ImportResult{};
    beatdataImportResult_.valid = true;
    beatdataImportSet_ = true;
    const bool ok = commitBeatdataProfile(std::move(candidate));
    if (ok) bump(ChangeDomain::Beatdata);
    return ok;
}
bool ShowEngine::beatdataImportPolicy(const std::string& encoded,
                                      int policy) {
    if (encoded.size() > 512 * 1024 || policy < 0 || policy > 3)
        return false;
    BeatdataProfile candidate = beatdataProfile_;
    beatdata::ImportResult result;
    std::string error;
    if (!candidate.catalog.import_policy(
            encoded, static_cast<beatdata::ImportPolicy>(policy),
            &result, &error))
        return false;
    beatdataImportResult_ = result;
    beatdataImportSet_ = true;
    const bool ok = commitBeatdataProfile(std::move(candidate));
    if (ok) bump(ChangeDomain::Beatdata);
    return ok;
}
std::string ShowEngine::beatdataExportData() const {
    return beatdataProfile_.catalog.export_catalog();
}
bool ShowEngine::beatdataSetProfileName(const std::string& name) {
    BeatdataProfile candidate = beatdataProfile_;
    candidate.name = name;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataRequestOutput(bool enabled) {
    // Interlock: no audio device/playback exists to enable.
    return !enabled;
}
bool ShowEngine::beatdataSearch(
    const std::string& text, const std::string& tag,
    std::int64_t minMs, std::int64_t maxMs, double minBpm,
    double maxBpm, int sortIdx, bool descending,
    const std::vector<std::string>& tagsAny, bool favoritesOnly,
    bool lockedOnly) {
    if (sortIdx < 0 || sortIdx > 6 || minMs < -1 || maxMs < -1 ||
        !std::isfinite(minBpm) || !std::isfinite(maxBpm) ||
        (minBpm < 0 && minBpm != -1) ||
        (maxBpm < 0 && maxBpm != -1))
        return false;
    BeatdataSavedSearch search;
    search.filter.text = text;
    if (!trim(tag).empty()) search.filter.tag = trim(tag);
    if (minMs >= 0)
        search.filter.min_duration_ms =
            static_cast<std::uint64_t>(minMs);
    if (maxMs >= 0)
        search.filter.max_duration_ms =
            static_cast<std::uint64_t>(maxMs);
    if (minBpm >= 0) search.filter.min_bpm = minBpm;
    if (maxBpm >= 0) search.filter.max_bpm = maxBpm;
    for (const std::string& value : tagsAny)
        if (!trim(value).empty())
            search.filter.tags_any.push_back(trim(value));
    search.filter.favorites_only = favoritesOnly;
    search.filter.locked_only = lockedOnly;
    search.sortIdx = sortIdx;
    search.descending = descending;
    if (!canonicalFilter(search)) return false;
    beatdataFilter_ = search.filter;
    beatdataSortIdx_ = search.sortIdx;
    beatdataDescending_ = search.descending;
    bump(ChangeDomain::Beatdata);
    return true;
}
bool ShowEngine::beatdataSaveSearch(const std::string& name) {
    BeatdataProfile candidate = beatdataProfile_;
    BeatdataSavedSearch search;
    search.filter = beatdataFilter_;
    search.sortIdx = beatdataSortIdx_;
    search.descending = beatdataDescending_;
    candidate.savedSearches[trim(name)] = search;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataApplySavedSearch(const std::string& name) {
    const auto it =
        beatdataProfile_.savedSearches.find(trim(name));
    if (it == beatdataProfile_.savedSearches.end()) return false;
    beatdataFilter_ = it->second.filter;
    beatdataSortIdx_ = it->second.sortIdx;
    beatdataDescending_ = it->second.descending;
    bump(ChangeDomain::Beatdata);
    return true;
}
bool ShowEngine::beatdataDeleteSavedSearch(
    const std::string& name) {
    BeatdataProfile candidate = beatdataProfile_;
    if (!candidate.savedSearches.erase(trim(name))) return false;
    return commitBeatdataProfile(std::move(candidate));
}
bool ShowEngine::beatdataPropose(
    const std::string& purpose,
    const std::vector<std::string>& tags, bool favorite) {
    beatdata::ProfileRequest request;
    request.purpose = purpose;
    for (const std::string& tag : tags)
        if (!trim(tag).empty()) request.tags.push_back(trim(tag));
    request.favorite = favorite;
    beatdataProposal_ = beatdata::propose_profile(
        beatdataProfile_.catalog, request, beatdataProfile_.teach);
    beatdataPreviewText_ =
        beatdataProposal_.valid
            ? beatdata::preview_profile(beatdataProfile_.catalog,
                                        beatdataProposal_.profile)
            : std::string();
    bump(ChangeDomain::Beatdata);
    return beatdataProposal_.valid;
}
bool ShowEngine::beatdataPreviewProposal(
    const std::string& profileId) {
    if (!beatdataProposal_.valid) return false;
    beatdata::Profile candidate = beatdataProposal_.profile;
    if (!trim(profileId).empty()) candidate.id = trim(profileId);
    beatdataPreviewText_ = beatdata::preview_profile(
        beatdataProfile_.catalog, candidate);
    bump(ChangeDomain::Beatdata);
    return true;
}
bool ShowEngine::beatdataApplyProposal(
    const std::string& profileId) {
    if (!beatdataProposal_.valid) return false;
    beatdata::Profile profile = beatdataProposal_.profile;
    if (!trim(profileId).empty()) profile.id = trim(profileId);
    profile.locked = false;
    BeatdataProfile next = beatdataProfile_;
    std::string error;
    // Validated profile-domain intent only: no audio analysed/
    // played, live catalog untouched.
    if (next.catalog.find_profile(profile.id) != nullptr ||
        !next.catalog.upsert_profile(std::move(profile), &error))
        return false;
    if (!commitBeatdataProfile(std::move(next))) return false;
    beatdataProposal_.valid = false;
    beatdataPreviewText_.clear();
    bump(ChangeDomain::Beatdata);
    return true;
}
bool ShowEngine::beatdataTeachFeedback(int mode) {
    if (mode < 0 || mode > 2) return false;
    BeatdataProfile candidate = beatdataProfile_;
    if (mode == 0) ++candidate.teach.accepted;
    else if (mode == 2) ++candidate.teach.edited;
    else {
        ++candidate.teach.rejected;
        if (beatdataProposal_.valid) {
            const std::string sig = beatdata::profile_signature(
                beatdataProposal_.profile);
            if (std::find(candidate.teach.rejected_signatures.begin(),
                          candidate.teach.rejected_signatures.end(),
                          sig) ==
                candidate.teach.rejected_signatures.end())
                candidate.teach.rejected_signatures.push_back(sig);
        }
    }
    if (!commitBeatdataProfile(std::move(candidate))) return false;
    if (mode == 1) beatdataProposal_.valid = false;
    bump(ChangeDomain::Beatdata);
    return true;
}
std::vector<BeatdataEntry> ShowEngine::buildBeatdataEntries() const {
    std::vector<BeatdataEntry> out;
    std::map<std::string, RecordInfo> liveByKey;
    for (const RecordInfo& r : recordsOf(beatdataLive_))
        liveByKey.emplace(r.kind + ":" + r.id, r);
    std::set<std::string> seen;
    for (const RecordInfo& r :
         recordsOf(beatdataProfile_.catalog)) {
        BeatdataEntry entry;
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
    for (const RecordInfo& r : recordsOf(beatdataLive_)) {
        if (seen.count(r.kind + ":" + r.id)) continue;
        BeatdataEntry entry;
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
BeatdataEntry ShowEngine::beatdataEntryComputed(
    const BeatdataEntry& stored) const {
    BeatdataEntry entry = stored;
    std::optional<std::string> currentProfile, currentLive;
    for (const RecordInfo& r :
         recordsOf(beatdataProfile_.catalog))
        if (r.kind == entry.kind && r.id == entry.recordId)
            currentProfile = r.record;
    for (const RecordInfo& r : recordsOf(beatdataLive_))
        if (r.kind == entry.kind && r.id == entry.recordId)
            currentLive = r.record;
    entry.stale = beatdataHasPreview_ &&
                  (currentProfile != entry.profileRecord ||
                   currentLive != entry.liveRecord);
    entry.changed = beatdataHasPreview_ && entry.role != "already";
    return entry;
}
void ShowEngine::pushBeatdataSessionUndo() {
    BeatdataSnapshot snap;
    snap.captured = beatdataCaptured_;
    snap.hasPreview = beatdataHasPreview_;
    snap.entries = beatdataEntries_;
    snap.liveRestore = beatdataLive_;
    snap.liveGuard = beatdataLive_;
    snap.guardLive = false;
    beatdataSessionUndo_.push_back(std::move(snap));
    if (beatdataSessionUndo_.size() > 32)
        beatdataSessionUndo_.erase(beatdataSessionUndo_.begin());
    beatdataSessionRedo_.clear();
}
void ShowEngine::restoreBeatdataSnapshot(
    const BeatdataSnapshot& snap) {
    beatdataCaptured_ = snap.captured;
    beatdataHasPreview_ = snap.hasPreview;
    beatdataEntries_ = snap.entries;
    beatdataLive_ = snap.liveRestore;
    bump(ChangeDomain::Beatdata);
}
bool ShowEngine::beatdataCapture() {
    pushBeatdataSessionUndo();
    beatdataEntries_ = buildBeatdataEntries();
    beatdataCaptured_ = true;
    beatdataHasPreview_ = true;
    bump(ChangeDomain::Beatdata);
    return true;
}
bool ShowEngine::beatdataPreview() {
    if (!beatdataCaptured_) return false;
    pushBeatdataSessionUndo();
    beatdataEntries_ = buildBeatdataEntries();
    beatdataHasPreview_ = true;
    bump(ChangeDomain::Beatdata);
    return true;
}
bool ShowEngine::beatdataClearPreview() {
    if (!beatdataCaptured_ || !beatdataHasPreview_) return false;
    pushBeatdataSessionUndo();
    beatdataHasPreview_ = false;
    bump(ChangeDomain::Beatdata);
    return true;
}
bool ShowEngine::beatdataApply() {
    if (!beatdataCaptured_ || !beatdataHasPreview_) return false;
    const BeatdataState st = beatdataState();
    if (!st.canApply) return false;
    pushBeatdataSessionUndo();
    // Atomic catalog copy only: live layer becomes the profile
    // Catalog. Programmer, cue/playback, output and any audio
    // state are never touched (none exists).
    beatdataLive_ = beatdataProfile_.catalog;
    beatdataEntries_ = buildBeatdataEntries();
    beatdataHasPreview_ = true;
    if (!beatdataSessionUndo_.empty()) {
        beatdataSessionUndo_.back().liveGuard = beatdataLive_;
        beatdataSessionUndo_.back().guardLive = true;
    }
    bump(ChangeDomain::Beatdata);
    return true;
}
bool ShowEngine::beatdataDiscard() {
    if (!beatdataCaptured_) return false;
    pushBeatdataSessionUndo();
    clearBeatdataSession();
    bump(ChangeDomain::Beatdata);
    return true;
}
bool ShowEngine::beatdataSessionUndo() {
    if (beatdataSessionUndo_.empty()) return false;
    const BeatdataSnapshot snap = beatdataSessionUndo_.back();
    if (snap.guardLive &&
        beatdataLive_.export_catalog() !=
            snap.liveGuard.export_catalog())
        return false;
    BeatdataSnapshot redo;
    redo.captured = beatdataCaptured_;
    redo.hasPreview = beatdataHasPreview_;
    redo.entries = beatdataEntries_;
    redo.liveRestore = beatdataLive_;
    redo.liveGuard = snap.liveRestore;
    redo.guardLive = snap.guardLive;
    beatdataSessionUndo_.pop_back();
    beatdataSessionRedo_.push_back(std::move(redo));
    if (beatdataSessionRedo_.size() > 32)
        beatdataSessionRedo_.erase(beatdataSessionRedo_.begin());
    restoreBeatdataSnapshot(snap);
    return true;
}
bool ShowEngine::beatdataSessionRedo() {
    if (beatdataSessionRedo_.empty()) return false;
    const BeatdataSnapshot snap = beatdataSessionRedo_.back();
    if (snap.guardLive &&
        beatdataLive_.export_catalog() !=
            snap.liveGuard.export_catalog())
        return false;
    BeatdataSnapshot undo;
    undo.captured = beatdataCaptured_;
    undo.hasPreview = beatdataHasPreview_;
    undo.entries = beatdataEntries_;
    undo.liveRestore = beatdataLive_;
    undo.liveGuard = snap.liveRestore;
    undo.guardLive = snap.guardLive;
    beatdataSessionRedo_.pop_back();
    beatdataSessionUndo_.push_back(std::move(undo));
    if (beatdataSessionUndo_.size() > 32)
        beatdataSessionUndo_.erase(beatdataSessionUndo_.begin());
    restoreBeatdataSnapshot(snap);
    return true;
}
bool ShowEngine::beatdataUndo() {
    if (beatdataUndo_.empty()) return false;
    beatdataRedo_.push_back(beatdataProfile_);
    beatdataProfile_ = beatdataUndo_.back();
    beatdataUndo_.pop_back();
    if (beatdataCaptured_) beatdataHasPreview_ = false;
    std::string error;
    const auto report = beatdataProfile_.catalog.report(
        beatdataReportFormat_, &error);
    if (report) beatdataReportText_ = *report;
    bump(ChangeDomain::Beatdata);
    return true;
}
bool ShowEngine::beatdataRedo() {
    if (beatdataRedo_.empty()) return false;
    beatdataUndo_.push_back(beatdataProfile_);
    beatdataProfile_ = beatdataRedo_.back();
    beatdataRedo_.pop_back();
    if (beatdataCaptured_) beatdataHasPreview_ = false;
    std::string error;
    const auto report = beatdataProfile_.catalog.report(
        beatdataReportFormat_, &error);
    if (report) beatdataReportText_ = *report;
    bump(ChangeDomain::Beatdata);
    return true;
}
BeatdataState ShowEngine::beatdataState() const {
    BeatdataState st;
    st.captured = beatdataCaptured_;
    st.hasPreview = beatdataCaptured_ && beatdataHasPreview_;
    st.profile = beatdataProfile_;
    st.live = beatdataLive_;
    st.canUndo = !beatdataUndo_.empty();
    st.canRedo = !beatdataRedo_.empty();
    st.canSessionUndo = !beatdataSessionUndo_.empty();
    st.canSessionRedo = !beatdataSessionRedo_.empty();
    st.batch = beatdataBatch_;
    st.batchOp = beatdataBatchSet_ ? beatdataBatchOp_ : "";
    st.importResult = beatdataImportResult_;
    st.proposal = beatdataProposal_;
    st.previewText = beatdataPreviewText_;
    st.reportText = beatdataReportText_;
    st.reportFormat = beatdataReportFormat_;
    if (!beatdataCaptured_) return st;
    std::set<std::string> capturedKeys;
    for (const BeatdataEntry& stored : beatdataEntries_) {
        BeatdataEntry entry = beatdataEntryComputed(stored);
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
             recordsOf(beatdataProfile_.catalog))
            if (!capturedKeys.count(r.kind + ":" + r.id))
                ++st.staleCount;
        for (const RecordInfo& r : recordsOf(beatdataLive_))
            if (!capturedKeys.count(r.kind + ":" + r.id))
                ++st.staleCount;
    }
    st.canApply = st.hasPreview && st.staleCount == 0 &&
                  st.lockedCount == 0 && st.changedCount > 0;
    return st;
}
std::string ShowEngine::beatdataStateJson() const {
    const BeatdataState st = beatdataState();
    const beatdata::Catalog& catalog = st.profile.catalog;
    const beatdata::BeatStats stats = catalog.stats();
    const auto shown = catalog.search(
        beatdataFilter_,
        static_cast<beatdata::SortBy>(beatdataSortIdx_),
        beatdataDescending_);
    const std::string snapshot = beatdataSnapshotEncode();
    BeatdataProfile restored;
    beatdata::Catalog restoredLive;
    const bool codecOk =
        beatdataSnapshotDecode(snapshot, restored, restoredLive) &&
        encodeSnapshot(restored, restoredLive) == snapshot;
    const std::string stateExport = catalog.export_catalog();
    std::string out = "{\"txOff\":true,\"engineOwned\":true";
    out += ",\"physicalOutputEnabled\":false,\"priority\":40";
    out += ",\"catalogOrder\":40";
    out += ",\"layer\":\"beat-library-inert\"";
    out += ",\"rendered\":false,\"programmerContribution\":false";
    out += ",\"noAudioDevice\":true,\"audioDeviceRead\":false";
    out += ",\"audioFileRead\":false,\"analysisRun\":false";
    out += ",\"playbackPresent\":false";
    out += ",\"currentTrackPresent\":false";
    out += ",\"beatPhasePresent\":false,\"outputBlocked\":true";
    out += ",\"profileCount\":" +
           std::to_string(catalog.profile_count());
    out += ",\"presetCount\":" +
           std::to_string(catalog.presets().size());
    out += ",\"gridCount\":" + std::to_string(stats.grids);
    out += ",\"shownProfiles\":" + std::to_string(shown.size());
    out += ",\"liveCount\":" +
           std::to_string(st.live.profile_count() +
                          st.live.presets().size());
    out += ",\"liveProfileCount\":" +
           std::to_string(st.live.profile_count());
    out += ",\"livePresetCount\":" +
           std::to_string(st.live.presets().size());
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
        catalog.registry_order();
    for (std::size_t i = 0; i < order.size(); ++i)
        out += (i ? "," : "") + quoted(order[i]);
    out += "],\"presetOrder\":[";
    const std::vector<std::string> presetOrder =
        catalog.preset_order();
    for (std::size_t i = 0; i < presetOrder.size(); ++i)
        out += (i ? "," : "") + quoted(presetOrder[i]);
    out += "],\"liveRegistryOrder\":[";
    const std::vector<std::string> liveOrder =
        st.live.registry_order();
    for (std::size_t i = 0; i < liveOrder.size(); ++i)
        out += (i ? "," : "") + quoted(liveOrder[i]);
    out += "],\"livePresetOrder\":[";
    const std::vector<std::string> livePresetOrder =
        st.live.preset_order();
    for (std::size_t i = 0; i < livePresetOrder.size(); ++i)
        out += (i ? "," : "") + quoted(livePresetOrder[i]);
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
           std::string(beatdataBatchSet_ ? "true" : "false") +
           ",\"op\":" + quoted(st.batchOp) +
           ",\"changed\":" + std::to_string(st.batch.changed) +
           ",\"locked\":" + std::to_string(st.batch.locked) +
           ",\"missing\":" + std::to_string(st.batch.missing) +
           ",\"skipped\":" + std::to_string(st.batch.skipped) + "}";
    out += ",\"importResult\":{\"valid\":" +
           std::string(beatdataImportSet_ ? "true" : "false") +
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
    out += ",\"savedSearches\":[";
    first = true;
    for (const auto& entry : st.profile.savedSearches) {
        out += (first ? "" : ",") + quoted(entry.first);
        first = false;
    }
    out += "],\"proposal\":{\"valid\":" +
           std::string(st.proposal.valid ? "true" : "false");
    if (st.proposal.valid) {
        const beatdata::Profile& pp = st.proposal.profile;
        const beatdata::BeatGrid* pg =
            pp.grids.empty() ? nullptr : &pp.grids.front();
        out += ",\"score\":" + std::to_string(st.proposal.score);
        out += ",\"rationale\":" + quoted(st.proposal.rationale);
        out += ",\"explain\":" + quoted(st.proposal.explain);
        out += ",\"preview\":" + quoted(st.previewText);
        out += ",\"profile\":{\"id\":" + quoted(pp.id) +
               ",\"title\":" + quoted(pp.title) +
               ",\"artist\":" + quoted(pp.artist) +
               ",\"durationMs\":" + std::to_string(pp.duration_ms) +
               ",\"bpm\":" + num(pg ? pg->bpm : 0) +
               ",\"beatsPerBar\":" +
               std::to_string(pg ? pg->beats_per_bar : 0) +
               ",\"confidence\":" + num(pg ? pg->confidence : 0) +
               ",\"favorite\":" + (pp.favorite ? "true" : "false") +
               ",\"tagsText\":" + quoted(joinList(pp.tags)) +
               ",\"notes\":" + quoted(pp.notes) + "}";
    }
    out += "},\"presets\":[";
    first = true;
    for (const std::string& id : presetOrder) {
        const beatdata::BeatGridPreset* p =
            catalog.find_preset(id);
        if (p == nullptr) continue;
        if (!first) out += ",";
        first = false;
        out += presetJson(*p);
    }
    out += "],\"profiles\":[";
    first = true;
    for (const beatdata::Profile& p : shown) {
        if (!first) out += ",";
        first = false;
        out += profileJson(p);
    }
    out += "],\"liveProfiles\":[";
    first = true;
    for (const std::string& id : liveOrder) {
        const beatdata::Profile* p = st.live.find_profile(id);
        if (p == nullptr) continue;
        if (!first) out += ",";
        first = false;
        out += profileJson(*p);
    }
    out += "],\"livePresets\":[";
    first = true;
    for (const std::string& id : livePresetOrder) {
        const beatdata::BeatGridPreset* p =
            st.live.find_preset(id);
        if (p == nullptr) continue;
        if (!first) out += ",";
        first = false;
        out += presetJson(*p);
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
    for (const BeatdataEntry& entry : st.entries) {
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

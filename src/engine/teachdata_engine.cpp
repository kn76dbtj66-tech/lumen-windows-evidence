// Teachdata adoption in ShowEngine (profile CP393).
// Declared inert teach-library layer: profile examples are copied
// by identity into the live layer only through the explicit
// session below. Palette/energy/intensity/movement are example
// data with no fixture/attribute mapping in the core, so nothing
// is rendered or mapped to programmer values, no Director
// inference runs and no teach intent is executed (the AI apply
// hook records usage only, core semantics). External dataset
// sources do not exist; builtin provenance cannot be forged.
// TX OFF.
#include "lumen/engine/show_engine.hpp"

#include <algorithm>
#include <cmath>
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
// Builtin provenance guard (CP393 core C API semantics): every
// builtin must be an exact synthetic factory template, or the
// core rename-policy "-N" variant of one with every other field
// identical. Altered content claiming builtin status is refused.
bool builtinGuard(const std::vector<teachdata::Example>& examples) {
    const std::vector<teachdata::Example> factory =
        teachdata::builtinTemplates();
    for (const teachdata::Example& e : examples) {
        if (!e.builtin) continue;
        const bool exact = std::any_of(
            factory.begin(), factory.end(),
            [&](const teachdata::Example& t) {
                if (t == e) return true;
                teachdata::Example renamed = t;
                renamed.id = e.id;
                if (!(renamed == e)) return false;
                if (e.id.rfind(t.id + "-", 0) != 0) return false;
                const std::string suffix = e.id.substr(t.id.size() + 1);
                return !suffix.empty() &&
                       suffix.find_first_not_of("0123456789") ==
                           std::string::npos;
            });
        if (!exact) return false;
    }
    return true;
}
bool canonicalExample(teachdata::Example& e) {
    e.id = trim(e.id);
    e.name = trim(e.name);
    e.session = trim(e.session);
    e.description = trim(e.description);
    e.feedbackNote = trim(e.feedbackNote);
    for (std::string& tag : e.styleTags) tag = trim(tag);
    for (std::string& color : e.palette) color = trim(color);
    if (!std::isfinite(e.energy) || !std::isfinite(e.intensity) ||
        !std::isfinite(e.movement) || !std::isfinite(e.confidence))
        return false;
    return teachdata::validExample(e) && builtinGuard({e});
}
bool canonicalFilter(teachdata::Filter& f) {
    f.query = trim(f.query);
    f.tag = trim(f.tag);
    f.session = trim(f.session);
    if (!validText(f.query, 128, true) ||
        !validText(f.tag, 32, true) ||
        !validText(f.session, 48, true) || f.minRating < 0 ||
        f.minRating > 5 || !std::isfinite(f.minEnergy) ||
        !std::isfinite(f.maxEnergy) || f.minEnergy < 0.0 ||
        f.maxEnergy > 1.0 || f.minEnergy > f.maxEnergy)
        return false;
    const int sort = static_cast<int>(f.sort);
    if (sort < 0 || sort > 6) return false;
    if (f.situation) {
        const int v = static_cast<int>(*f.situation);
        if (v < 0 || v > 9) return false;
    }
    if (f.feedback) {
        const int v = static_cast<int>(*f.feedback);
        if (v < 0 || v > 3) return false;
    }
    // Declared milli quantization, like example values, so the
    // persisted saved search round-trips exactly.
    f.minEnergy = std::round(f.minEnergy * 1000.0) / 1000.0;
    f.maxEnergy = std::round(f.maxEnergy * 1000.0) / 1000.0;
    return f.minEnergy <= f.maxEnergy;
}
bool canonicalProfile(TeachdataProfile& profile) {
    profile.id = trim(profile.id);
    profile.name = trim(profile.name);
    if (!validText(profile.id, 64) ||
        !validText(profile.name, 128) ||
        profile.registry.size() > 256 ||
        profile.savedSearches.size() > 64 ||
        profile.teach.accepted < 0 ||
        profile.teach.accepted > 1000000000 ||
        profile.teach.rejected < 0 ||
        profile.teach.rejected > 1000000000 ||
        profile.teach.edited < 0 ||
        profile.teach.edited > 1000000000)
        return false;
    teachdata::Registry registry;
    std::size_t templates = 0;
    for (teachdata::Example e : profile.registry.examples()) {
        if (!canonicalExample(e) || !registry.add(std::move(e)))
            return false;
        if (registry.examples().back().isTemplate) ++templates;
    }
    if (templates > 128) return false;
    profile.registry = std::move(registry);
    std::map<std::string, teachdata::Filter> searches;
    for (const auto& entry : profile.savedSearches) {
        const std::string name = trim(entry.first);
        teachdata::Filter f = entry.second;
        if (!validText(name, 64) || !canonicalFilter(f) ||
            !searches.emplace(name, f).second)
            return false;
    }
    profile.savedSearches = std::move(searches);
    return true;
}
bool canonicalLive(std::vector<teachdata::Example>& live) {
    if (live.size() > 256) return false;
    std::set<std::string> ids;
    std::size_t templates = 0;
    for (teachdata::Example& e : live) {
        if (!canonicalExample(e) || !ids.insert(e.id).second)
            return false;
        if (e.isTemplate) ++templates;
    }
    return templates <= 128;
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
std::string num(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.3f", v);
    return buf;
}
std::string joinList(const std::vector<std::string>& items) {
    std::string out;
    for (const std::string& item : items) {
        if (!out.empty()) out += ",";
        out += item;
    }
    return out;
}
std::string exampleJson(const teachdata::Example& e,
                        std::size_t registryIndex,
                        const std::string& announce) {
    std::string s = "{\"id\":" + quoted(e.id) +
        ",\"name\":" + quoted(e.name) +
        ",\"session\":" + quoted(e.session) +
        ",\"description\":" + quoted(e.description) +
        ",\"situation\":" +
        quoted(teachdata::situationName(e.situation)) +
        ",\"tagsText\":" + quoted(joinList(e.styleTags)) +
        ",\"tags\":[";
    for (std::size_t i = 0; i < e.styleTags.size(); ++i)
        s += (i ? "," : "") + quoted(e.styleTags[i]);
    s += "],\"paletteText\":" + quoted(joinList(e.palette)) +
         ",\"palette\":[";
    for (std::size_t i = 0; i < e.palette.size(); ++i)
        s += (i ? "," : "") + quoted(e.palette[i]);
    s += "],\"energy\":" + num(e.energy) +
         ",\"intensity\":" + num(e.intensity) +
         ",\"movement\":" + num(e.movement) +
         ",\"confidence\":" + num(e.confidence) +
         ",\"tempoBpm\":" + std::to_string(e.tempoBpm) +
         ",\"rating\":" + std::to_string(e.rating) +
         ",\"feedback\":" +
         quoted(teachdata::feedbackName(e.feedback)) +
         ",\"feedbackNote\":" + quoted(e.feedbackNote) +
         ",\"source\":" + quoted(teachdata::sourceName(e.source)) +
         ",\"favorite\":" + (e.favorite ? "true" : "false") +
         ",\"locked\":" + (e.locked ? "true" : "false") +
         ",\"isTemplate\":" + (e.isTemplate ? "true" : "false") +
         ",\"builtin\":" + (e.builtin ? "true" : "false") +
         ",\"updatedDay\":" + std::to_string(e.updatedDay) +
         ",\"usageCount\":" + std::to_string(e.usageCount) +
         ",\"registryIndex\":" + std::to_string(registryIndex) +
         ",\"announce\":" + quoted(announce) + "}";
    return s;
}
std::string encodeExamples(
    const std::vector<teachdata::Example>& examples) {
    teachdata::Registry registry;
    for (const teachdata::Example& e : examples)
        if (!registry.add(e)) return {};
    return registry.encode();
}
std::string encodeSnapshot(
    const TeachdataProfile& profile,
    const std::vector<teachdata::Example>& live) {
    const std::string codec = profile.registry.encode();
    const std::string liveCodec = encodeExamples(live);
    if (liveCodec.empty() && !live.empty()) return {};
    std::string out = "LUMEN-TEACHDATA-UI/1\nP\t" + esc(profile.id) +
                      "\t" + esc(profile.name) + "\n";
    out += "profile " + std::to_string(codec.size()) + "\n" + codec;
    out += "live " + std::to_string(liveCodec.size()) + "\n" +
           liveCodec;
    out += "teach\t" + std::to_string(profile.teach.accepted) +
           "\t" + std::to_string(profile.teach.rejected) + "\t" +
           std::to_string(profile.teach.edited) + "\n";
    for (const auto& [name, f] : profile.savedSearches) {
        out += "saved-search\t" + esc(name) + "\t" + esc(f.query) +
               "\t" + esc(f.tag) + "\t" + esc(f.session) + "\t" +
               std::to_string(f.situation
                                  ? static_cast<int>(*f.situation)
                                  : -1) +
               "\t" +
               std::to_string(f.feedback
                                  ? static_cast<int>(*f.feedback)
                                  : -1) +
               "\t" + (f.favoritesOnly ? "1" : "0") + "\t" +
               (f.templatesOnly ? "1" : "0") + "\t" +
               (f.builtinOnly ? "1" : "0") + "\t" +
               std::to_string(f.minRating) + "\t" +
               std::to_string(static_cast<long long>(
                   std::llround(f.minEnergy * 1000.0))) +
               "\t" +
               std::to_string(static_cast<long long>(
                   std::llround(f.maxEnergy * 1000.0))) +
               "\t" + std::to_string(static_cast<int>(f.sort)) +
               "\t" + (f.ascending ? "1" : "0") + "\n";
    }
    out += "end\n";
    return out;
}
}  // namespace

std::string ShowEngine::teachdataSnapshotEncode() const {
    return encodeSnapshot(teachdataProfile_, teachdataLive_);
}
bool ShowEngine::teachdataSnapshotDecode(
    const std::string& text, TeachdataProfile& profile,
    std::vector<teachdata::Example>& live) const {
    if (text.size() > 1024 * 1024) return false;
    const std::string header = "LUMEN-TEACHDATA-UI/1\n";
    if (text.rfind(header, 0) != 0) return false;
    std::size_t pos = header.size();
    auto readLine = [&](std::string& line) {
        const std::size_t eol = text.find('\n', pos);
        if (eol == std::string::npos) return false;
        line = text.substr(pos, eol - pos);
        pos = eol + 1;
        return true;
    };
    TeachdataProfile candidate;
    std::vector<teachdata::Example> liveCandidate;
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
    teachdata::Registry liveRegistry;
    if (!candidate.registry.decode(codec) ||
        !liveRegistry.decode(liveCodec))
        return false;
    liveCandidate = liveRegistry.examples();
    bool haveTeach = false, haveEnd = false;
    while (pos < text.size()) {
        if (!readLine(line)) return false;
        if (line == "end") {
            haveEnd = pos == text.size();
            break;
        }
        const auto fields = split(line, '\t');
        if (fields.empty()) return false;
        if (fields[0] == "teach" && fields.size() == 4 &&
            !haveTeach) {
            haveTeach = true;
            std::size_t a = 0, r = 0, e = 0;
            if (!parseCount(fields[1], a) ||
                !parseCount(fields[2], r) ||
                !parseCount(fields[3], e) || a > 1000000000u ||
                r > 1000000000u || e > 1000000000u)
                return false;
            candidate.teach.accepted = static_cast<int>(a);
            candidate.teach.rejected = static_cast<int>(r);
            candidate.teach.edited = static_cast<int>(e);
        } else if (fields[0] == "saved-search" &&
                   fields.size() == 15 && haveTeach) {
            std::string name;
            teachdata::Filter f;
            std::size_t sit = 0, fb = 0, rating = 0, minE = 0,
                        maxE = 0, sort = 0;
            auto flag = [](const std::string& v, bool& dst) {
                if (v == "0") { dst = false; return true; }
                if (v == "1") { dst = true; return true; }
                return false;
            };
            const bool sitAny = fields[5] == "-1";
            const bool fbAny = fields[6] == "-1";
            if (!unesc(fields[1], name) ||
                !unesc(fields[2], f.query) ||
                !unesc(fields[3], f.tag) ||
                !unesc(fields[4], f.session) ||
                (!sitAny &&
                 (!parseCount(fields[5], sit) || sit > 9)) ||
                (!fbAny &&
                 (!parseCount(fields[6], fb) || fb > 3)) ||
                !flag(fields[7], f.favoritesOnly) ||
                !flag(fields[8], f.templatesOnly) ||
                !flag(fields[9], f.builtinOnly) ||
                !parseCount(fields[10], rating) || rating > 5 ||
                !parseCount(fields[11], minE) || minE > 1000 ||
                !parseCount(fields[12], maxE) || maxE > 1000 ||
                !parseCount(fields[13], sort) || sort > 6 ||
                !flag(fields[14], f.ascending))
                return false;
            if (!sitAny)
                f.situation =
                    static_cast<teachdata::Situation>(sit);
            if (!fbAny)
                f.feedback = static_cast<teachdata::Feedback>(fb);
            f.minRating = static_cast<int>(rating);
            f.minEnergy = static_cast<double>(minE) / 1000.0;
            f.maxEnergy = static_cast<double>(maxE) / 1000.0;
            f.sort = static_cast<teachdata::SortKey>(sort);
            if (!candidate.savedSearches.emplace(name, f).second)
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
void ShowEngine::refreshTeachdataPreview() {
    if (!teachdataPreviewSet_) return;
    teachdataIntent_ =
        teachdataPreviewBySituation_
            ? teachdataProfile_.registry.proposeForSituation(
                  teachdataPreviewSituation_,
                  teachdataPreviewMinRating_)
            : teachdataProfile_.registry.proposeApply(
                  teachdataPreviewId_);
}
void ShowEngine::teachdataResetState() {
    teachdataProfile_ = TeachdataProfile{};
    teachdataLive_.clear();
    teachdataFilter_ = teachdata::Filter{};
    teachdataBatch_ = teachdata::BatchResult{};
    teachdataBatchOp_.clear();
    teachdataBatchSet_ = false;
    teachdataImportResult_ = teachdata::ImportResult{};
    teachdataImportSet_ = false;
    teachdataIntent_ = teachdata::Intent{};
    teachdataPreviewSet_ = false;
    teachdataPreviewBySituation_ = false;
    teachdataPreviewId_.clear();
    teachdataPreviewSituation_ = teachdata::Situation::Chorus;
    teachdataPreviewMinRating_ = 0;
    teachdataReportFormat_ = 0;
    teachdataReportText_ = teachdataProfile_.registry.report(
        teachdata::ReportFormat::Text, teachdataFilter_);
    teachdataCaptured_ = false;
    teachdataHasPreview_ = false;
    teachdataEntries_.clear();
    teachdataUndo_.clear();
    teachdataRedo_.clear();
    teachdataSessionUndo_.clear();
    teachdataSessionRedo_.clear();
}
void ShowEngine::teachdataCopyStateFrom(const ShowEngine& o) {
    teachdataProfile_ = o.teachdataProfile_;
    teachdataLive_ = o.teachdataLive_;
    teachdataFilter_ = o.teachdataFilter_;
    teachdataBatch_ = o.teachdataBatch_;
    teachdataBatchOp_ = o.teachdataBatchOp_;
    teachdataBatchSet_ = o.teachdataBatchSet_;
    teachdataImportResult_ = o.teachdataImportResult_;
    teachdataImportSet_ = o.teachdataImportSet_;
    teachdataIntent_ = o.teachdataIntent_;
    teachdataPreviewSet_ = o.teachdataPreviewSet_;
    teachdataPreviewBySituation_ = o.teachdataPreviewBySituation_;
    teachdataPreviewId_ = o.teachdataPreviewId_;
    teachdataPreviewSituation_ = o.teachdataPreviewSituation_;
    teachdataPreviewMinRating_ = o.teachdataPreviewMinRating_;
    teachdataReportText_ = o.teachdataReportText_;
    teachdataReportFormat_ = o.teachdataReportFormat_;
    teachdataCaptured_ = o.teachdataCaptured_;
    teachdataHasPreview_ = o.teachdataHasPreview_;
    teachdataEntries_ = o.teachdataEntries_;
    teachdataUndo_ = o.teachdataUndo_;
    teachdataRedo_ = o.teachdataRedo_;
    teachdataSessionUndo_ = o.teachdataSessionUndo_;
    teachdataSessionRedo_ = o.teachdataSessionRedo_;
}
void ShowEngine::teachdataRestoreState(
    TeachdataProfile profile,
    std::vector<teachdata::Example> live) {
    teachdataResetState();
    teachdataProfile_ = std::move(profile);
    teachdataLive_ = std::move(live);
    teachdataReportText_ = teachdataProfile_.registry.report(
        teachdata::ReportFormat::Text, teachdataFilter_);
}
bool ShowEngine::commitTeachdataProfile(TeachdataProfile candidate) {
    if (!canonicalProfile(candidate)) return false;
    if (encodeSnapshot(teachdataProfile_, teachdataLive_) ==
        encodeSnapshot(candidate, teachdataLive_))
        return true;  // identical no-op: preview stays valid
    teachdataUndo_.push_back(teachdataProfile_);
    if (teachdataUndo_.size() > 32)
        teachdataUndo_.erase(teachdataUndo_.begin());
    teachdataRedo_.clear();
    teachdataProfile_ = std::move(candidate);
    if (teachdataCaptured_) teachdataHasPreview_ = false;
    refreshTeachdataPreview();
    teachdataReportText_ = teachdataProfile_.registry.report(
        static_cast<teachdata::ReportFormat>(teachdataReportFormat_),
        teachdataFilter_);
    bump(ChangeDomain::Teachdata);
    return true;
}
void ShowEngine::clearTeachdataSession() {
    teachdataCaptured_ = false;
    teachdataHasPreview_ = false;
    teachdataEntries_.clear();
}
bool ShowEngine::teachdataSetExample(
    const teachdata::Example& example) {
    TeachdataProfile candidate = teachdataProfile_;
    teachdata::Example item = example;
    const teachdata::Example* existing =
        candidate.registry.find(trim(item.id));
    if (existing != nullptr) {
        if (existing->locked) return false;
        if (existing->source != item.source) return false;
        // Identity/history fields are not editor input.
        item.locked = existing->locked;
        item.builtin = existing->builtin;
        item.updatedDay = existing->updatedDay;
        item.usageCount = existing->usageCount;
    }
    if (!canonicalExample(item)) return false;
    bool done = false;
    if (existing == nullptr) {
        done = candidate.registry.add(item);
    } else {
        done = candidate.registry.rename(item.id, item.name) &&
               candidate.registry.setSession(item.id, item.session) &&
               candidate.registry.setDescription(item.id,
                                                 item.description) &&
               candidate.registry.setSituation(item.id,
                                               item.situation) &&
               candidate.registry.setStyleTags(item.id,
                                               item.styleTags) &&
               candidate.registry.setPalette(item.id, item.palette) &&
               candidate.registry.setEnergy(item.id, item.energy) &&
               candidate.registry.setIntensity(item.id,
                                               item.intensity) &&
               candidate.registry.setMovement(item.id, item.movement) &&
               candidate.registry.setConfidence(item.id,
                                                item.confidence) &&
               candidate.registry.setTempo(item.id, item.tempoBpm) &&
               candidate.registry.setRating(item.id, item.rating) &&
               candidate.registry.setFeedback(item.id, item.feedback,
                                              item.feedbackNote) &&
               candidate.registry.setFavorite(item.id, item.favorite) &&
               candidate.registry.setTemplate(item.id, item.isTemplate);
    }
    if (!done) return false;
    return commitTeachdataProfile(std::move(candidate));
}
bool ShowEngine::teachdataRemoveExample(const std::string& id) {
    TeachdataProfile candidate = teachdataProfile_;
    const std::string eid = trim(id);
    const teachdata::Example* e = candidate.registry.find(eid);
    if (e == nullptr || e->locked) return false;
    if (!candidate.registry.remove(eid)) return false;
    return commitTeachdataProfile(std::move(candidate));
}
bool ShowEngine::teachdataMoveExample(const std::string& id,
                                      int newIndex) {
    TeachdataProfile candidate = teachdataProfile_;
    const std::string eid = trim(id);
    const teachdata::Example* e = candidate.registry.find(eid);
    if (e == nullptr || e->locked || newIndex < 0 ||
        static_cast<std::size_t>(newIndex) >=
            candidate.registry.size())
        return false;
    if (!candidate.registry.move(
            eid, static_cast<std::size_t>(newIndex)))
        return false;
    return commitTeachdataProfile(std::move(candidate));
}
bool ShowEngine::teachdataDuplicateExample(
    const std::string& id, const std::string& newId) {
    TeachdataProfile candidate = teachdataProfile_;
    if (!candidate.registry.duplicate(trim(id), trim(newId)))
        return false;
    return commitTeachdataProfile(std::move(candidate));
}
bool ShowEngine::teachdataSetLocked(const std::string& id,
                                    bool value) {
    TeachdataProfile candidate = teachdataProfile_;
    if (!candidate.registry.setLocked(trim(id), value))
        return false;
    return commitTeachdataProfile(std::move(candidate));
}
bool ShowEngine::teachdataSetFavorite(const std::string& id,
                                      bool value) {
    TeachdataProfile candidate = teachdataProfile_;
    const std::string eid = trim(id);
    const teachdata::Example* e = candidate.registry.find(eid);
    if (e == nullptr || e->locked) return false;
    if (!candidate.registry.setFavorite(eid, value)) return false;
    return commitTeachdataProfile(std::move(candidate));
}
bool ShowEngine::teachdataLoadTemplates() {
    TeachdataProfile candidate = teachdataProfile_;
    if (candidate.registry.loadTemplates() == 0) return false;
    return commitTeachdataProfile(std::move(candidate));
}
bool ShowEngine::teachdataInstantiateTemplate(
    const std::string& templateId, const std::string& newId,
    const std::string& name, int day) {
    TeachdataProfile candidate = teachdataProfile_;
    const std::string tid = trim(templateId);
    const teachdata::Example* t = candidate.registry.find(tid);
    if (t == nullptr || !t->isTemplate) return false;
    if (!candidate.registry.instantiateTemplate(
            tid, trim(newId), trim(name), day))
        return false;
    return commitTeachdataProfile(std::move(candidate));
}
bool ShowEngine::teachdataRecordUse(const std::string& id, int day) {
    TeachdataProfile candidate = teachdataProfile_;
    const std::string eid = trim(id);
    const teachdata::Example* e = candidate.registry.find(eid);
    if (e == nullptr || e->locked) return false;
    if (!candidate.registry.recordUse(eid, day)) return false;
    return commitTeachdataProfile(std::move(candidate));
}
bool ShowEngine::teachdataTeachFeedback(const std::string& id,
                                        int mode) {
    if (mode < 0 || mode > 2) return false;
    TeachdataProfile candidate = teachdataProfile_;
    const std::string eid = trim(id);
    const teachdata::Example* e = candidate.registry.find(eid);
    if (e == nullptr || e->locked) return false;
    if (!candidate.registry.teach(eid, mode == 0, mode == 2))
        return false;
    // Profile counters are authoritative (persisted); the core
    // registry counters are rebuilt away by canonicalization.
    if (mode == 0) ++candidate.teach.accepted;
    else if (mode == 1) ++candidate.teach.rejected;
    else ++candidate.teach.edited;
    return commitTeachdataProfile(std::move(candidate));
}
bool ShowEngine::teachdataPreviewExample(const std::string& id) {
    const std::string eid = trim(id);
    if (teachdataProfile_.registry.find(eid) == nullptr)
        return false;
    teachdataPreviewSet_ = true;
    teachdataPreviewBySituation_ = false;
    teachdataPreviewId_ = eid;
    refreshTeachdataPreview();
    bump(ChangeDomain::Teachdata);
    return true;
}
bool ShowEngine::teachdataPreviewSituation(
    const std::string& situation, int minRating) {
    const auto sit = teachdata::parseSituation(trim(situation));
    if (!sit || minRating < 0 || minRating > 5) return false;
    teachdataPreviewSet_ = true;
    teachdataPreviewBySituation_ = true;
    teachdataPreviewSituation_ = *sit;
    teachdataPreviewMinRating_ = minRating;
    refreshTeachdataPreview();
    bump(ChangeDomain::Teachdata);
    return true;
}
bool ShowEngine::teachdataApplyIntent(const std::string& id,
                                      int day) {
    TeachdataProfile candidate = teachdataProfile_;
    const std::string eid = trim(id);
    const teachdata::Intent intent =
        candidate.registry.applyIntent(eid, day);
    teachdataPreviewSet_ = true;
    teachdataPreviewBySituation_ = false;
    teachdataPreviewId_ = eid;
    teachdataIntent_ = intent;
    if (!intent.valid) {
        bump(ChangeDomain::Teachdata);
        return false;  // rejected/locked/missing: no mutation
    }
    // Usage recorded only; commit refreshes the preview on the
    // applied example. Output stays blocked.
    return commitTeachdataProfile(std::move(candidate));
}
bool ShowEngine::teachdataBatch(
    const std::vector<std::string>& ids, const std::string& op,
    const std::string& valueText, int valueInt) {
    if (ids.empty() || ids.size() > 512) return false;
    std::vector<std::string> trimmed;
    for (const std::string& id : ids) trimmed.push_back(trim(id));
    const std::string operation = trim(op);
    TeachdataProfile candidate = teachdataProfile_;
    teachdata::BatchResult result;
    if (operation == "favorite")
        result = candidate.registry.batchSetFavorite(trimmed, true);
    else if (operation == "unfavorite")
        result = candidate.registry.batchSetFavorite(trimmed, false);
    else if (operation == "add-tag")
        result = candidate.registry.batchAddStyleTag(
            trimmed, trim(valueText));
    else if (operation == "remove-tag")
        result = candidate.registry.batchRemoveStyleTag(
            trimmed, trim(valueText));
    else if (operation == "move-session")
        result = candidate.registry.batchMoveSession(
            trimmed, trim(valueText));
    else if (operation == "rating")
        result = candidate.registry.batchSetRating(trimmed, valueInt);
    else if (operation == "prefix-name")
        result = candidate.registry.batchPrefixName(trimmed,
                                                    valueText);
    else if (operation == "delete")
        result = candidate.registry.batchDelete(trimmed);
    else
        return false;
    teachdataBatch_ = result;
    teachdataBatchOp_ = operation;
    teachdataBatchSet_ = true;
    const bool ok = commitTeachdataProfile(std::move(candidate));
    if (ok) bump(ChangeDomain::Teachdata);
    return ok;
}
bool ShowEngine::teachdataReport(int format) {
    if (format < 0 || format > 2) return false;
    teachdataReportFormat_ = format;
    teachdataReportText_ = teachdataProfile_.registry.report(
        static_cast<teachdata::ReportFormat>(format),
        teachdataFilter_);
    bump(ChangeDomain::Teachdata);
    return true;
}
bool ShowEngine::teachdataImportData(const std::string& encoded,
                                     int policy) {
    if (encoded.size() > 1024 * 1024 || policy < 0 || policy > 2)
        return false;
    TeachdataProfile candidate = teachdataProfile_;
    const teachdata::ImportResult result =
        candidate.registry.importText(
            encoded,
            static_cast<teachdata::MergePolicy>(policy));
    teachdataImportResult_ = result;
    teachdataImportSet_ = true;
    if (result.invalid != 0 ||
        !builtinGuard(candidate.registry.examples())) {
        if (result.invalid == 0)
            teachdataImportResult_.invalid = 1;
        bump(ChangeDomain::Teachdata);
        return false;
    }
    const bool committed =
        commitTeachdataProfile(std::move(candidate));
    if (committed) bump(ChangeDomain::Teachdata);
    return committed;
}
std::string ShowEngine::teachdataExportData() const {
    return teachdataProfile_.registry.exportText();
}
bool ShowEngine::teachdataSetProfileName(const std::string& name) {
    TeachdataProfile candidate = teachdataProfile_;
    candidate.name = trim(name);
    return commitTeachdataProfile(std::move(candidate));
}
bool ShowEngine::teachdataSearch(
    const std::string& text, const std::string& tag,
    const std::string& session, const std::string& situation,
    const std::string& feedback, bool favoritesOnly,
    bool templatesOnly, bool builtinOnly, int minRating,
    double minEnergy, double maxEnergy, int sortIdx,
    bool descending) {
    if (sortIdx < 0 || sortIdx > 6) return false;
    teachdata::Filter f;
    f.query = text;
    f.tag = tag;
    f.session = session;
    const std::string sit = trim(situation);
    if (!sit.empty()) {
        const auto parsed = teachdata::parseSituation(sit);
        if (!parsed) return false;
        f.situation = *parsed;
    }
    const std::string fb = trim(feedback);
    if (!fb.empty()) {
        const auto parsed = teachdata::parseFeedback(fb);
        if (!parsed) return false;
        f.feedback = *parsed;
    }
    f.favoritesOnly = favoritesOnly;
    f.templatesOnly = templatesOnly;
    f.builtinOnly = builtinOnly;
    f.minRating = minRating;
    f.minEnergy = minEnergy;
    f.maxEnergy = maxEnergy;
    f.sort = static_cast<teachdata::SortKey>(sortIdx);
    f.ascending = !descending;
    if (!canonicalFilter(f)) return false;
    teachdataFilter_ = std::move(f);
    teachdataReportText_ = teachdataProfile_.registry.report(
        static_cast<teachdata::ReportFormat>(teachdataReportFormat_),
        teachdataFilter_);
    bump(ChangeDomain::Teachdata);
    return true;
}
bool ShowEngine::teachdataSaveSearch(const std::string& name) {
    TeachdataProfile candidate = teachdataProfile_;
    candidate.savedSearches[trim(name)] = teachdataFilter_;
    return commitTeachdataProfile(std::move(candidate));
}
bool ShowEngine::teachdataApplySavedSearch(
    const std::string& name) {
    const auto found =
        teachdataProfile_.savedSearches.find(trim(name));
    if (found == teachdataProfile_.savedSearches.end())
        return false;
    teachdataFilter_ = found->second;
    teachdataReportText_ = teachdataProfile_.registry.report(
        static_cast<teachdata::ReportFormat>(teachdataReportFormat_),
        teachdataFilter_);
    bump(ChangeDomain::Teachdata);
    return true;
}
bool ShowEngine::teachdataDeleteSavedSearch(
    const std::string& name) {
    TeachdataProfile candidate = teachdataProfile_;
    if (candidate.savedSearches.erase(trim(name)) == 0)
        return false;
    return commitTeachdataProfile(std::move(candidate));
}
std::vector<TeachdataEntry>
ShowEngine::buildTeachdataEntries() const {
    std::vector<TeachdataEntry> out;
    std::map<std::string, teachdata::Example> liveById;
    for (const teachdata::Example& e : teachdataLive_)
        liveById.emplace(e.id, e);
    std::set<std::string> seen;
    for (const teachdata::Example& e :
         teachdataProfile_.registry.examples()) {
        TeachdataEntry entry;
        entry.exampleId = e.id;
        entry.name = e.name;
        entry.profileExample = e;
        const auto found = liveById.find(e.id);
        if (found != liveById.end()) entry.liveExample = found->second;
        seen.insert(e.id);
        if (!entry.liveExample) {
            entry.role = "add";
            entry.changed = true;
        } else if (*entry.liveExample == e) {
            entry.role = "already";
        } else if (entry.liveExample->locked) {
            entry.role = "locked-live";
            entry.changed = true;
        } else {
            entry.role = "update";
            entry.changed = true;
        }
        out.push_back(std::move(entry));
    }
    for (const teachdata::Example& e : teachdataLive_) {
        if (seen.count(e.id)) continue;
        TeachdataEntry entry;
        entry.exampleId = e.id;
        entry.name = e.name;
        entry.liveExample = e;
        entry.role = e.locked ? "locked-live" : "remove";
        entry.changed = true;
        out.push_back(std::move(entry));
    }
    return out;
}
TeachdataEntry ShowEngine::teachdataEntryComputed(
    const TeachdataEntry& stored) const {
    TeachdataEntry entry = stored;
    const teachdata::Example* profile =
        teachdataProfile_.registry.find(entry.exampleId);
    std::optional<teachdata::Example> currentProfile;
    if (profile) currentProfile = *profile;
    std::optional<teachdata::Example> currentLive;
    for (const teachdata::Example& e : teachdataLive_)
        if (e.id == entry.exampleId) currentLive = e;
    entry.stale = teachdataHasPreview_ &&
                  (currentProfile != entry.profileExample ||
                   currentLive != entry.liveExample);
    entry.changed = teachdataHasPreview_ && entry.role != "already";
    return entry;
}
void ShowEngine::pushTeachdataSessionUndo() {
    TeachdataSnapshot snap;
    snap.captured = teachdataCaptured_;
    snap.hasPreview = teachdataHasPreview_;
    snap.entries = teachdataEntries_;
    snap.liveRestore = teachdataLive_;
    snap.liveGuard = teachdataLive_;
    snap.guardLive = false;
    teachdataSessionUndo_.push_back(std::move(snap));
    if (teachdataSessionUndo_.size() > 32)
        teachdataSessionUndo_.erase(teachdataSessionUndo_.begin());
    teachdataSessionRedo_.clear();
}
void ShowEngine::restoreTeachdataSnapshot(
    const TeachdataSnapshot& snap) {
    teachdataCaptured_ = snap.captured;
    teachdataHasPreview_ = snap.hasPreview;
    teachdataEntries_ = snap.entries;
    teachdataLive_ = snap.liveRestore;
    bump(ChangeDomain::Teachdata);
}
bool ShowEngine::teachdataCapture() {
    pushTeachdataSessionUndo();
    teachdataEntries_ = buildTeachdataEntries();
    teachdataCaptured_ = true;
    teachdataHasPreview_ = true;
    bump(ChangeDomain::Teachdata);
    return true;
}
bool ShowEngine::teachdataPreview() {
    if (!teachdataCaptured_) return false;
    pushTeachdataSessionUndo();
    teachdataEntries_ = buildTeachdataEntries();
    teachdataHasPreview_ = true;
    bump(ChangeDomain::Teachdata);
    return true;
}
bool ShowEngine::teachdataClearPreview() {
    if (!teachdataCaptured_ || !teachdataHasPreview_) return false;
    pushTeachdataSessionUndo();
    teachdataHasPreview_ = false;
    bump(ChangeDomain::Teachdata);
    return true;
}
bool ShowEngine::teachdataApply() {
    if (!teachdataCaptured_ || !teachdataHasPreview_) return false;
    const TeachdataState st = teachdataState();
    if (!st.canApply) return false;
    pushTeachdataSessionUndo();
    // Atomic data copy only: live layer becomes the profile
    // examples. Programmer, output layers and intents are never
    // touched or executed.
    teachdataLive_ = teachdataProfile_.registry.examples();
    teachdataEntries_ = buildTeachdataEntries();
    teachdataHasPreview_ = true;
    // The undo record now guards the applied live state:
    // undo/redo refuse if the live layer moved (no-clobber).
    if (!teachdataSessionUndo_.empty()) {
        teachdataSessionUndo_.back().liveGuard = teachdataLive_;
        teachdataSessionUndo_.back().guardLive = true;
    }
    bump(ChangeDomain::Teachdata);
    return true;
}
bool ShowEngine::teachdataDiscard() {
    if (!teachdataCaptured_) return false;
    pushTeachdataSessionUndo();
    clearTeachdataSession();
    bump(ChangeDomain::Teachdata);
    return true;
}
bool ShowEngine::teachdataSessionUndo() {
    if (teachdataSessionUndo_.empty()) return false;
    const TeachdataSnapshot snap = teachdataSessionUndo_.back();
    if (snap.guardLive && teachdataLive_ != snap.liveGuard)
        return false;
    TeachdataSnapshot redo;
    redo.captured = teachdataCaptured_;
    redo.hasPreview = teachdataHasPreview_;
    redo.entries = teachdataEntries_;
    redo.liveRestore = teachdataLive_;
    redo.liveGuard = snap.liveRestore;
    redo.guardLive = snap.guardLive;
    teachdataSessionUndo_.pop_back();
    teachdataSessionRedo_.push_back(std::move(redo));
    if (teachdataSessionRedo_.size() > 32)
        teachdataSessionRedo_.erase(teachdataSessionRedo_.begin());
    restoreTeachdataSnapshot(snap);
    return true;
}
bool ShowEngine::teachdataSessionRedo() {
    if (teachdataSessionRedo_.empty()) return false;
    const TeachdataSnapshot snap = teachdataSessionRedo_.back();
    if (snap.guardLive && teachdataLive_ != snap.liveGuard)
        return false;
    TeachdataSnapshot undo;
    undo.captured = teachdataCaptured_;
    undo.hasPreview = teachdataHasPreview_;
    undo.entries = teachdataEntries_;
    undo.liveRestore = teachdataLive_;
    undo.liveGuard = snap.liveRestore;
    undo.guardLive = snap.guardLive;
    teachdataSessionRedo_.pop_back();
    teachdataSessionUndo_.push_back(std::move(undo));
    if (teachdataSessionUndo_.size() > 32)
        teachdataSessionUndo_.erase(teachdataSessionUndo_.begin());
    restoreTeachdataSnapshot(snap);
    return true;
}
bool ShowEngine::teachdataUndo() {
    if (teachdataUndo_.empty()) return false;
    teachdataRedo_.push_back(teachdataProfile_);
    teachdataProfile_ = teachdataUndo_.back();
    teachdataUndo_.pop_back();
    if (teachdataCaptured_) teachdataHasPreview_ = false;
    refreshTeachdataPreview();
    teachdataReportText_ = teachdataProfile_.registry.report(
        static_cast<teachdata::ReportFormat>(teachdataReportFormat_),
        teachdataFilter_);
    bump(ChangeDomain::Teachdata);
    return true;
}
bool ShowEngine::teachdataRedo() {
    if (teachdataRedo_.empty()) return false;
    teachdataUndo_.push_back(teachdataProfile_);
    teachdataProfile_ = teachdataRedo_.back();
    teachdataRedo_.pop_back();
    if (teachdataCaptured_) teachdataHasPreview_ = false;
    refreshTeachdataPreview();
    teachdataReportText_ = teachdataProfile_.registry.report(
        static_cast<teachdata::ReportFormat>(teachdataReportFormat_),
        teachdataFilter_);
    bump(ChangeDomain::Teachdata);
    return true;
}
TeachdataState ShowEngine::teachdataState() const {
    TeachdataState st;
    st.captured = teachdataCaptured_;
    st.hasPreview = teachdataCaptured_ && teachdataHasPreview_;
    st.profile = teachdataProfile_;
    st.live = teachdataLive_;
    st.canUndo = !teachdataUndo_.empty();
    st.canRedo = !teachdataRedo_.empty();
    st.canSessionUndo = !teachdataSessionUndo_.empty();
    st.canSessionRedo = !teachdataSessionRedo_.empty();
    st.batch = teachdataBatch_;
    st.batchOp = teachdataBatchSet_ ? teachdataBatchOp_ : "";
    st.importResult = teachdataImportResult_;
    st.preview = teachdataIntent_;
    st.previewSet = teachdataPreviewSet_;
    st.reportText = teachdataReportText_;
    st.reportFormat = teachdataReportFormat_;
    if (!teachdataCaptured_) return st;
    std::set<std::string> capturedIds;
    for (const TeachdataEntry& stored : teachdataEntries_) {
        TeachdataEntry entry = teachdataEntryComputed(stored);
        capturedIds.insert(entry.exampleId);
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
        // Identities outside the captured union moved too.
        for (const teachdata::Example& e :
             teachdataProfile_.registry.examples())
            if (!capturedIds.count(e.id)) ++st.staleCount;
        for (const teachdata::Example& e : teachdataLive_)
            if (!capturedIds.count(e.id)) ++st.staleCount;
    }
    st.canApply = st.hasPreview && st.staleCount == 0 &&
                  st.lockedCount == 0 && st.changedCount > 0;
    return st;
}
std::string ShowEngine::teachdataStateJson() const {
    const TeachdataState st = teachdataState();
    const teachdata::Registry& reg = st.profile.registry;
    const teachdata::Stats stats = reg.stats();
    const std::vector<std::string> shown = reg.search(teachdataFilter_);
    const std::string snapshot = teachdataSnapshotEncode();
    TeachdataProfile restored;
    std::vector<teachdata::Example> restoredLive;
    const bool codecOk =
        teachdataSnapshotDecode(snapshot, restored, restoredLive) &&
        encodeSnapshot(restored, restoredLive) == snapshot;
    const std::string stateExport = reg.encode();
    std::size_t builtinCount = 0, lockedCount = 0;
    for (const teachdata::Example& e : reg.examples()) {
        if (e.builtin) ++builtinCount;
        if (e.locked) ++lockedCount;
    }
    std::size_t issueCount = 0;
    for (const auto& row : reg.validateAll())
        issueCount += row.second.size();
    std::string out = "{\"txOff\":true,\"engineOwned\":true";
    out += ",\"physicalOutputEnabled\":false,\"priority\":40";
    out += ",\"layer\":\"teach-library-inert\"";
    out += ",\"rendered\":false,\"programmerContribution\":false";
    out += ",\"exampleCount\":" + std::to_string(reg.size());
    out += ",\"shownExamples\":" + std::to_string(shown.size());
    out += ",\"templateCount\":" + std::to_string(stats.templates);
    out += ",\"builtinCount\":" + std::to_string(builtinCount);
    out += ",\"favoriteCount\":" + std::to_string(stats.favorites);
    out += ",\"lockedCount\":" + std::to_string(lockedCount);
    out += ",\"ratedCount\":" + std::to_string(stats.rated);
    out += ",\"acceptedCount\":" + std::to_string(stats.accepted);
    out += ",\"rejectedCount\":" + std::to_string(stats.rejected);
    out += ",\"editedCount\":" + std::to_string(stats.edited);
    out += ",\"sessionCount\":" + std::to_string(stats.sessions);
    out += ",\"situationsCovered\":" +
           std::to_string(stats.situationsCovered);
    out += ",\"averageRating\":" + num(stats.averageRating);
    out += ",\"averageEnergy\":" + num(stats.averageEnergy);
    out += ",\"mostUsedId\":" + quoted(stats.mostUsedId);
    out += ",\"bestRatedId\":" + quoted(stats.bestRatedId);
    out += ",\"teachAccepted\":" +
           std::to_string(st.profile.teach.accepted);
    out += ",\"teachRejected\":" +
           std::to_string(st.profile.teach.rejected);
    out += ",\"teachEdited\":" +
           std::to_string(st.profile.teach.edited);
    out += ",\"liveCount\":" + std::to_string(st.live.size());
    out += ",\"encodedBytes\":" + std::to_string(snapshot.size());
    out += ",\"snapshotBytes\":" + std::to_string(snapshot.size());
    out += ",\"exportBytes\":" + std::to_string(stateExport.size());
    out += ",\"stateBytes\":" + std::to_string(stateExport.size());
    out += ",\"codecOk\":" + std::string(codecOk ? "true" : "false");
    out += ",\"issueCount\":" + std::to_string(issueCount);
    out += ",\"inferenceRun\":false,\"intentExecuted\":false";
    out += ",\"outputRun\":false";
    out += ",\"stateExport\":" + quoted(stateExport);
    out += ",\"registryOrder\":[";
    for (std::size_t i = 0; i < reg.examples().size(); ++i)
        out += (i ? "," : "") + quoted(reg.examples()[i].id);
    out += "],\"profile\":{\"id\":" + quoted(st.profile.id) +
           ",\"name\":" + quoted(st.profile.name) + "}";
    std::map<std::string, std::size_t> registryIndex;
    for (std::size_t i = 0; i < reg.examples().size(); ++i)
        registryIndex[reg.examples()[i].id] = i;
    out += ",\"examples\":[";
    bool first = true;
    for (const std::string& id : shown) {
        const teachdata::Example* e = reg.find(id);
        if (e == nullptr) continue;
        if (!first) out += ",";
        first = false;
        out += exampleJson(*e, registryIndex[id], reg.announce(id));
    }
    out += "],\"liveExamples\":[";
    for (std::size_t i = 0; i < st.live.size(); ++i)
        out += (i ? "," : "") +
               exampleJson(st.live[i], i, st.live[i].name);
    out += "]";
    auto counts = [&](const char* key,
                      const std::vector<std::pair<std::string, int>>&
                          rows) {
        out += ",\"" + std::string(key) + "\":[";
        for (std::size_t i = 0; i < rows.size(); ++i)
            out += (i ? "," : "") + std::string("{\"name\":") +
                   quoted(rows[i].first) + ",\"count\":" +
                   std::to_string(rows[i].second) + "}";
        out += "]";
    };
    counts("sessions", reg.sessions());
    counts("styleTags", reg.styleTags());
    counts("situations", reg.situations());
    // Explain with the authoritative persisted counters (the
    // core explainIntent would read rebuilt registry counters).
    std::string explain;
    if (st.previewSet && !st.preview.exampleId.empty() &&
        reg.find(st.preview.exampleId) != nullptr) {
        explain = reg.announce(st.preview.exampleId) +
                  "; intent " +
                  (st.preview.valid ? "valid" : "invalid") +
                  ", confidence " + num(st.preview.confidence) +
                  ", requires output enable, physical output "
                  "blocked in demo mode; Teach counters accepted " +
                  std::to_string(st.profile.teach.accepted) +
                  ", rejected " +
                  std::to_string(st.profile.teach.rejected) +
                  ", edited " +
                  std::to_string(st.profile.teach.edited) + ".";
    }
    out += ",\"preview\":{\"valid\":" +
           std::string(st.previewSet && st.preview.valid
                           ? "true"
                           : "false") +
           ",\"exampleId\":" +
           quoted(st.previewSet ? st.preview.exampleId
                                : std::string()) +
           ",\"confidence\":" +
           num(st.previewSet ? st.preview.confidence : 0.0) +
           ",\"explanation\":" +
           quoted(st.previewSet ? st.preview.explanation
                                : std::string()) +
           ",\"explain\":" + quoted(explain) +
           ",\"requiresOutputEnable\":true"
           ",\"physicalOutputBlocked\":true}";
    out += ",\"batch\":{\"valid\":" +
           std::string(teachdataBatchSet_ ? "true" : "false") +
           ",\"op\":" + quoted(st.batchOp) +
           ",\"changed\":" + std::to_string(st.batch.changed) +
           ",\"missing\":" + std::to_string(st.batch.missing) +
           ",\"skippedLocked\":" +
           std::to_string(st.batch.skippedLocked) + "}";
    out += ",\"importResult\":{\"valid\":" +
           std::string(teachdataImportSet_ ? "true" : "false") +
           ",\"added\":" + std::to_string(st.importResult.added) +
           ",\"replaced\":" +
           std::to_string(st.importResult.replaced) +
           ",\"renamed\":" + std::to_string(st.importResult.renamed) +
           ",\"skipped\":" + std::to_string(st.importResult.skipped) +
           ",\"invalid\":" + std::to_string(st.importResult.invalid) +
           "}";
    out += ",\"reportFormat\":" + std::to_string(st.reportFormat);
    out += ",\"reportText\":" + quoted(st.reportText);
    out += ",\"savedSearches\":[";
    bool firstSaved = true;
    for (const auto& entry : st.profile.savedSearches) {
        out += (firstSaved ? "" : ",") + quoted(entry.first);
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
    for (const TeachdataEntry& entry : st.entries) {
        if (!firstRow) out += ",";
        firstRow = false;
        out += "{\"exampleId\":" + quoted(entry.exampleId);
        out += ",\"name\":" + quoted(entry.name);
        out += ",\"profilePresent\":" +
               std::string(entry.profileExample ? "true" : "false");
        out += ",\"livePresent\":" +
               std::string(entry.liveExample ? "true" : "false");
        out += ",\"situation\":" +
               quoted(entry.profileExample
                          ? teachdata::situationName(
                                entry.profileExample->situation)
                          : entry.liveExample
                                ? teachdata::situationName(
                                      entry.liveExample->situation)
                                : std::string());
        out += ",\"profileRating\":" +
               std::to_string(entry.profileExample
                                  ? entry.profileExample->rating
                                  : 0);
        out += ",\"liveRating\":" +
               std::to_string(entry.liveExample
                                  ? entry.liveExample->rating
                                  : 0);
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

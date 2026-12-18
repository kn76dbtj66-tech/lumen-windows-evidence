// S29.91 teachdata implementation (model only, demo, deterministic).
// Synthetic teach data only; no physical output, no external dataset.
#include "lumen/teachdata/teachdata.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <set>

namespace lumen::teachdata {
namespace {

constexpr std::size_t kHistoryCap = 64;

std::string lower(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
bool containsCi(std::string_view hay, std::string_view needle) {
    // Allocation-free ASCII case-insensitive substring (search hot path:
    // lower() per field per example dominated query search at N=5000).
    if (needle.empty()) return true;
    if (needle.size() > hay.size()) return false;
    auto lc = [](char c) {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    };
    for (std::size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        std::size_t j = 0;
        while (j < needle.size() && lc(hay[i + j]) == lc(needle[j])) ++j;
        if (j == needle.size()) return true;
    }
    return false;
}
bool noControl(std::string_view s) {
    for (unsigned char c : s) if (c < 0x20 || c == 0x7f) return false;
    return true;
}
bool slugOk(std::string_view s, std::size_t maxLen, bool underscore) {
    if (s.empty() || s.size() > maxLen) return false;
    auto alnum = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); };
    if (!alnum(s.front())) return false;
    for (char c : s) {
        if (alnum(c) || c == '-') continue;
        if (underscore && c == '_') continue;
        return false;
    }
    return true;
}
double quantize(double v) { return std::round(v * 1000.0) / 1000.0; }
bool unitOk(double v) { return std::isfinite(v) && v >= 0.0 && v <= 1.0; }
void normalize(Example& e) {
    e.energy = quantize(e.energy);
    e.intensity = quantize(e.intensity);
    e.movement = quantize(e.movement);
    e.confidence = quantize(e.confidence);
}
std::string fmt3(double v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.3f", v);
    return buf;
}

std::string escapeField(std::string_view s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '%': out += "%25"; break;
            case '|': out += "%7C"; break;
            case ',': out += "%2C"; break;
            case '\n': out += "%0A"; break;
            case '\r': out += "%0D"; break;
            default: out += c;
        }
    }
    return out;
}
std::optional<std::string> unescapeField(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') { out += s[i]; continue; }
        if (i + 2 >= s.size()) return std::nullopt;
        auto hex = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return -1;
        };
        const int hi = hex(s[i + 1]), lo = hex(s[i + 2]);
        if (hi < 0 || lo < 0) return std::nullopt;
        out += static_cast<char>(hi * 16 + lo);
        i += 2;
    }
    return out;
}
std::vector<std::string_view> split(std::string_view s, char sep) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    while (true) {
        const std::size_t pos = s.find(sep, start);
        if (pos == std::string_view::npos) { parts.push_back(s.substr(start)); break; }
        parts.push_back(s.substr(start, pos - start));
        start = pos + 1;
    }
    return parts;
}
std::optional<std::vector<std::string>> parseList(std::string_view s) {
    std::vector<std::string> out;
    if (s == "-") return out;
    if (s.empty()) return std::nullopt;
    for (std::string_view item : split(s, ',')) {
        auto v = unescapeField(item);
        if (!v || v->empty()) return std::nullopt;
        out.push_back(*v);
    }
    return out;
}
std::string joinList(const std::vector<std::string>& items) {
    if (items.empty()) return "-";
    std::string out;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i) out += ',';
        out += escapeField(items[i]);
    }
    return out;
}
std::optional<long long> parseInt(std::string_view s) {
    if (s.empty()) return std::nullopt;
    long long v = 0;
    bool neg = false;
    std::size_t i = 0;
    if (s[0] == '-') { neg = true; i = 1; if (s.size() == 1) return std::nullopt; }
    for (; i < s.size(); ++i) {
        if (s[i] < '0' || s[i] > '9') return std::nullopt;
        v = v * 10 + (s[i] - '0');
        if (v > 100000000LL) return std::nullopt;
    }
    return neg ? -v : v;
}
std::optional<double> parseDouble(std::string_view s) {
    // Strict deterministic form: -?digits(.digits)?  (codec writes %.3f)
    if (s.empty()) return std::nullopt;
    std::size_t i = 0;
    bool neg = false;
    if (s[0] == '-') { neg = true; i = 1; }
    double v = 0.0;
    bool anyDigit = false;
    for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i) {
        v = v * 10.0 + (s[i] - '0');
        anyDigit = true;
        if (v > 1e6) return std::nullopt;
    }
    if (!anyDigit) return std::nullopt;
    if (i < s.size()) {
        if (s[i] != '.') return std::nullopt;
        ++i;
        double scale = 0.1;
        bool fracDigit = false;
        for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i) {
            v += (s[i] - '0') * scale;
            scale *= 0.1;
            fracDigit = true;
        }
        if (!fracDigit) return std::nullopt;
    }
    if (i != s.size()) return std::nullopt;
    return neg ? -v : v;
}
std::uint32_t fnv1a(std::string_view s) {
    std::uint32_t h = 2166136261u;
    for (unsigned char c : s) { h ^= c; h *= 16777619u; }
    return h;
}
std::string checksumLine(std::string_view body) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "checksum=%08x\n", fnv1a(body));
    return buf;
}
std::string csvField(std::string_view s) {
    if (s.find_first_of(",\"\n") == std::string_view::npos) return std::string(s);
    std::string out = "\"";
    for (char c : s) { if (c == '"') out += "\"\""; else out += c; }
    out += '"';
    return out;
}
std::string mdField(std::string_view s) {
    std::string out;
    for (char c : s) { if (c == '|') out += "\\|"; else out += c; }
    return out;
}
std::vector<std::pair<std::string, int>> countSorted(const std::map<std::string, int>& m) {
    return {m.begin(), m.end()}; // std::map is already name-sorted
}

} // namespace

std::string situationName(Situation situation) {
    switch (situation) {
        case Situation::Intro: return "intro";
        case Situation::Verse: return "verse";
        case Situation::PreChorus: return "pre-chorus";
        case Situation::Chorus: return "chorus";
        case Situation::Drop: return "drop";
        case Situation::Breakdown: return "breakdown";
        case Situation::Bridge: return "bridge";
        case Situation::Outro: return "outro";
        case Situation::Transition: return "transition";
        case Situation::Ambient: return "ambient";
    }
    return "chorus";
}
std::optional<Situation> parseSituation(std::string_view text) {
    static const Situation all[] = {
        Situation::Intro, Situation::Verse, Situation::PreChorus, Situation::Chorus,
        Situation::Drop, Situation::Breakdown, Situation::Bridge, Situation::Outro,
        Situation::Transition, Situation::Ambient};
    for (Situation s : all) if (situationName(s) == text) return s;
    return std::nullopt;
}
std::string feedbackName(Feedback feedback) {
    switch (feedback) {
        case Feedback::None: return "none";
        case Feedback::Accepted: return "accepted";
        case Feedback::Rejected: return "rejected";
        case Feedback::Edited: return "edited";
    }
    return "none";
}
std::optional<Feedback> parseFeedback(std::string_view text) {
    static const Feedback all[] = {Feedback::None, Feedback::Accepted,
                                   Feedback::Rejected, Feedback::Edited};
    for (Feedback f : all) if (feedbackName(f) == text) return f;
    return std::nullopt;
}
std::string sourceName(Source source) {
    switch (source) {
        case Source::Synthetic: return "synthetic";
        case Source::UserTeach: return "user-teach";
        case Source::Imported: return "imported";
    }
    return "synthetic";
}
std::optional<Source> parseSource(std::string_view text) {
    static const Source all[] = {Source::Synthetic, Source::UserTeach, Source::Imported};
    for (Source s : all) if (sourceName(s) == text) return s;
    return std::nullopt;
}
std::string issueCodeName(IssueCode code) {
    switch (code) {
        case IssueCode::BadId: return "bad-id";
        case IssueCode::BadName: return "bad-name";
        case IssueCode::BadSession: return "bad-session";
        case IssueCode::BadDescription: return "bad-description";
        case IssueCode::BadStyleTag: return "bad-style-tag";
        case IssueCode::DuplicateStyleTag: return "duplicate-style-tag";
        case IssueCode::TooManyStyleTags: return "too-many-style-tags";
        case IssueCode::BadPalette: return "bad-palette";
        case IssueCode::DuplicatePalette: return "duplicate-palette";
        case IssueCode::PaletteSize: return "palette-size";
        case IssueCode::EnergyOutOfRange: return "energy-out-of-range";
        case IssueCode::IntensityOutOfRange: return "intensity-out-of-range";
        case IssueCode::MovementOutOfRange: return "movement-out-of-range";
        case IssueCode::ConfidenceOutOfRange: return "confidence-out-of-range";
        case IssueCode::TempoOutOfRange: return "tempo-out-of-range";
        case IssueCode::RatingOutOfRange: return "rating-out-of-range";
        case IssueCode::BadFeedbackNote: return "bad-feedback-note";
        case IssueCode::FeedbackNoteWithoutFeedback: return "feedback-note-without-feedback";
        case IssueCode::BuiltinNotTemplate: return "builtin-not-template";
        case IssueCode::DayOutOfRange: return "day-out-of-range";
        case IssueCode::UsageOutOfRange: return "usage-out-of-range";
        case IssueCode::DuplicateId: return "duplicate-id";
    }
    return "bad-id";
}
bool validColor(std::string_view text) {
    if (text.size() != 7 || text[0] != '#') return false;
    for (std::size_t i = 1; i < 7; ++i) {
        const char c = text[i];
        const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                         (c >= 'A' && c <= 'F');
        if (!hex) return false;
    }
    return true;
}

std::vector<Issue> validateExample(const Example& e) {
    std::vector<Issue> issues;
    auto add = [&](IssueCode code, const char* field, const char* msg) {
        issues.push_back({code, field, msg});
    };
    if (!slugOk(e.id, 64, true)) add(IssueCode::BadId, "id", "id must be a slug");
    if (e.name.empty() || e.name.size() > 80 || !noControl(e.name))
        add(IssueCode::BadName, "name", "name must be 1..80 chars, no control chars");
    if (e.session.empty() || e.session.size() > 48 || !noControl(e.session))
        add(IssueCode::BadSession, "session", "session must be 1..48 chars");
    if (e.description.size() > 240 || !noControl(e.description))
        add(IssueCode::BadDescription, "description", "description must be <=240 chars");
    if (e.styleTags.size() > 16)
        add(IssueCode::TooManyStyleTags, "styleTags", "at most 16 style tags");
    {
        std::set<std::string> seen;
        for (const std::string& tag : e.styleTags) {
            if (!slugOk(tag, 32, false))
                add(IssueCode::BadStyleTag, "styleTags", "style tag must be a lowercase slug");
            if (!seen.insert(tag).second)
                add(IssueCode::DuplicateStyleTag, "styleTags", "style tags must be unique");
        }
    }
    if (e.palette.empty() || e.palette.size() > 8)
        add(IssueCode::PaletteSize, "palette", "palette must hold 1..8 colors");
    {
        std::set<std::string> seen;
        for (const std::string& color : e.palette) {
            if (!validColor(color))
                add(IssueCode::BadPalette, "palette", "palette colors must be #RRGGBB");
            if (!seen.insert(lower(color)).second)
                add(IssueCode::DuplicatePalette, "palette", "palette colors must be unique");
        }
    }
    if (!unitOk(e.energy)) add(IssueCode::EnergyOutOfRange, "energy", "energy must be in [0,1]");
    if (!unitOk(e.intensity))
        add(IssueCode::IntensityOutOfRange, "intensity", "intensity must be in [0,1]");
    if (!unitOk(e.movement))
        add(IssueCode::MovementOutOfRange, "movement", "movement must be in [0,1]");
    if (!unitOk(e.confidence))
        add(IssueCode::ConfidenceOutOfRange, "confidence", "confidence must be in [0,1]");
    if (e.tempoBpm < 0 || e.tempoBpm > 300)
        add(IssueCode::TempoOutOfRange, "tempoBpm", "tempo must be in [0,300]");
    if (e.rating < 0 || e.rating > 5)
        add(IssueCode::RatingOutOfRange, "rating", "rating must be in [0,5]");
    if (e.feedbackNote.size() > 240 || !noControl(e.feedbackNote))
        add(IssueCode::BadFeedbackNote, "feedbackNote", "feedback note must be <=240 chars");
    if (e.feedback == Feedback::None && !e.feedbackNote.empty())
        add(IssueCode::FeedbackNoteWithoutFeedback, "feedbackNote",
            "feedback note requires feedback");
    if (e.builtin && !e.isTemplate)
        add(IssueCode::BuiltinNotTemplate, "builtin", "builtin examples must be templates");
    if (e.updatedDay < 0 || e.updatedDay > 100000)
        add(IssueCode::DayOutOfRange, "updatedDay", "day must be in [0,100000]");
    if (e.usageCount < 0 || e.usageCount > 1000000)
        add(IssueCode::UsageOutOfRange, "usageCount", "usage must be in [0,1000000]");
    return issues;
}
bool validExample(const Example& example) { return validateExample(example).empty(); }

std::vector<std::pair<std::string, std::vector<Issue>>>
validateSet(const std::vector<Example>& examples) {
    std::vector<std::pair<std::string, std::vector<Issue>>> out;
    std::set<std::string> seen;
    for (const Example& e : examples) {
        std::vector<Issue> issues = validateExample(e);
        if (!seen.insert(e.id).second)
            issues.push_back({IssueCode::DuplicateId, "id", "duplicate example id"});
        if (!issues.empty()) out.emplace_back(e.id, std::move(issues));
    }
    return out;
}

std::vector<Example> builtinTemplates() {
    auto make = [](const char* id, const char* name, Situation situation,
                   std::vector<std::string> tags, std::vector<std::string> palette,
                   double energy, double intensity, double movement, int tempo,
                   int rating, int day) {
        Example e;
        e.id = id; e.name = name; e.session = "Factory Teach";
        e.description = "Synthetic factory teach template (demo data only)";
        e.situation = situation;
        e.styleTags = std::move(tags);
        e.palette = std::move(palette);
        e.energy = energy; e.intensity = intensity; e.movement = movement;
        e.confidence = 0.8; e.tempoBpm = tempo; e.rating = rating;
        e.feedback = Feedback::Accepted;
        e.source = Source::Synthetic;
        e.isTemplate = true; e.builtin = true; e.updatedDay = day;
        return e;
    };
    std::vector<Example> out;
    out.push_back(make("tpl-intro-ambient", "Intro Ambient", Situation::Intro,
                       {"ambient", "slow"}, {"#164e63", "#22d3ee"},
                       0.25, 0.35, 0.10, 90, 4, 1));
    out.push_back(make("tpl-verse-pop", "Verse Pop", Situation::Verse,
                       {"pop", "verse"}, {"#6366f1", "#22d3ee"},
                       0.45, 0.55, 0.30, 118, 4, 2));
    Example chorus = make("tpl-chorus-pop", "Chorus Pop", Situation::Chorus,
                          {"pop", "chorus", "bright"}, {"#22d3ee", "#f472b6", "#facc15"},
                          0.80, 0.85, 0.60, 122, 5, 3);
    chorus.favorite = true;
    out.push_back(chorus);
    out.push_back(make("tpl-drop-edm", "Drop EDM", Situation::Drop,
                       {"edm", "drop", "strobe"}, {"#a855f7", "#22d3ee"},
                       0.95, 1.00, 0.90, 128, 5, 4));
    out.push_back(make("tpl-ballad-bridge", "Ballad Bridge", Situation::Bridge,
                       {"ballad", "warm"}, {"#f59e0b", "#ef4444"},
                       0.35, 0.50, 0.15, 76, 4, 5));
    out.push_back(make("tpl-outro-fade", "Outro Fade", Situation::Outro,
                       {"fade", "ambient"}, {"#164e63", "#111318"},
                       0.15, 0.25, 0.05, 90, 4, 6));
    return out;
}

// ---- Registry core ----

void Registry::pushSnapshot(std::vector<Example> snapshot) {
    undo_.push_back(std::move(snapshot));
    if (undo_.size() > kHistoryCap) undo_.erase(undo_.begin());
    redo_.clear();
}
void Registry::pushHistory() { pushSnapshot(examples_); }

std::optional<std::size_t> Registry::indexOf(std::string_view id) const {
    for (std::size_t i = 0; i < examples_.size(); ++i)
        if (examples_[i].id == id) return i;
    return std::nullopt;
}
const Example* Registry::find(std::string_view id) const {
    auto idx = indexOf(id);
    return idx ? &examples_[*idx] : nullptr;
}
Example* Registry::findMut(std::string_view id) {
    auto idx = indexOf(id);
    return idx ? &examples_[*idx] : nullptr;
}
std::vector<std::string> Registry::ids() const {
    std::vector<std::string> out;
    out.reserve(examples_.size());
    for (const Example& e : examples_) out.push_back(e.id);
    return out;
}

bool Registry::add(Example example) {
    normalize(example);
    if (!validExample(example) || indexOf(example.id)) return false;
    pushHistory();
    examples_.push_back(std::move(example));
    return true;
}
bool Registry::remove(std::string_view id) {
    auto idx = indexOf(id);
    if (!idx || examples_[*idx].locked) return false;
    pushHistory();
    examples_.erase(examples_.begin() + static_cast<std::ptrdiff_t>(*idx));
    return true;
}
bool Registry::commitEdit(std::size_t index, Example copy) {
    if (examples_[index].locked) return false;
    normalize(copy);
    if (!validExample(copy) || copy.id != examples_[index].id) return false;
    if (copy == examples_[index]) return true; // no-op: no history entry
    pushHistory();
    examples_[index] = std::move(copy);
    return true;
}
bool Registry::rename(std::string_view id, std::string name) {
    auto idx = indexOf(id);
    if (!idx) return false;
    Example copy = examples_[*idx];
    copy.name = std::move(name);
    return commitEdit(*idx, std::move(copy));
}
bool Registry::duplicate(std::string_view id, std::string newId) {
    const Example* src = find(id);
    if (!src || indexOf(newId)) return false;
    Example copy = *src;
    copy.id = std::move(newId);
    if (copy.name.size() + 5 <= 80) copy.name += " copy";
    copy.locked = false;
    copy.builtin = false;
    copy.isTemplate = false;
    copy.usageCount = 0;
    return add(std::move(copy));
}

#define TEACHDATA_SETTER(fn, field, type)                                      \
    bool Registry::fn(std::string_view id, type value) {                       \
        auto idx = indexOf(id);                                                \
        if (!idx) return false;                                                \
        Example copy = examples_[*idx];                                        \
        copy.field = std::move(value);                                         \
        return commitEdit(*idx, std::move(copy));                              \
    }
TEACHDATA_SETTER(setFavorite, favorite, bool)
TEACHDATA_SETTER(setTemplate, isTemplate, bool)
TEACHDATA_SETTER(setSession, session, std::string)
TEACHDATA_SETTER(setDescription, description, std::string)
TEACHDATA_SETTER(setSituation, situation, Situation)
TEACHDATA_SETTER(setStyleTags, styleTags, std::vector<std::string>)
TEACHDATA_SETTER(setPalette, palette, std::vector<std::string>)
TEACHDATA_SETTER(setEnergy, energy, double)
TEACHDATA_SETTER(setIntensity, intensity, double)
TEACHDATA_SETTER(setMovement, movement, double)
TEACHDATA_SETTER(setConfidence, confidence, double)
TEACHDATA_SETTER(setTempo, tempoBpm, int)
TEACHDATA_SETTER(setRating, rating, int)
#undef TEACHDATA_SETTER

bool Registry::setLocked(std::string_view id, bool value) {
    auto idx = indexOf(id);
    if (!idx) return false;
    if (examples_[*idx].locked == value) return true;
    if (!value) { // unlocking always allowed, still undoable
        pushHistory();
        examples_[*idx].locked = false;
        return true;
    }
    Example copy = examples_[*idx];
    copy.locked = true;
    return commitEdit(*idx, std::move(copy));
}
bool Registry::addStyleTag(std::string_view id, std::string tag) {
    auto idx = indexOf(id);
    if (!idx) return false;
    Example copy = examples_[*idx];
    if (std::find(copy.styleTags.begin(), copy.styleTags.end(), tag) != copy.styleTags.end())
        return !copy.locked; // already present: no-op
    copy.styleTags.push_back(std::move(tag));
    return commitEdit(*idx, std::move(copy));
}
bool Registry::removeStyleTag(std::string_view id, std::string_view tag) {
    auto idx = indexOf(id);
    if (!idx) return false;
    Example copy = examples_[*idx];
    auto it = std::find(copy.styleTags.begin(), copy.styleTags.end(), tag);
    if (it == copy.styleTags.end()) return false;
    copy.styleTags.erase(it);
    return commitEdit(*idx, std::move(copy));
}
bool Registry::setFeedback(std::string_view id, Feedback feedback, std::string note) {
    auto idx = indexOf(id);
    if (!idx) return false;
    Example copy = examples_[*idx];
    copy.feedback = feedback;
    copy.feedbackNote = std::move(note);
    return commitEdit(*idx, std::move(copy));
}
bool Registry::recordUse(std::string_view id, int day) {
    auto idx = indexOf(id);
    if (!idx) return false;
    Example copy = examples_[*idx];
    copy.usageCount += 1;
    copy.updatedDay = day;
    return commitEdit(*idx, std::move(copy));
}
bool Registry::move(std::string_view id, std::size_t newIndex) {
    auto idx = indexOf(id);
    if (!idx || newIndex >= examples_.size()) return false;
    if (*idx == newIndex) return true;
    pushHistory();
    Example item = examples_[*idx];
    examples_.erase(examples_.begin() + static_cast<std::ptrdiff_t>(*idx));
    examples_.insert(examples_.begin() + static_cast<std::ptrdiff_t>(newIndex),
                     std::move(item));
    return true;
}

int Registry::loadTemplates() {
    std::vector<Example> before = examples_;
    int added = 0;
    for (Example& t : builtinTemplates()) {
        if (indexOf(t.id)) continue;
        normalize(t);
        examples_.push_back(std::move(t));
        ++added;
    }
    if (added > 0) pushSnapshot(std::move(before));
    return added;
}
bool Registry::instantiateTemplate(std::string_view templateId, std::string newId,
                                   std::string name, int day) {
    const Example* src = find(templateId);
    if (!src || !src->isTemplate || indexOf(newId)) return false;
    Example copy = *src;
    copy.id = std::move(newId);
    copy.name = std::move(name);
    copy.isTemplate = false;
    copy.builtin = false;
    copy.locked = false;
    copy.favorite = false;
    copy.rating = 0;
    copy.feedback = Feedback::None;
    copy.feedbackNote.clear();
    copy.usageCount = 0;
    copy.updatedDay = day;
    return add(std::move(copy));
}

// ---- Search / stats ----

std::vector<std::string> Registry::search(const Filter& filter) const {
    std::vector<std::size_t> hits;
    for (std::size_t i = 0; i < examples_.size(); ++i) {
        const Example& e = examples_[i];
        if (filter.favoritesOnly && !e.favorite) continue;
        if (filter.templatesOnly && !e.isTemplate) continue;
        if (filter.builtinOnly && !e.builtin) continue;
        if (filter.situation && e.situation != *filter.situation) continue;
        if (filter.feedback && e.feedback != *filter.feedback) continue;
        if (e.rating < filter.minRating) continue;
        if (e.energy < filter.minEnergy || e.energy > filter.maxEnergy) continue;
        if (!filter.session.empty() && lower(e.session) != lower(filter.session)) continue;
        if (!filter.tag.empty()) {
            bool found = false;
            for (const std::string& tag : e.styleTags)
                if (lower(tag) == lower(filter.tag)) found = true;
            if (!found) continue;
        }
        if (!filter.query.empty()) {
            bool found = containsCi(e.id, filter.query) || containsCi(e.name, filter.query) ||
                         containsCi(e.session, filter.query) ||
                         containsCi(e.description, filter.query) ||
                         containsCi(situationName(e.situation), filter.query) ||
                         containsCi(feedbackName(e.feedback), filter.query) ||
                         containsCi(sourceName(e.source), filter.query);
            if (!found)
                for (const std::string& tag : e.styleTags)
                    if (containsCi(tag, filter.query)) found = true;
            if (!found) continue;
        }
        hits.push_back(i);
    }
    auto keyLess = [&](std::size_t a, std::size_t b) {
        const Example& x = examples_[a];
        const Example& y = examples_[b];
        switch (filter.sort) {
            case SortKey::Registry: return a < b;
            case SortKey::Name: return lower(x.name) < lower(y.name);
            case SortKey::Situation:
                return situationName(x.situation) < situationName(y.situation);
            case SortKey::Rating: return x.rating < y.rating;
            case SortKey::Energy: return x.energy < y.energy;
            case SortKey::Updated: return x.updatedDay < y.updatedDay;
            case SortKey::Usage: return x.usageCount < y.usageCount;
        }
        return a < b;
    };
    std::stable_sort(hits.begin(), hits.end(), [&](std::size_t a, std::size_t b) {
        if (keyLess(a, b)) return filter.ascending;
        if (keyLess(b, a)) return !filter.ascending;
        return a < b; // deterministic registry-order tie-break
    });
    std::vector<std::string> out;
    out.reserve(hits.size());
    for (std::size_t i : hits) out.push_back(examples_[i].id);
    return out;
}
std::vector<std::pair<std::string, int>> Registry::sessions() const {
    std::map<std::string, int> counts;
    for (const Example& e : examples_) counts[e.session] += 1;
    return countSorted(counts);
}
std::vector<std::pair<std::string, int>> Registry::styleTags() const {
    std::map<std::string, int> counts;
    for (const Example& e : examples_)
        for (const std::string& tag : e.styleTags) counts[tag] += 1;
    return countSorted(counts);
}
std::vector<std::pair<std::string, int>> Registry::situations() const {
    std::map<std::string, int> counts;
    for (const Example& e : examples_) counts[situationName(e.situation)] += 1;
    return countSorted(counts);
}
Stats Registry::stats() const {
    Stats s;
    s.total = examples_.size();
    std::set<std::string> sessionSet;
    std::set<std::string> situationSet;
    double ratingSum = 0.0, energySum = 0.0;
    const Example* mostUsed = nullptr;
    const Example* bestRated = nullptr;
    for (const Example& e : examples_) {
        if (e.isTemplate) ++s.templates;
        if (e.favorite) ++s.favorites;
        if (e.rating > 0) { ++s.rated; ratingSum += e.rating; }
        if (e.feedback == Feedback::Accepted) ++s.accepted;
        if (e.feedback == Feedback::Rejected) ++s.rejected;
        if (e.feedback == Feedback::Edited) ++s.edited;
        sessionSet.insert(e.session);
        situationSet.insert(situationName(e.situation));
        energySum += e.energy;
        if (!mostUsed || e.usageCount > mostUsed->usageCount ||
            (e.usageCount == mostUsed->usageCount && e.id < mostUsed->id))
            mostUsed = &e;
        if (e.rating > 0 &&
            (!bestRated || e.rating > bestRated->rating ||
             (e.rating == bestRated->rating && e.confidence > bestRated->confidence) ||
             (e.rating == bestRated->rating && e.confidence == bestRated->confidence &&
              e.id < bestRated->id)))
            bestRated = &e;
    }
    s.sessions = sessionSet.size();
    s.situationsCovered = situationSet.size();
    s.averageRating = s.rated ? ratingSum / static_cast<double>(s.rated) : 0.0;
    s.averageEnergy = s.total ? energySum / static_cast<double>(s.total) : 0.0;
    if (mostUsed) s.mostUsedId = mostUsed->id;
    if (bestRated) s.bestRatedId = bestRated->id;
    return s;
}
std::vector<std::pair<std::string, std::vector<Issue>>> Registry::validateAll() const {
    return validateSet(examples_);
}

// ---- Batch ----

// Batch members share a local pattern: snapshot first, one undo entry
// only when something actually changed.
#define TEACHDATA_BATCH_HEAD                                                   \
    BatchResult result;                                                        \
    std::vector<Example> before = examples_;                                   \
    std::set<std::string> seen;                                                \
    for (const std::string& id : ids) {                                        \
        if (!seen.insert(id).second) continue;                                 \
        Example* e = findMut(id);                                              \
        if (!e) { ++result.missing; continue; }                                \
        if (e->locked) { ++result.skippedLocked; continue; }

#define TEACHDATA_BATCH_TAIL                                                   \
    }                                                                          \
    if (!(examples_ == before)) pushSnapshot(std::move(before));               \
    return result;

BatchResult Registry::batchSetFavorite(const std::vector<std::string>& ids, bool value) {
    TEACHDATA_BATCH_HEAD
        if (e->favorite != value) { e->favorite = value; ++result.changed; }
    TEACHDATA_BATCH_TAIL
}
BatchResult Registry::batchAddStyleTag(const std::vector<std::string>& ids, std::string tag) {
    BatchResult result;
    if (!slugOk(tag, 32, false)) { result.missing = static_cast<int>(ids.size()); return result; }
    std::vector<Example> before = examples_;
    std::set<std::string> seen;
    for (const std::string& id : ids) {
        if (!seen.insert(id).second) continue;
        Example* e = findMut(id);
        if (!e) { ++result.missing; continue; }
        if (e->locked) { ++result.skippedLocked; continue; }
        if (std::find(e->styleTags.begin(), e->styleTags.end(), tag) == e->styleTags.end() &&
            e->styleTags.size() < 16) {
            e->styleTags.push_back(tag);
            ++result.changed;
        }
    }
    if (!(examples_ == before)) pushSnapshot(std::move(before));
    return result;
}
BatchResult Registry::batchRemoveStyleTag(const std::vector<std::string>& ids,
                                          std::string_view tag) {
    TEACHDATA_BATCH_HEAD
        auto it = std::find(e->styleTags.begin(), e->styleTags.end(), tag);
        if (it != e->styleTags.end()) { e->styleTags.erase(it); ++result.changed; }
    TEACHDATA_BATCH_TAIL
}
BatchResult Registry::batchMoveSession(const std::vector<std::string>& ids,
                                       std::string session) {
    BatchResult result;
    if (session.empty() || session.size() > 48 || !noControl(session)) {
        result.missing = static_cast<int>(ids.size());
        return result;
    }
    std::vector<Example> before = examples_;
    std::set<std::string> seen;
    for (const std::string& id : ids) {
        if (!seen.insert(id).second) continue;
        Example* e = findMut(id);
        if (!e) { ++result.missing; continue; }
        if (e->locked) { ++result.skippedLocked; continue; }
        if (e->session != session) { e->session = session; ++result.changed; }
    }
    if (!(examples_ == before)) pushSnapshot(std::move(before));
    return result;
}
BatchResult Registry::batchSetRating(const std::vector<std::string>& ids, int rating) {
    BatchResult result;
    if (rating < 0 || rating > 5) { result.missing = static_cast<int>(ids.size()); return result; }
    std::vector<Example> before = examples_;
    std::set<std::string> seen;
    for (const std::string& id : ids) {
        if (!seen.insert(id).second) continue;
        Example* e = findMut(id);
        if (!e) { ++result.missing; continue; }
        if (e->locked) { ++result.skippedLocked; continue; }
        if (e->rating != rating) { e->rating = rating; ++result.changed; }
    }
    if (!(examples_ == before)) pushSnapshot(std::move(before));
    return result;
}
BatchResult Registry::batchPrefixName(const std::vector<std::string>& ids,
                                      std::string_view prefix) {
    BatchResult result;
    if (prefix.empty() || !noControl(prefix)) {
        result.missing = static_cast<int>(ids.size());
        return result;
    }
    std::vector<Example> before = examples_;
    std::set<std::string> seen;
    for (const std::string& id : ids) {
        if (!seen.insert(id).second) continue;
        Example* e = findMut(id);
        if (!e) { ++result.missing; continue; }
        if (e->locked) { ++result.skippedLocked; continue; }
        if (e->name.rfind(prefix, 0) == 0) continue; // already prefixed
        if (e->name.size() + prefix.size() > 80) continue;
        e->name = std::string(prefix) + e->name;
        ++result.changed;
    }
    if (!(examples_ == before)) pushSnapshot(std::move(before));
    return result;
}
BatchResult Registry::batchDelete(const std::vector<std::string>& ids) {
    BatchResult result;
    std::vector<Example> before = examples_;
    std::set<std::string> seen;
    for (const std::string& id : ids) {
        if (!seen.insert(id).second) continue;
        auto idx = indexOf(id);
        if (!idx) { ++result.missing; continue; }
        if (examples_[*idx].locked) { ++result.skippedLocked; continue; }
        examples_.erase(examples_.begin() + static_cast<std::ptrdiff_t>(*idx));
        ++result.changed;
    }
    if (!(examples_ == before)) pushSnapshot(std::move(before));
    return result;
}
#undef TEACHDATA_BATCH_HEAD
#undef TEACHDATA_BATCH_TAIL

// ---- Report ----

std::string Registry::report(ReportFormat format, const Filter& filter) const {
    const std::vector<std::string> order = search(filter);
    auto tagsJoined = [](const Example& e) {
        std::string out;
        for (std::size_t i = 0; i < e.styleTags.size(); ++i) {
            if (i) out += ';';
            out += e.styleTags[i];
        }
        return out;
    };
    std::string out;
    if (format == ReportFormat::Csv) {
        out += "id,name,session,situation,styleTags,energy,intensity,movement,tempoBpm,"
               "rating,feedback,source,favorite,template,updatedDay,usageCount\n";
        for (const std::string& id : order) {
            const Example& e = *find(id);
            out += csvField(e.id) + "," + csvField(e.name) + "," + csvField(e.session) + "," +
                   situationName(e.situation) + "," + csvField(tagsJoined(e)) + "," +
                   fmt3(e.energy) + "," + fmt3(e.intensity) + "," + fmt3(e.movement) + "," +
                   std::to_string(e.tempoBpm) + "," + std::to_string(e.rating) + "," +
                   feedbackName(e.feedback) + "," + sourceName(e.source) + "," +
                   (e.favorite ? "1" : "0") + "," + (e.isTemplate ? "1" : "0") + "," +
                   std::to_string(e.updatedDay) + "," + std::to_string(e.usageCount) + "\n";
        }
        return out;
    }
    if (format == ReportFormat::Markdown) {
        out += "| id | name | session | situation | rating | feedback | energy |\n";
        out += "| --- | --- | --- | --- | --- | --- | --- |\n";
        for (const std::string& id : order) {
            const Example& e = *find(id);
            out += "| " + mdField(e.id) + " | " + mdField(e.name) + " | " +
                   mdField(e.session) + " | " + situationName(e.situation) + " | " +
                   std::to_string(e.rating) + " | " + feedbackName(e.feedback) + " | " +
                   fmt3(e.energy) + " |\n";
        }
        return out;
    }
    out += "Teach/Director examples: " + std::to_string(order.size()) + "\n";
    for (const std::string& id : order) {
        const Example& e = *find(id);
        out += e.id + " | " + e.name + " | " + e.session + " | " +
               situationName(e.situation) + " | rating " + std::to_string(e.rating) +
               "/5 | " + feedbackName(e.feedback) + " | energy " + fmt3(e.energy) + "\n";
    }
    return out;
}

// ---- Codec / import-export ----

std::string Registry::encodeExamples(const std::vector<Example>& examples) {
    std::string body = "LUMEN-TEACHDATA/1\n";
    for (const Example& e : examples) {
        body += escapeField(e.id) + "|" + escapeField(e.name) + "|" +
                escapeField(e.session) + "|" + escapeField(e.description) + "|" +
                situationName(e.situation) + "|" + joinList(e.styleTags) + "|" +
                joinList(e.palette) + "|" + fmt3(e.energy) + "|" + fmt3(e.intensity) +
                "|" + fmt3(e.movement) + "|" + fmt3(e.confidence) + "|" +
                std::to_string(e.tempoBpm) + "|" + std::to_string(e.rating) + "|" +
                feedbackName(e.feedback) + "|" + escapeField(e.feedbackNote) + "|" +
                sourceName(e.source) + "|" + (e.favorite ? "1" : "0") + "|" +
                (e.locked ? "1" : "0") + "|" + (e.isTemplate ? "1" : "0") + "|" +
                (e.builtin ? "1" : "0") + "|" + std::to_string(e.updatedDay) + "|" +
                std::to_string(e.usageCount) + "\n";
    }
    return body + checksumLine(body);
}
std::string Registry::encode() const { return encodeExamples(examples_); }

std::optional<std::vector<Example>> Registry::parseProfile(std::string_view text) {
    if (text.empty() || text.back() != '\n') return std::nullopt;
    std::vector<std::string_view> lines = split(text.substr(0, text.size() - 1), '\n');
    if (lines.size() < 2 || lines[0] != "LUMEN-TEACHDATA/1") return std::nullopt;
    const std::string_view last = lines.back();
    if (last.rfind("checksum=", 0) != 0) return std::nullopt;
    const std::size_t bodyLen = text.size() - (last.size() + 1);
    if (checksumLine(text.substr(0, bodyLen)) != std::string(last) + "\n")
        return std::nullopt;
    std::vector<Example> out;
    std::set<std::string> seen;
    for (std::size_t li = 1; li + 1 < lines.size(); ++li) {
        std::vector<std::string_view> f = split(lines[li], '|');
        if (f.size() != 22) return std::nullopt;
        Example e;
        auto str = [&](std::size_t i, std::string& dst) {
            auto v = unescapeField(f[i]);
            if (!v) return false;
            dst = *v;
            return true;
        };
        if (!str(0, e.id) || !str(1, e.name) || !str(2, e.session) ||
            !str(3, e.description) || !str(14, e.feedbackNote))
            return std::nullopt;
        auto situation = parseSituation(f[4]);
        auto tags = parseList(f[5]);
        auto palette = parseList(f[6]);
        auto energy = parseDouble(f[7]);
        auto intensity = parseDouble(f[8]);
        auto movement = parseDouble(f[9]);
        auto confidence = parseDouble(f[10]);
        auto tempo = parseInt(f[11]);
        auto rating = parseInt(f[12]);
        auto feedback = parseFeedback(f[13]);
        auto source = parseSource(f[15]);
        auto day = parseInt(f[20]);
        auto usage = parseInt(f[21]);
        if (!situation || !tags || !palette || !energy || !intensity || !movement ||
            !confidence || !tempo || !rating || !feedback || !source || !day || !usage)
            return std::nullopt;
        auto flag = [&](std::size_t i, bool& dst) {
            if (f[i] == "0") { dst = false; return true; }
            if (f[i] == "1") { dst = true; return true; }
            return false;
        };
        if (!flag(16, e.favorite) || !flag(17, e.locked) || !flag(18, e.isTemplate) ||
            !flag(19, e.builtin))
            return std::nullopt;
        e.situation = *situation;
        e.styleTags = *tags;
        e.palette = *palette;
        e.energy = *energy; e.intensity = *intensity;
        e.movement = *movement; e.confidence = *confidence;
        e.tempoBpm = static_cast<int>(*tempo);
        e.rating = static_cast<int>(*rating);
        e.feedback = *feedback;
        e.source = *source;
        e.updatedDay = static_cast<int>(*day);
        e.usageCount = static_cast<int>(*usage);
        normalize(e);
        if (!validExample(e) || !seen.insert(e.id).second) return std::nullopt;
        out.push_back(std::move(e));
    }
    return out;
}
bool Registry::decode(std::string_view text) {
    auto parsed = parseProfile(text);
    if (!parsed) return false;
    examples_ = std::move(*parsed);
    undo_.clear();
    redo_.clear();
    teach_ = TeachStats{};
    return true;
}
std::string Registry::exportText(const std::vector<std::string>& ids) const {
    if (ids.empty()) return encode();
    std::vector<Example> selected;
    std::set<std::string> seen;
    for (const std::string& id : ids) {
        if (!seen.insert(id).second) continue;
        if (const Example* e = find(id)) selected.push_back(*e);
    }
    return encodeExamples(selected);
}
ImportResult Registry::importText(std::string_view text, MergePolicy policy) {
    ImportResult result;
    auto parsed = parseProfile(text);
    if (!parsed) { result.invalid = 1; return result; }
    std::vector<Example> before = examples_;
    for (Example incoming : *parsed) {
        auto idx = indexOf(incoming.id);
        if (!idx) {
            examples_.push_back(std::move(incoming));
            ++result.added;
            continue;
        }
        switch (policy) {
            case MergePolicy::SkipExisting:
                ++result.skipped;
                break;
            case MergePolicy::ReplaceExisting:
                if (examples_[*idx].locked) { ++result.skipped; break; }
                examples_[*idx] = std::move(incoming);
                ++result.replaced;
                break;
            case MergePolicy::RenameIncoming: {
                std::string base = incoming.id;
                for (int n = 2;; ++n) {
                    std::string suffix = "-" + std::to_string(n);
                    std::string candidate =
                        base.substr(0, 64 - suffix.size()) + suffix;
                    if (!indexOf(candidate)) { incoming.id = candidate; break; }
                }
                examples_.push_back(std::move(incoming));
                ++result.renamed;
                break;
            }
        }
    }
    if (!(examples_ == before)) pushSnapshot(std::move(before));
    return result;
}

// ---- A11y / undo / AI ----

std::vector<A11yNode> Registry::a11yNodes() const {
    std::vector<A11yNode> out;
    for (const Example& e : examples_) {
        A11yNode node;
        node.id = e.id;
        node.label = e.name;
        node.role = e.isTemplate ? "teach-template" : "teach-example";
        node.description = situationName(e.situation) + ", rating " +
                           std::to_string(e.rating) + "/5, " + feedbackName(e.feedback);
        node.focusable = true;
        node.selected = e.favorite;
        out.push_back(std::move(node));
    }
    return out;
}
std::string Registry::announce(std::string_view id) const {
    const Example* e = find(id);
    if (!e) return "Teach example not found";
    return e->name + ", session " + e->session + ", situation " +
           situationName(e->situation) + ", rating " + std::to_string(e->rating) +
           "/5, feedback " + feedbackName(e->feedback);
}
bool Registry::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(examples_);
    examples_ = std::move(undo_.back());
    undo_.pop_back();
    return true;
}
bool Registry::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(examples_);
    examples_ = std::move(redo_.back());
    redo_.pop_back();
    return true;
}

Intent Registry::proposeApply(std::string_view id) const {
    Intent intent;
    const Example* e = find(id);
    if (!e) {
        intent.explanation = "Teach example not found; preview only, no output.";
        return intent;
    }
    intent.exampleId = e->id;
    double confidence = 0.35 + 0.10 * e->rating + 0.20 * e->confidence;
    if (e->feedback == Feedback::Accepted) confidence += 0.15;
    if (e->feedback == Feedback::Edited) confidence += 0.05;
    if (e->feedback == Feedback::Rejected) confidence -= 0.25;
    intent.confidence = quantize(std::clamp(confidence, 0.0, 1.0));
    intent.valid = e->feedback != Feedback::Rejected;
    intent.explanation =
        "Preview teach example '" + e->name + "' (" + situationName(e->situation) +
        ", rating " + std::to_string(e->rating) + "/5, " + feedbackName(e->feedback) +
        "); physical output blocked in demo mode.";
    return intent;
}
Intent Registry::proposeForSituation(Situation situation, int minRating) const {
    const Example* best = nullptr;
    for (const Example& e : examples_) {
        if (e.situation != situation || e.feedback == Feedback::Rejected) continue;
        if (e.rating < minRating) continue;
        if (!best || e.rating > best->rating ||
            (e.rating == best->rating && e.confidence > best->confidence) ||
            (e.rating == best->rating && e.confidence == best->confidence &&
             e.usageCount > best->usageCount) ||
            (e.rating == best->rating && e.confidence == best->confidence &&
             e.usageCount == best->usageCount && e.id < best->id))
            best = &e;
    }
    if (!best) {
        Intent intent;
        intent.explanation = "No teach example for situation " + situationName(situation) +
                             "; preview only, no output.";
        return intent;
    }
    return proposeApply(best->id);
}
Intent Registry::applyIntent(std::string_view id, int day) {
    Intent intent = proposeApply(id);
    if (!intent.valid) return intent; // rejected/missing: no mutation
    const Example* e = find(id);
    if (e->locked) {
        intent.valid = false;
        intent.explanation =
            "Apply refused: teach example '" + e->name +
            "' is locked; preview only, physical output blocked in demo mode.";
        return intent;
    }
    if (!recordUse(id, day)) {
        intent.valid = false;
        intent.explanation =
            "Apply refused: day out of range for teach example '" + e->name +
            "'; no mutation, physical output blocked in demo mode.";
        return intent;
    }
    intent.explanation =
        "Applied validated undoable intent for teach example '" + e->name +
        "' (" + situationName(e->situation) + ", rating " +
        std::to_string(e->rating) + "/5): usage recorded, physical output "
        "blocked in demo mode, output enable still required.";
    return intent;
}
std::string Registry::explainIntent(std::string_view id) const {
    const Intent intent = proposeApply(id);
    if (!find(id)) return intent.explanation;
    // Confidence as a fixed 3-decimal value (quantized in proposeApply).
    const int milli = static_cast<int>(intent.confidence * 1000.0 + 0.5);
    std::string conf = std::to_string(milli / 1000) + ".";
    const std::string frac = std::to_string(milli % 1000);
    conf += std::string(3 - frac.size(), '0') + frac;
    return announce(id) + "; intent " +
           (intent.valid ? "valid" : "invalid") + ", confidence " + conf +
           ", requires output enable, physical output blocked in demo mode; "
           "Teach counters accepted " + std::to_string(teach_.accepted) +
           ", rejected " + std::to_string(teach_.rejected) + ", edited " +
           std::to_string(teach_.edited) + ".";
}
bool Registry::teach(std::string_view id, bool accepted, bool edited) {
    auto idx = indexOf(id);
    if (!idx || examples_[*idx].locked) return false;
    const Feedback feedback = edited ? Feedback::Edited
                                     : (accepted ? Feedback::Accepted : Feedback::Rejected);
    if (!setFeedback(id, feedback, examples_[*idx].feedback == Feedback::None
                                       ? ""
                                       : examples_[*idx].feedbackNote))
        return false;
    if (edited) ++teach_.edited;
    else if (accepted) ++teach_.accepted;
    else ++teach_.rejected;
    return true;
}

} // namespace lumen::teachdata

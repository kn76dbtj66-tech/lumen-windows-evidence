// S03.91 showdata — deterministic show-file data model (Nova). Model only.
#include "lumen/showdata/showdata.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <set>

namespace lumen::showdata {
namespace {

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool hasControl(const std::string& s) {
    for (unsigned char c : s) if (c < 0x20 || c == 0x7f) return true;
    return false;
}
bool containsCi(const std::string& hay, const std::string& needle) {
    return lower(hay).find(lower(needle)) != std::string::npos;
}

std::string escapeField(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '|') out += "\\|";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else out += c;
    }
    return out;
}
// Split on unescaped '|', unescaping fields; nullopt on a bad escape.
std::optional<std::vector<std::string>> splitEscaped(const std::string& line) {
    std::vector<std::string> fields;
    std::string cur;
    for (std::size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (c == '\\') {
            if (++i >= line.size()) return std::nullopt;
            char e = line[i];
            if (e == '\\') cur += '\\';
            else if (e == '|') cur += '|';
            else if (e == 'n') cur += '\n';
            else if (e == 'r') cur += '\r';
            else return std::nullopt;
        } else if (c == '|') {
            fields.push_back(cur);
            cur.clear();
        } else cur += c;
    }
    fields.push_back(cur);
    return fields;
}

bool parseI64(const std::string& s, std::int64_t& out) {
    if (s.empty()) return false;
    std::size_t i = (s[0] == '-') ? 1 : 0;
    if (i == s.size()) return false;
    std::int64_t v = 0;
    for (; i < s.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
        int d = s[i] - '0';
        if (v > (INT64_MAX - d) / 10) return false;
        v = v * 10 + d;
    }
    out = (s[0] == '-') ? -v : v;
    return true;
}
bool parseInt(const std::string& s, int& out) {
    std::int64_t v = 0;
    if (!parseI64(s, v) || v < INT32_MIN || v > INT32_MAX) return false;
    out = static_cast<int>(v);
    return true;
}
bool parseBool(const std::string& s, bool& out) {
    if (s == "0") { out = false; return true; }
    if (s == "1") { out = true; return true; }
    return false;
}
std::string hex32(std::uint32_t v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%08x", v);
    return buf;
}

std::string profileLines(const Profile& p) {
    std::string s = "P|" + escapeField(p.id) + "|" + escapeField(p.title) + "|" +
        escapeField(p.author) + "|" + escapeField(p.venue) + "|" + categoryName(p.category) +
        "|" + std::to_string(p.schemaVersion) + "|" + std::to_string(p.createdMin) + "|" +
        std::to_string(p.modifiedMin) + "|" + std::to_string(p.fixtureCount) + "|" +
        std::to_string(p.universeCount) + "|" + std::to_string(p.cueCount) + "|" +
        std::to_string(p.sizeBytes) + "|" + std::to_string(p.ratingTenths) + "|" +
        (p.favorite ? "1" : "0") + "|" + (p.locked ? "1" : "0") + "|" +
        (p.isTemplate ? "1" : "0") + "\n";
    for (const auto& t : p.tags) s += "T|" + escapeField(t) + "\n";
    for (const auto& r : p.presets)
        s += "R|" + escapeField(r.id) + "|" + escapeField(r.name) + "|" +
             presetKindName(r.kind) + "|" + std::to_string(r.fixtureCount) + "|" +
             std::to_string(r.valueCount) + "\n";
    return s;
}
std::string withChecksum(const std::string& payload) {
    return payload + "C|" + hex32(checksum(payload)) + "\n";
}

struct Parsed {
    Corruption corruption = Corruption::Ok;
    bool bundle = false;
    std::vector<Profile> profiles;
};

Parsed parseBlob(const std::string& blob) {
    Parsed out;
    if (blob.empty()) { out.corruption = Corruption::Empty; return out; }
    std::vector<std::string> lines;
    std::size_t pos = 0;
    while (pos <= blob.size()) {
        std::size_t nl = blob.find('\n', pos);
        if (nl == std::string::npos) { lines.push_back(blob.substr(pos)); break; }
        lines.push_back(blob.substr(pos, nl - pos));
        pos = nl + 1;
        if (pos == blob.size()) break; // single trailing newline
    }
    if (lines.empty() || lines[0].empty()) { out.corruption = Corruption::BadMagic; return out; }
    if (lines[0] == "LSF1") out.bundle = false;
    else if (lines[0] == "LSB1") out.bundle = true;
    else if (lines[0].rfind("LSF", 0) == 0 || lines[0].rfind("LSB", 0) == 0) {
        out.corruption = Corruption::UnsupportedSchema; return out;
    } else { out.corruption = Corruption::BadMagic; return out; }

    for (std::size_t i = 1; i + 1 < lines.size(); ++i)
        if (lines[i].rfind("C|", 0) == 0) { out.corruption = Corruption::TrailingData; return out; }
    if (lines.size() < 2 || lines.back().rfind("C|", 0) != 0) {
        out.corruption = Corruption::Truncated; return out;
    }
    const std::string& trailer = lines.back();
    if (trailer.size() != 10) { out.corruption = Corruption::MalformedLine; return out; }
    std::uint32_t want = 0;
    for (std::size_t i = 2; i < trailer.size(); ++i) {
        char c = trailer[i];
        want <<= 4;
        if (c >= '0' && c <= '9') want |= static_cast<std::uint32_t>(c - '0');
        else if (c >= 'a' && c <= 'f') want |= static_cast<std::uint32_t>(c - 'a' + 10);
        else { out.corruption = Corruption::MalformedLine; return out; }
    }
    std::size_t payloadLen = blob.size() - trailer.size() - 1; // trailer + its newline
    if (blob.back() != '\n') payloadLen = blob.size() - trailer.size();
    if (checksum(blob.substr(0, payloadLen)) != want) {
        out.corruption = Corruption::ChecksumMismatch; return out;
    }

    std::set<std::string> seenIds;
    for (std::size_t i = 1; i + 1 < lines.size(); ++i) {
        auto f = splitEscaped(lines[i]);
        if (!f || f->empty()) { out.corruption = Corruption::MalformedLine; return out; }
        const std::string& tag = (*f)[0];
        if (tag == "P") {
            if (f->size() != 17) { out.corruption = Corruption::MalformedLine; return out; }
            Profile p;
            p.id = (*f)[1]; p.title = (*f)[2]; p.author = (*f)[3]; p.venue = (*f)[4];
            auto cat = parseCategory((*f)[5]);
            if (!cat) { out.corruption = Corruption::UnknownEnum; return out; }
            p.category = *cat;
            if (!parseInt((*f)[6], p.schemaVersion) ||
                !parseI64((*f)[7], p.createdMin) || !parseI64((*f)[8], p.modifiedMin) ||
                !parseInt((*f)[9], p.fixtureCount) || !parseInt((*f)[10], p.universeCount) ||
                !parseInt((*f)[11], p.cueCount) || !parseI64((*f)[12], p.sizeBytes) ||
                !parseInt((*f)[13], p.ratingTenths) || !parseBool((*f)[14], p.favorite) ||
                !parseBool((*f)[15], p.locked) || !parseBool((*f)[16], p.isTemplate)) {
                out.corruption = Corruption::BadNumber; return out;
            }
            if (p.schemaVersion != kSchemaVersion) {
                out.corruption = Corruption::UnsupportedSchema; return out;
            }
            if (!seenIds.insert(lower(p.id)).second) {
                out.corruption = Corruption::DuplicateId; return out;
            }
            out.profiles.push_back(p);
        } else if (tag == "T") {
            if (out.profiles.empty() || f->size() != 2) {
                out.corruption = Corruption::MalformedLine; return out;
            }
            out.profiles.back().tags.push_back((*f)[1]);
        } else if (tag == "R") {
            if (out.profiles.empty() || f->size() != 6) {
                out.corruption = Corruption::MalformedLine; return out;
            }
            Preset r;
            r.id = (*f)[1]; r.name = (*f)[2];
            auto kind = parsePresetKind((*f)[3]);
            if (!kind) { out.corruption = Corruption::UnknownEnum; return out; }
            r.kind = *kind;
            if (!parseInt((*f)[4], r.fixtureCount) || !parseInt((*f)[5], r.valueCount)) {
                out.corruption = Corruption::BadNumber; return out;
            }
            out.profiles.back().presets.push_back(r);
        } else { out.corruption = Corruption::MalformedLine; return out; }
    }
    if (!out.bundle && out.profiles.size() != 1) {
        out.corruption = Corruption::MalformedLine; return out;
    }
    for (const auto& p : out.profiles)
        if (!validate(p).ok()) { out.corruption = Corruption::OutOfRange; return out; }
    return out;
}

Profile makeProfile(std::string id, std::string title, Category cat, bool templ,
                    int fixtures, int universes, int cues, int rating,
                    std::vector<std::string> tags, std::vector<Preset> presets,
                    std::int64_t created) {
    Profile p;
    p.id = std::move(id); p.title = std::move(title); p.author = "Claudio Studio";
    p.venue = templ ? "" : "Main Stage"; p.category = cat; p.isTemplate = templ;
    p.createdMin = created; p.modifiedMin = created + 1440;
    p.fixtureCount = fixtures; p.universeCount = universes; p.cueCount = cues;
    p.sizeBytes = 200000 + static_cast<std::int64_t>(cues) * 4096 +
                  static_cast<std::int64_t>(presets.size()) * 8192;
    p.ratingTenths = rating; p.tags = std::move(tags); p.presets = std::move(presets);
    return p;
}
Preset makePreset(std::string id, std::string name, PresetKind kind, int fixtures) {
    Preset r;
    r.id = std::move(id); r.name = std::move(name); r.kind = kind;
    r.fixtureCount = fixtures; r.valueCount = fixtures * 12;
    return r;
}

} // namespace

std::size_t Report::count(Severity s) const {
    return static_cast<std::size_t>(std::count_if(
        issues.begin(), issues.end(), [s](const IssueRecord& r) { return r.severity == s; }));
}
bool Report::ok() const { return count(Severity::Error) == 0 && count(Severity::Fatal) == 0; }
bool Report::fatal() const { return count(Severity::Fatal) > 0; }
int Report::score() const {
    int s = 100 - 25 * static_cast<int>(count(Severity::Fatal)) -
            10 * static_cast<int>(count(Severity::Error)) -
            3 * static_cast<int>(count(Severity::Warning)) -
            static_cast<int>(count(Severity::Info));
    return s < 0 ? 0 : s;
}
bool Report::has(Issue i) const {
    return std::any_of(issues.begin(), issues.end(),
                       [i](const IssueRecord& r) { return r.issue == i; });
}
double Stats::averageRating() const {
    return profiles == 0 ? 0.0 : ratingSumTenths / (10.0 * static_cast<double>(profiles));
}

std::string categoryName(Category c) {
    switch (c) {
        case Category::Concert: return "concert";
        case Category::Theatre: return "theatre";
        case Category::Touring: return "touring";
        case Category::Corporate: return "corporate";
        case Category::Festival: return "festival";
        case Category::Club: return "club";
        case Category::Broadcast: return "broadcast";
        case Category::Other: return "other";
    }
    return "other";
}
std::optional<Category> parseCategory(const std::string& s) {
    const std::string v = lower(s);
    for (std::size_t i = 0; i < kCategoryCount; ++i) {
        auto c = static_cast<Category>(i);
        if (categoryName(c) == v) return c;
    }
    return std::nullopt;
}
std::string presetKindName(PresetKind k) {
    switch (k) {
        case PresetKind::All: return "all";
        case PresetKind::Dimmer: return "dimmer";
        case PresetKind::Position: return "position";
        case PresetKind::Color: return "color";
        case PresetKind::Beam: return "beam";
        case PresetKind::Fx: return "fx";
    }
    return "all";
}
std::optional<PresetKind> parsePresetKind(const std::string& s) {
    const std::string v = lower(s);
    for (int i = 0; i <= static_cast<int>(PresetKind::Fx); ++i) {
        auto k = static_cast<PresetKind>(i);
        if (presetKindName(k) == v) return k;
    }
    return std::nullopt;
}
std::string issueName(Issue i) {
    switch (i) {
        case Issue::None: return "none";
        case Issue::EmptyTitle: return "empty-title";
        case Issue::TitleTooLong: return "title-too-long";
        case Issue::BadId: return "bad-id";
        case Issue::BadSchema: return "bad-schema";
        case Issue::AuthorTooLong: return "author-too-long";
        case Issue::VenueTooLong: return "venue-too-long";
        case Issue::ControlChars: return "control-chars";
        case Issue::TimeOrder: return "time-order";
        case Issue::NegativeTime: return "negative-time";
        case Issue::FixturesOutOfRange: return "fixtures-out-of-range";
        case Issue::UniversesOutOfRange: return "universes-out-of-range";
        case Issue::CuesOutOfRange: return "cues-out-of-range";
        case Issue::SizeOutOfRange: return "size-out-of-range";
        case Issue::RatingOutOfRange: return "rating-out-of-range";
        case Issue::TooManyTags: return "too-many-tags";
        case Issue::BadTag: return "bad-tag";
        case Issue::DuplicateTag: return "duplicate-tag";
        case Issue::TooManyPresets: return "too-many-presets";
        case Issue::DuplicatePresetId: return "duplicate-preset-id";
        case Issue::BadPresetId: return "bad-preset-id";
        case Issue::EmptyPresetName: return "empty-preset-name";
        case Issue::PresetNameTooLong: return "preset-name-too-long";
        case Issue::PresetFixturesOutOfRange: return "preset-fixtures-out-of-range";
        case Issue::PresetValuesOutOfRange: return "preset-values-out-of-range";
        case Issue::TemplateWithCues: return "template-with-cues";
        case Issue::NoPresets: return "no-presets";
        case Issue::DuplicateProfileId: return "duplicate-profile-id";
    }
    return "none";
}
std::string corruptionName(Corruption c) {
    switch (c) {
        case Corruption::Ok: return "ok";
        case Corruption::Empty: return "empty";
        case Corruption::BadMagic: return "bad-magic";
        case Corruption::UnsupportedSchema: return "unsupported-schema";
        case Corruption::Truncated: return "truncated";
        case Corruption::ChecksumMismatch: return "checksum-mismatch";
        case Corruption::MalformedLine: return "malformed-line";
        case Corruption::UnknownEnum: return "unknown-enum";
        case Corruption::BadNumber: return "bad-number";
        case Corruption::OutOfRange: return "out-of-range";
        case Corruption::DuplicateId: return "duplicate-id";
        case Corruption::TrailingData: return "trailing-data";
    }
    return "ok";
}
std::string severityName(Severity s) {
    switch (s) {
        case Severity::Info: return "info";
        case Severity::Warning: return "warning";
        case Severity::Error: return "error";
        case Severity::Fatal: return "fatal";
    }
    return "info";
}

bool validId(const std::string& id) {
    if (id.empty() || id.size() > kMaxIdLen) return false;
    if (!std::isalnum(static_cast<unsigned char>(id[0]))) return false;
    for (char c : id)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_') return false;
    return true;
}
bool hasTag(const Profile& p, const std::string& tag) {
    return std::any_of(p.tags.begin(), p.tags.end(),
                       [&](const std::string& t) { return lower(t) == lower(tag); });
}
const Preset* findPreset(const Profile& p, const std::string& id) {
    for (const auto& r : p.presets) if (lower(r.id) == lower(id)) return &r;
    return nullptr;
}

Report validate(const Profile& p) {
    Report rep;
    auto add = [&](Issue i, Severity s, std::string subject = "") {
        rep.issues.push_back({i, s, std::move(subject), issueName(i)});
    };
    if (p.title.empty()) add(Issue::EmptyTitle, Severity::Error);
    if (p.title.size() > kMaxTitleLen) add(Issue::TitleTooLong, Severity::Error);
    if (!validId(p.id)) add(Issue::BadId, Severity::Error, p.id);
    if (p.schemaVersion != kSchemaVersion) add(Issue::BadSchema, Severity::Fatal);
    if (p.author.size() > kMaxNameLen) add(Issue::AuthorTooLong, Severity::Error);
    if (p.venue.size() > kMaxNameLen) add(Issue::VenueTooLong, Severity::Error);
    if (hasControl(p.title) || hasControl(p.author) || hasControl(p.venue))
        add(Issue::ControlChars, Severity::Error);
    if (p.createdMin < 0 || p.modifiedMin < 0) add(Issue::NegativeTime, Severity::Error);
    if (p.modifiedMin < p.createdMin) add(Issue::TimeOrder, Severity::Error);
    if (p.fixtureCount < 0 || p.fixtureCount > 10000) add(Issue::FixturesOutOfRange, Severity::Error);
    if (p.universeCount < 0 || p.universeCount > 256) add(Issue::UniversesOutOfRange, Severity::Error);
    if (p.cueCount < 0 || p.cueCount > 100000) add(Issue::CuesOutOfRange, Severity::Error);
    if (p.sizeBytes < 0 || p.sizeBytes >= (std::int64_t{1} << 31))
        add(Issue::SizeOutOfRange, Severity::Error);
    if (p.ratingTenths < 0 || p.ratingTenths > 50) add(Issue::RatingOutOfRange, Severity::Error);
    if (p.tags.size() > kMaxTags) add(Issue::TooManyTags, Severity::Error);
    std::set<std::string> seenTags;
    for (const auto& t : p.tags) {
        if (t.empty() || t.size() > kMaxTagLen || hasControl(t) ||
            t.find_first_of(" \t|") != std::string::npos)
            add(Issue::BadTag, Severity::Error, t);
        if (!seenTags.insert(lower(t)).second) add(Issue::DuplicateTag, Severity::Error, t);
    }
    if (p.presets.size() > kMaxPresets) add(Issue::TooManyPresets, Severity::Error);
    if (p.presets.empty()) add(Issue::NoPresets, Severity::Warning);
    if (p.isTemplate && p.cueCount > 0) add(Issue::TemplateWithCues, Severity::Warning);
    std::set<std::string> seenPresets;
    for (const auto& r : p.presets) {
        if (!validId(r.id)) add(Issue::BadPresetId, Severity::Error, r.id);
        if (!seenPresets.insert(lower(r.id)).second)
            add(Issue::DuplicatePresetId, Severity::Error, r.id);
        if (r.name.empty()) add(Issue::EmptyPresetName, Severity::Error, r.id);
        if (r.name.size() > kMaxNameLen) add(Issue::PresetNameTooLong, Severity::Error, r.id);
        if (hasControl(r.name)) add(Issue::ControlChars, Severity::Error, r.id);
        if (r.fixtureCount < 0 || r.fixtureCount > 10000)
            add(Issue::PresetFixturesOutOfRange, Severity::Error, r.id);
        else if (p.fixtureCount > 0 && r.fixtureCount > p.fixtureCount)
            add(Issue::PresetFixturesOutOfRange, Severity::Warning, r.id);
        if (r.valueCount < 0 || r.valueCount > 1000000)
            add(Issue::PresetValuesOutOfRange, Severity::Error, r.id);
    }
    return rep;
}

bool matchesQuery(const Profile& p, const Query& q) {
    if (!q.text.empty() && !containsCi(p.id, q.text) && !containsCi(p.title, q.text) &&
        !containsCi(p.author, q.text) && !containsCi(p.venue, q.text) &&
        std::none_of(p.tags.begin(), p.tags.end(),
                     [&](const std::string& t) { return containsCi(t, q.text); }))
        return false;
    if (q.category && p.category != *q.category) return false;
    if (!q.tag.empty() && !hasTag(p, q.tag)) return false;
    if (q.favoritesOnly && !p.favorite) return false;
    if (q.templatesOnly && !p.isTemplate) return false;
    if (q.showsOnly && p.isTemplate) return false;
    if (q.unlockedOnly && p.locked) return false;
    if (p.fixtureCount < q.minFixtures) return false;
    if (p.ratingTenths < q.minRatingTenths) return false;
    if (q.maxSizeBytes >= 0 && p.sizeBytes > q.maxSizeBytes) return false;
    return true;
}

AddResult Registry::add(const Profile& p) {
    if (profiles_.size() >= kMaxProfiles) return AddResult::Full;
    if (contains(p.id)) return AddResult::DuplicateId;
    if (!validate(p).ok()) return AddResult::Invalid;
    profiles_.push_back(p);
    return AddResult::Added;
}
bool Registry::remove(const std::string& id) {
    auto it = std::find_if(profiles_.begin(), profiles_.end(),
                           [&](const Profile& p) { return lower(p.id) == lower(id); });
    if (it == profiles_.end() || it->locked) return false; // locked profiles are protected
    profiles_.erase(it);
    return true;
}
const Profile* Registry::find(const std::string& id) const {
    for (const auto& p : profiles_) if (lower(p.id) == lower(id)) return &p;
    return nullptr;
}

namespace {
bool validCloneArgs(const std::string& newId, const std::string& newTitle, std::int64_t now) {
    return validId(newId) && !newTitle.empty() && newTitle.size() <= kMaxTitleLen &&
           !hasControl(newTitle) && now >= 0;
}
} // namespace

std::optional<Profile> Registry::clone(const std::string& id, const std::string& newId,
                                       const std::string& newTitle, std::int64_t nowMin) const {
    const Profile* src = find(id);
    if (!src || !validCloneArgs(newId, newTitle, nowMin)) return std::nullopt;
    Profile p = *src;
    p.id = newId; p.title = newTitle; p.createdMin = nowMin; p.modifiedMin = nowMin;
    p.locked = false;
    return p;
}
std::optional<Profile> Registry::instantiateTemplate(const std::string& templateId,
                                                     const std::string& newId,
                                                     const std::string& newTitle,
                                                     std::int64_t nowMin) const {
    const Profile* src = find(templateId);
    if (!src || !src->isTemplate) return std::nullopt;
    auto p = clone(templateId, newId, newTitle, nowMin);
    if (!p) return std::nullopt;
    p->isTemplate = false; p->cueCount = 0; p->favorite = false; p->ratingTenths = 0;
    return p;
}
std::optional<Profile> Registry::extractTemplate(const std::string& showId,
                                                 const std::string& newId,
                                                 const std::string& newTitle,
                                                 std::int64_t nowMin) const {
    const Profile* src = find(showId);
    if (!src || src->isTemplate) return std::nullopt;
    auto p = clone(showId, newId, newTitle, nowMin);
    if (!p) return std::nullopt;
    p->isTemplate = true; p->cueCount = 0; p->favorite = false; p->venue.clear();
    return p;
}

std::vector<std::string> Registry::search(const Query& q) const {
    std::vector<const Profile*> hits;
    for (const auto& p : profiles_) if (matchesQuery(p, q)) hits.push_back(&p);
    auto keyLess = [&](const Profile* a, const Profile* b) {
        switch (q.sortBy) {
            case SortBy::Title: return lower(a->title) < lower(b->title);
            case SortBy::Created: return a->createdMin < b->createdMin;
            case SortBy::Modified: return a->modifiedMin < b->modifiedMin;
            case SortBy::Size: return a->sizeBytes < b->sizeBytes;
            case SortBy::Fixtures: return a->fixtureCount < b->fixtureCount;
            case SortBy::Cues: return a->cueCount < b->cueCount;
            case SortBy::Rating: return a->ratingTenths < b->ratingTenths;
        }
        return false;
    };
    std::sort(hits.begin(), hits.end(), [&](const Profile* a, const Profile* b) {
        if (keyLess(a, b)) return q.ascending;
        if (keyLess(b, a)) return !q.ascending;
        return lower(a->id) < lower(b->id); // deterministic tie-break
    });
    std::vector<std::string> ids;
    for (const Profile* p : hits) ids.push_back(p->id);
    return ids;
}

Stats Registry::stats() const {
    Stats s;
    s.profiles = profiles_.size();
    for (const auto& p : profiles_) {
        if (p.isTemplate) ++s.templates;
        if (p.favorite) ++s.favorites;
        if (p.locked) ++s.locked;
        s.presets += p.presets.size();
        s.tags += p.tags.size();
        s.totalSizeBytes += p.sizeBytes;
        s.totalCues += p.cueCount;
        s.totalFixtures += p.fixtureCount;
        s.byCategory[static_cast<std::size_t>(p.category)]++;
        s.ratingSumTenths += p.ratingTenths;
    }
    return s;
}

Report Registry::validateAll() const {
    Report rep;
    std::set<std::string> seen;
    for (const auto& p : profiles_) {
        Report one = validate(p);
        rep.issues.insert(rep.issues.end(), one.issues.begin(), one.issues.end());
        if (!seen.insert(lower(p.id)).second)
            rep.issues.push_back({Issue::DuplicateProfileId, Severity::Error, p.id,
                                  issueName(Issue::DuplicateProfileId)});
    }
    return rep;
}

ImportReport Registry::importProfiles(const std::vector<Profile>& incoming,
                                      ConflictPolicy policy) {
    ImportReport rep;
    for (Profile p : incoming) {
        if (!validate(p).ok()) { ++rep.rejected; continue; }
        auto it = std::find_if(profiles_.begin(), profiles_.end(),
                               [&](const Profile& x) { return lower(x.id) == lower(p.id); });
        if (it == profiles_.end()) {
            if (profiles_.size() >= kMaxProfiles) { ++rep.rejected; continue; }
            rep.finalIds.push_back(p.id);
            profiles_.push_back(std::move(p));
            ++rep.added;
        } else if (policy == ConflictPolicy::Skip) {
            ++rep.skipped;
        } else if (policy == ConflictPolicy::Replace) {
            if (it->locked) { ++rep.skipped; continue; } // locked profiles are protected
            rep.finalIds.push_back(p.id);
            *it = std::move(p);
            ++rep.replaced;
        } else { // Rename: deterministic -2, -3, ... suffix, truncated to fit
            if (profiles_.size() >= kMaxProfiles) { ++rep.rejected; continue; }
            for (int n = 2;; ++n) {
                std::string suffix = "-" + std::to_string(n);
                std::string base = p.id.substr(0, kMaxIdLen - suffix.size());
                std::string candidate = base + suffix;
                if (!contains(candidate)) { p.id = candidate; break; }
            }
            rep.finalIds.push_back(p.id);
            profiles_.push_back(std::move(p));
            ++rep.renamed;
        }
    }
    return rep;
}

std::vector<Profile> Registry::exportSelection(const std::vector<std::string>& ids) const {
    std::vector<Profile> out;
    std::set<std::string> seen;
    for (const auto& id : ids) {
        if (!seen.insert(lower(id)).second) continue;
        if (const Profile* p = find(id)) out.push_back(*p);
    }
    return out;
}

std::uint32_t checksum(const std::string& payload) {
    std::uint32_t h = 2166136261u; // FNV-1a 32
    for (unsigned char c : payload) { h ^= c; h *= 16777619u; }
    return h;
}
std::string encodeProfile(const Profile& p) { return withChecksum("LSF1\n" + profileLines(p)); }
std::string encodeBundle(const std::vector<Profile>& profiles) {
    std::string payload = "LSB1\n";
    for (const auto& p : profiles) payload += profileLines(p);
    return withChecksum(payload);
}
std::string encodeBundle(const Registry& r) { return encodeBundle(r.profiles()); }
Corruption classify(const std::string& blob) { return parseBlob(blob).corruption; }
std::optional<Profile> decodeProfile(const std::string& blob) {
    Parsed parsed = parseBlob(blob);
    if (parsed.corruption != Corruption::Ok || parsed.bundle || parsed.profiles.size() != 1)
        return std::nullopt;
    return parsed.profiles[0];
}
std::optional<std::vector<Profile>> decodeBundle(const std::string& blob) {
    Parsed parsed = parseBlob(blob);
    if (parsed.corruption != Corruption::Ok || !parsed.bundle) return std::nullopt;
    return parsed.profiles;
}

Registry demoRegistry() {
    Registry r;
    const std::int64_t base = 29000000;
    Profile arena = makeProfile("arena-rock", "Arena Rock Live", Category::Concert, false,
        120, 8, 340, 48, {"rock", "arena", "touring"},
        {makePreset("pos-front", "Front Wash", PresetKind::Position, 40),
         makePreset("col-warm", "Warm Amber", PresetKind::Color, 120),
         makePreset("fx-strobe", "Strobe Chase", PresetKind::Fx, 24)}, base);
    arena.favorite = true;
    Profile opera = makeProfile("teatro-opera", "Teatro Opera 2026", Category::Theatre, false,
        64, 4, 210, 45, {"opera", "classico"},
        {makePreset("pos-stage", "Stage Focus", PresetKind::Position, 32),
         makePreset("col-cool", "Cool Blue", PresetKind::Color, 64)}, base + 10000);
    opera.locked = true;
    Profile fest = makeProfile("tour-festival", "Summer Festival Tour", Category::Festival, false,
        200, 16, 500, 42, {"outdoor", "summer", "touring"},
        {makePreset("beam-sky", "Sky Beams", PresetKind::Beam, 60),
         makePreset("fx-drop", "Drop FX", PresetKind::Fx, 80)}, base + 20000);
    Profile gala = makeProfile("corporate-gala", "Corporate Gala", Category::Corporate, false,
        48, 3, 90, 38, {"gala", "indoor"},
        {makePreset("col-brand", "Brand Color", PresetKind::Color, 48)}, base + 30000);
    Profile club = makeProfile("template-club", "Template Club Base", Category::Club, true,
        32, 2, 0, 40, {"club", "template"},
        {makePreset("dim-house", "House Dimmer", PresetKind::Dimmer, 16),
         makePreset("pos-dj", "DJ Booth", PresetKind::Position, 12),
         makePreset("col-neon", "Neon Mix", PresetKind::Color, 32),
         makePreset("fx-pulse", "Pulse FX", PresetKind::Fx, 20)}, base + 40000);
    Profile theatre = makeProfile("template-teatro", "Template Teatro Base", Category::Theatre,
        true, 80, 6, 0, 44, {"teatro", "template"},
        {makePreset("pos-proscenio", "Proscenio", PresetKind::Position, 40),
         makePreset("col-oro", "Oro Caldo", PresetKind::Color, 80),
         makePreset("all-blackout", "Blackout", PresetKind::All, 80)}, base + 50000);
    for (const Profile* p : {&arena, &opera, &fest, &gala, &club, &theatre}) r.add(*p);
    return r;
}

std::vector<Profile> demoImportProfiles() {
    const std::int64_t base = 29100000;
    return {
        makeProfile("club-night-live", "Club Night Live", Category::Club, false,
            56, 4, 180, 41, {"club", "night"},
            {makePreset("col-uv", "UV Wash", PresetKind::Color, 56)}, base),
        makeProfile("broadcast-special", "Broadcast Special", Category::Broadcast, false,
            96, 8, 260, 46, {"tv", "studio"},
            {makePreset("pos-cam", "Camera Key", PresetKind::Position, 48),
             makePreset("col-skin", "Skin Tone", PresetKind::Color, 96)}, base + 10000),
    };
}

} // namespace lumen::showdata

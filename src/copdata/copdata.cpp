// S30.91 copdata implementation. Deterministic local model only.
#include "lumen/copdata/copdata.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <set>

namespace lumen::copdata {
namespace {

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool ieq(const std::string& a, const std::string& b) { return lower(a) == lower(b); }
bool containsCI(const std::string& hay, const std::string& needle) {
    return !needle.empty() && lower(hay).find(lower(needle)) != std::string::npos;
}
bool hasControl(const std::string& s) {
    for (unsigned char c : s) if (c < 0x20 || c == 0x7f) return true;
    return false;
}
bool idChar(char c, bool first) {
    const bool alnum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                       (c >= '0' && c <= '9');
    return first ? alnum : (alnum || c == '-' || c == '_');
}

template <typename E>
std::optional<E> parseEnum(const std::string& s, const char* const* names, std::size_t n) {
    const std::string ls = lower(s);
    for (std::size_t i = 0; i < n; ++i)
        if (ls == names[i]) return static_cast<E>(i);
    return std::nullopt;
}

const char* const kTopicNames[] = {"patch", "programmer", "playback", "effects",
                                   "fixtures", "show-file", "safety",
                                   "troubleshooting", "ai-copilot", "other"};
const char* const kEntryKindNames[] = {"article", "recipe"};
const char* const kActionKindNames[] = {"explain", "navigate", "suggest", "preview",
                                        "apply-intent", "teach", "diagnose"};
const char* const kPresetKindNames[] = {"prompt", "tone", "checklist", "shortcut"};

void addIssue(Report& r, Issue i, Severity s, std::string subject, std::string detail) {
    r.issues.push_back(IssueRecord{i, s, std::move(subject), std::move(detail)});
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

// Split one line on unescaped '|', unescaping fields. false = bad escape.
bool splitLine(const std::string& line, std::vector<std::string>& fields) {
    fields.clear();
    std::string cur;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (c == '\\') {
            if (++i >= line.size()) return false;
            const char e = line[i];
            if (e == '\\') cur += '\\';
            else if (e == '|') cur += '|';
            else if (e == 'n') cur += '\n';
            else if (e == 'r') cur += '\r';
            else return false;
        } else if (c == '|') {
            fields.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    fields.push_back(cur);
    return true;
}

bool parseInt64(const std::string& s, std::int64_t& out) {
    if (s.empty() || s.size() > 18) return false;
    std::size_t i = (s[0] == '-') ? 1 : 0;
    if (i == s.size()) return false;
    std::int64_t v = 0;
    for (; i < s.size(); ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
        v = v * 10 + (s[i] - '0');
    }
    out = (s[0] == '-') ? -v : v;
    return true;
}
bool parseBool(const std::string& s, bool& out) {
    if (s == "0") { out = false; return true; }
    if (s == "1") { out = true; return true; }
    return false;
}

std::string entryLines(const Entry& e) {
    std::string out = "E|" + escapeField(e.id) + "|" +
        std::to_string(static_cast<int>(e.kind)) + "|" +
        std::to_string(static_cast<int>(e.topic)) + "|" +
        std::to_string(e.schemaVersion) + "|" + std::to_string(e.createdMin) + "|" +
        std::to_string(e.modifiedMin) + "|" + std::to_string(e.difficulty) + "|" +
        std::to_string(e.ratingTenths) + "|" + std::to_string(e.helpfulVotes) + "|" +
        std::to_string(e.usageCount) + "|" + (e.favorite ? "1" : "0") + "|" +
        (e.locked ? "1" : "0") + "|" + (e.isTemplate ? "1" : "0") + "|" +
        escapeField(e.locale) + "|" + escapeField(e.title) + "|" +
        escapeField(e.summary) + "|" + escapeField(e.author) + "\n";
    for (const auto& k : e.keywords) out += "K|" + escapeField(k) + "\n";
    for (const auto& i : e.intents) out += "I|" + escapeField(i) + "\n";
    for (const auto& a : e.actions)
        out += "A|" + escapeField(a.id) + "|" +
               std::to_string(static_cast<int>(a.kind)) + "|" + escapeField(a.target) +
               "|" + std::to_string(a.confidencePermille) + "|" +
               (a.requiresConfirmation ? "1" : "0") + "|" + (a.undoable ? "1" : "0") +
               "|" + (a.physicalOutputBlocked ? "1" : "0") + "\n";
    for (const auto& p : e.presets)
        out += "R|" + escapeField(p.id) + "|" +
               std::to_string(static_cast<int>(p.kind)) + "|" + escapeField(p.name) +
               "|" + std::to_string(p.verbosity) + "|" + std::to_string(p.maxTokens) +
               "\n";
    return out;
}

std::string wrap(const std::string& payload) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "C|%08x\n", checksum(payload));
    return payload + buf;
}

struct Parsed {
    Corruption corruption = Corruption::Ok;
    bool isBundle = false;
    std::vector<Entry> entries;
};

Parsed parseBlob(const std::string& blob) {
    Parsed result;
    if (blob.empty()) { result.corruption = Corruption::Empty; return result; }
    if (blob.back() != '\n') { result.corruption = Corruption::Truncated; return result; }
    const std::size_t cpos = blob.rfind("\nC|");
    if (cpos == std::string::npos) { result.corruption = Corruption::Truncated; return result; }
    const std::string trailer = blob.substr(cpos + 3); // "xxxxxxxx\n"
    if (trailer.size() != 9) { result.corruption = Corruption::TrailingData; return result; }
    std::uint32_t want = 0;
    for (std::size_t i = 0; i < 8; ++i) {
        const char c = trailer[i];
        want <<= 4;
        if (c >= '0' && c <= '9') want |= static_cast<std::uint32_t>(c - '0');
        else if (c >= 'a' && c <= 'f') want |= static_cast<std::uint32_t>(c - 'a' + 10);
        else { result.corruption = Corruption::MalformedLine; return result; }
    }
    const std::string payload = blob.substr(0, cpos + 1);
    if (checksum(payload) != want) {
        result.corruption = Corruption::ChecksumMismatch;
        return result;
    }
    // Split payload into lines (payload ends with '\n').
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start < payload.size()) {
        const std::size_t nl = payload.find('\n', start);
        lines.push_back(payload.substr(start, nl - start));
        start = nl + 1;
    }
    if (lines.empty()) { result.corruption = Corruption::Truncated; return result; }
    std::vector<std::string> f;
    if (!splitLine(lines[0], f) || f.empty()) {
        result.corruption = Corruption::MalformedLine;
        return result;
    }
    std::int64_t declared = -1;
    if (f[0] == "LCP1" && f.size() == 1) {
        result.isBundle = false;
    } else if (f[0] == "LCB1" && f.size() == 2) {
        result.isBundle = true;
        if (!parseInt64(f[1], declared)) {
            result.corruption = Corruption::BadNumber;
            return result;
        }
        if (declared < 0 || declared > static_cast<std::int64_t>(kMaxEntries)) {
            result.corruption = Corruption::OutOfRange;
            return result;
        }
    } else if (f[0].rfind("LC", 0) == 0) {
        result.corruption = Corruption::UnsupportedSchema;
        return result;
    } else {
        result.corruption = Corruption::BadMagic;
        return result;
    }

    std::set<std::string> seenIds;
    for (std::size_t li = 1; li < lines.size(); ++li) {
        if (!splitLine(lines[li], f) || f.empty()) {
            result.corruption = Corruption::MalformedLine;
            return result;
        }
        if (f[0] == "E") {
            if (f.size() != 18) { result.corruption = Corruption::MalformedLine; return result; }
            Entry e;
            std::int64_t kind = 0, topic = 0, schema = 0, diff = 0, rating = 0;
            std::int64_t votes = 0, usage = 0;
            e.id = f[1];
            if (!parseInt64(f[2], kind) || !parseInt64(f[3], topic) ||
                !parseInt64(f[4], schema) || !parseInt64(f[5], e.createdMin) ||
                !parseInt64(f[6], e.modifiedMin) || !parseInt64(f[7], diff) ||
                !parseInt64(f[8], rating) || !parseInt64(f[9], votes) ||
                !parseInt64(f[10], usage)) {
                result.corruption = Corruption::BadNumber;
                return result;
            }
            if (kind < 0 || kind > 1 || topic < 0 ||
                topic >= static_cast<std::int64_t>(kTopicCount)) {
                result.corruption = Corruption::UnknownEnum;
                return result;
            }
            if (schema != kSchemaVersion) {
                result.corruption = Corruption::UnsupportedSchema;
                return result;
            }
            if (!parseBool(f[11], e.favorite) || !parseBool(f[12], e.locked) ||
                !parseBool(f[13], e.isTemplate)) {
                result.corruption = Corruption::BadNumber;
                return result;
            }
            e.kind = static_cast<EntryKind>(kind);
            e.topic = static_cast<Topic>(topic);
            e.schemaVersion = static_cast<int>(schema);
            e.difficulty = static_cast<int>(diff);
            e.ratingTenths = static_cast<int>(rating);
            e.helpfulVotes = static_cast<int>(votes);
            e.usageCount = static_cast<int>(usage);
            e.locale = f[14];
            e.title = f[15];
            e.summary = f[16];
            e.author = f[17];
            if (!seenIds.insert(lower(e.id)).second) {
                result.corruption = Corruption::DuplicateId;
                return result;
            }
            result.entries.push_back(std::move(e));
        } else if (f[0] == "K" || f[0] == "I") {
            if (f.size() != 2 || result.entries.empty()) {
                result.corruption = Corruption::MalformedLine;
                return result;
            }
            (f[0] == "K" ? result.entries.back().keywords
                         : result.entries.back().intents)
                .push_back(f[1]);
        } else if (f[0] == "A") {
            if (f.size() != 8 || result.entries.empty()) {
                result.corruption = Corruption::MalformedLine;
                return result;
            }
            ActionIntent a;
            std::int64_t kind = 0, conf = 0;
            a.id = f[1];
            if (!parseInt64(f[2], kind) || !parseInt64(f[4], conf)) {
                result.corruption = Corruption::BadNumber;
                return result;
            }
            if (kind < 0 || kind >= static_cast<std::int64_t>(kActionKindCount)) {
                result.corruption = Corruption::UnknownEnum;
                return result;
            }
            if (!parseBool(f[5], a.requiresConfirmation) ||
                !parseBool(f[6], a.undoable) ||
                !parseBool(f[7], a.physicalOutputBlocked)) {
                result.corruption = Corruption::BadNumber;
                return result;
            }
            a.kind = static_cast<ActionKind>(kind);
            a.target = f[3];
            a.confidencePermille = static_cast<int>(conf);
            result.entries.back().actions.push_back(std::move(a));
        } else if (f[0] == "R") {
            if (f.size() != 6 || result.entries.empty()) {
                result.corruption = Corruption::MalformedLine;
                return result;
            }
            Preset p;
            std::int64_t kind = 0, verb = 0, tokens = 0;
            p.id = f[1];
            if (!parseInt64(f[2], kind) || !parseInt64(f[4], verb) ||
                !parseInt64(f[5], tokens)) {
                result.corruption = Corruption::BadNumber;
                return result;
            }
            if (kind < 0 || kind > 3) {
                result.corruption = Corruption::UnknownEnum;
                return result;
            }
            p.kind = static_cast<PresetKind>(kind);
            p.name = f[3];
            p.verbosity = static_cast<int>(verb);
            p.maxTokens = static_cast<int>(tokens);
            result.entries.back().presets.push_back(std::move(p));
        } else {
            result.corruption = Corruption::MalformedLine;
            return result;
        }
    }
    if (result.isBundle) {
        if (static_cast<std::int64_t>(result.entries.size()) != declared) {
            result.corruption = Corruption::Truncated;
            return result;
        }
    } else if (result.entries.size() != 1) {
        result.corruption = result.entries.empty() ? Corruption::Truncated
                                                   : Corruption::TrailingData;
        return result;
    }
    for (const Entry& e : result.entries) {
        if (!validate(e).ok()) {
            result.corruption = Corruption::OutOfRange;
            return result;
        }
    }
    return result;
}

Entry makeEntry(const char* id, const char* title, EntryKind kind, Topic topic,
                const char* locale, std::int64_t created, int difficulty, int rating,
                int votes, int usage, bool fav, bool locked, bool templ,
                const char* summary, std::vector<std::string> keywords,
                std::vector<std::string> intents, std::vector<ActionIntent> actions,
                std::vector<Preset> presets) {
    Entry e;
    e.id = id; e.title = title; e.kind = kind; e.topic = topic; e.locale = locale;
    e.author = "lumen-team"; e.createdMin = created; e.modifiedMin = created + 1440;
    e.difficulty = difficulty; e.ratingTenths = rating; e.helpfulVotes = votes;
    e.usageCount = usage; e.favorite = fav; e.locked = locked; e.isTemplate = templ;
    e.summary = summary; e.keywords = std::move(keywords);
    e.intents = std::move(intents); e.actions = std::move(actions);
    e.presets = std::move(presets);
    return e;
}
ActionIntent act(const char* id, ActionKind k, const char* target, int conf,
                 bool confirm, bool undo) {
    ActionIntent a;
    a.id = id; a.kind = k; a.target = target; a.confidencePermille = conf;
    a.requiresConfirmation = confirm; a.undoable = undo;
    a.physicalOutputBlocked = true;
    return a;
}
Preset preset(const char* id, const char* name, PresetKind k, int verb, int tokens) {
    Preset p;
    p.id = id; p.name = name; p.kind = k; p.verbosity = verb; p.maxTokens = tokens;
    return p;
}

} // namespace

// ---- Report ---------------------------------------------------------------
std::size_t Report::count(Severity s) const {
    return static_cast<std::size_t>(
        std::count_if(issues.begin(), issues.end(),
                      [s](const IssueRecord& r) { return r.severity == s; }));
}
bool Report::ok() const {
    return count(Severity::Error) == 0 && count(Severity::Fatal) == 0;
}
bool Report::fatal() const { return count(Severity::Fatal) > 0; }
int Report::score() const {
    const int penalty = static_cast<int>(count(Severity::Fatal)) * 25 +
                        static_cast<int>(count(Severity::Error)) * 10 +
                        static_cast<int>(count(Severity::Warning)) * 3 +
                        static_cast<int>(count(Severity::Info));
    return std::max(0, 100 - penalty);
}
bool Report::has(Issue i) const {
    return std::any_of(issues.begin(), issues.end(),
                       [i](const IssueRecord& r) { return r.issue == i; });
}

double Stats::averageRating() const {
    return entries == 0 ? 0.0
                        : ratingSumTenths / (10.0 * static_cast<double>(entries));
}

// ---- Names / parsing --------------------------------------------------------
std::string topicName(Topic t) { return kTopicNames[static_cast<std::size_t>(t)]; }
std::optional<Topic> parseTopic(const std::string& s) {
    return parseEnum<Topic>(s, kTopicNames, kTopicCount);
}
std::string entryKindName(EntryKind k) { return kEntryKindNames[static_cast<std::size_t>(k)]; }
std::optional<EntryKind> parseEntryKind(const std::string& s) {
    return parseEnum<EntryKind>(s, kEntryKindNames, 2);
}
std::string actionKindName(ActionKind k) {
    return kActionKindNames[static_cast<std::size_t>(k)];
}
std::optional<ActionKind> parseActionKind(const std::string& s) {
    return parseEnum<ActionKind>(s, kActionKindNames, kActionKindCount);
}
std::string presetKindName(PresetKind k) {
    return kPresetKindNames[static_cast<std::size_t>(k)];
}
std::optional<PresetKind> parsePresetKind(const std::string& s) {
    return parseEnum<PresetKind>(s, kPresetKindNames, 4);
}
std::string severityName(Severity s) {
    switch (s) {
        case Severity::Info: return "info";
        case Severity::Warning: return "warning";
        case Severity::Error: return "error";
        case Severity::Fatal: return "fatal";
    }
    return "error";
}
std::string issueName(Issue i) {
    switch (i) {
        case Issue::None: return "none";
        case Issue::EmptyTitle: return "empty-title";
        case Issue::TitleTooLong: return "title-too-long";
        case Issue::BadId: return "bad-id";
        case Issue::BadSchema: return "bad-schema";
        case Issue::EmptySummary: return "empty-summary";
        case Issue::SummaryTooLong: return "summary-too-long";
        case Issue::AuthorTooLong: return "author-too-long";
        case Issue::BadLocale: return "bad-locale";
        case Issue::ControlChars: return "control-chars";
        case Issue::TimeOrder: return "time-order";
        case Issue::NegativeTime: return "negative-time";
        case Issue::DifficultyOutOfRange: return "difficulty-out-of-range";
        case Issue::RatingOutOfRange: return "rating-out-of-range";
        case Issue::VotesOutOfRange: return "votes-out-of-range";
        case Issue::UsageOutOfRange: return "usage-out-of-range";
        case Issue::TooManyKeywords: return "too-many-keywords";
        case Issue::BadKeyword: return "bad-keyword";
        case Issue::DuplicateKeyword: return "duplicate-keyword";
        case Issue::TooManyIntents: return "too-many-intents";
        case Issue::EmptyIntent: return "empty-intent";
        case Issue::IntentTooLong: return "intent-too-long";
        case Issue::DuplicateIntent: return "duplicate-intent";
        case Issue::TooManyActions: return "too-many-actions";
        case Issue::DuplicateActionId: return "duplicate-action-id";
        case Issue::BadActionId: return "bad-action-id";
        case Issue::EmptyTarget: return "empty-target";
        case Issue::TargetTooLong: return "target-too-long";
        case Issue::ConfidenceOutOfRange: return "confidence-out-of-range";
        case Issue::PhysicalOutputNotBlocked: return "physical-output-not-blocked";
        case Issue::UnsafeApplyIntent: return "unsafe-apply-intent";
        case Issue::LowConfidenceAction: return "low-confidence-action";
        case Issue::NoActions: return "no-actions";
        case Issue::NoIntents: return "no-intents";
        case Issue::NoKeywords: return "no-keywords";
        case Issue::TooManyPresets: return "too-many-presets";
        case Issue::DuplicatePresetId: return "duplicate-preset-id";
        case Issue::BadPresetId: return "bad-preset-id";
        case Issue::EmptyPresetName: return "empty-preset-name";
        case Issue::PresetNameTooLong: return "preset-name-too-long";
        case Issue::PresetVerbosityOutOfRange: return "preset-verbosity-out-of-range";
        case Issue::PresetTokensOutOfRange: return "preset-tokens-out-of-range";
        case Issue::TemplateWithUsage: return "template-with-usage";
        case Issue::DuplicateEntryId: return "duplicate-entry-id";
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

bool validId(const std::string& id) {
    if (id.empty() || id.size() > kMaxIdLen) return false;
    for (std::size_t i = 0; i < id.size(); ++i)
        if (!idChar(id[i], i == 0)) return false;
    return true;
}
bool validKeyword(const std::string& keyword) {
    if (keyword.empty() || keyword.size() > kMaxKeywordLen) return false;
    for (std::size_t i = 0; i < keyword.size(); ++i)
        if (!idChar(keyword[i], i == 0)) return false;
    return true;
}
bool hasKeyword(const Entry& e, const std::string& keyword) {
    return std::any_of(e.keywords.begin(), e.keywords.end(),
                       [&](const std::string& k) { return ieq(k, keyword); });
}
const ActionIntent* findAction(const Entry& e, const std::string& id) {
    for (const auto& a : e.actions) if (ieq(a.id, id)) return &a;
    return nullptr;
}
const Preset* findPreset(const Entry& e, const std::string& id) {
    for (const auto& p : e.presets) if (ieq(p.id, id)) return &p;
    return nullptr;
}

std::vector<std::string> tokenize(const std::string& text) {
    std::vector<std::string> tokens;
    std::string cur;
    for (unsigned char c : text) {
        if (std::isalnum(c)) {
            cur += static_cast<char>(std::tolower(c));
        } else if (!cur.empty()) {
            tokens.push_back(cur);
            cur.clear();
        }
    }
    if (!cur.empty()) tokens.push_back(cur);
    return tokens;
}

// Keyword scoring per token: title +5, exact keyword +4 (substring +2),
// intent phrase +3, summary +2, id +2, topic name +1.
int scoreEntry(const Entry& e, const std::string& text) {
    int score = 0;
    for (const std::string& tok : tokenize(text)) {
        if (containsCI(e.title, tok)) score += 5;
        bool exactKw = false, subKw = false;
        for (const auto& k : e.keywords) {
            if (ieq(k, tok)) exactKw = true;
            else if (containsCI(k, tok)) subKw = true;
        }
        score += exactKw ? 4 : (subKw ? 2 : 0);
        for (const auto& phrase : e.intents)
            if (containsCI(phrase, tok)) { score += 3; break; }
        if (containsCI(e.summary, tok)) score += 2;
        if (containsCI(e.id, tok)) score += 2;
        if (topicName(e.topic) == tok) score += 1;
    }
    return score;
}

bool matchesQuery(const Entry& e, const Query& q) {
    if (q.topic && e.topic != *q.topic) return false;
    if (q.kind && e.kind != *q.kind) return false;
    if (!q.locale.empty() && !ieq(e.locale, q.locale)) return false;
    if (!q.keyword.empty() && !hasKeyword(e, q.keyword)) return false;
    if (q.favoritesOnly && !e.favorite) return false;
    if (q.templatesOnly && !e.isTemplate) return false;
    if (q.unlockedOnly && e.locked) return false;
    if (q.confirmationOnly &&
        !std::any_of(e.actions.begin(), e.actions.end(),
                     [](const ActionIntent& a) { return a.requiresConfirmation; }))
        return false;
    if (e.ratingTenths < q.minRatingTenths) return false;
    if (e.difficulty > q.maxDifficulty) return false;
    if (!q.text.empty() && scoreEntry(e, q.text) < q.minScore) return false;
    return true;
}

// ---- Validation -------------------------------------------------------------
Report validate(const Entry& e) {
    Report r;
    const Severity err = Severity::Error;
    if (!validId(e.id)) addIssue(r, Issue::BadId, err, e.id, "id must be 1-48 id chars");
    if (e.schemaVersion != kSchemaVersion)
        addIssue(r, Issue::BadSchema, Severity::Fatal, e.id, "unsupported schema");
    if (e.title.empty()) addIssue(r, Issue::EmptyTitle, err, e.id, "title empty");
    if (e.title.size() > kMaxTitleLen)
        addIssue(r, Issue::TitleTooLong, err, e.id, "title too long");
    if (e.summary.empty()) addIssue(r, Issue::EmptySummary, err, e.id, "summary empty");
    if (e.summary.size() > kMaxSummaryLen)
        addIssue(r, Issue::SummaryTooLong, err, e.id, "summary too long");
    if (e.author.size() > kMaxNameLen)
        addIssue(r, Issue::AuthorTooLong, err, e.id, "author too long");
    if (e.locale != "it" && e.locale != "en")
        addIssue(r, Issue::BadLocale, err, e.id, "locale must be it/en");
    if (hasControl(e.title) || hasControl(e.summary) || hasControl(e.author))
        addIssue(r, Issue::ControlChars, err, e.id, "control chars in text");
    if (e.createdMin < 0 || e.modifiedMin < 0)
        addIssue(r, Issue::NegativeTime, err, e.id, "negative time");
    else if (e.modifiedMin < e.createdMin)
        addIssue(r, Issue::TimeOrder, err, e.id, "modified before created");
    if (e.difficulty < 1 || e.difficulty > 5)
        addIssue(r, Issue::DifficultyOutOfRange, err, e.id, "difficulty 1..5");
    if (e.ratingTenths < 0 || e.ratingTenths > 50)
        addIssue(r, Issue::RatingOutOfRange, err, e.id, "rating 0..50 tenths");
    if (e.helpfulVotes < 0 || e.helpfulVotes > 1000000)
        addIssue(r, Issue::VotesOutOfRange, err, e.id, "votes out of range");
    if (e.usageCount < 0 || e.usageCount > 1000000)
        addIssue(r, Issue::UsageOutOfRange, err, e.id, "usage out of range");
    if (e.isTemplate && e.usageCount > 0)
        addIssue(r, Issue::TemplateWithUsage, Severity::Warning, e.id,
                 "template carries usage count");

    if (e.keywords.size() > kMaxKeywords)
        addIssue(r, Issue::TooManyKeywords, err, e.id, "too many keywords");
    if (e.keywords.empty())
        addIssue(r, Issue::NoKeywords, Severity::Warning, e.id, "no keywords");
    std::set<std::string> seenKw;
    for (const auto& k : e.keywords) {
        if (!validKeyword(k)) addIssue(r, Issue::BadKeyword, err, e.id, k);
        if (!seenKw.insert(lower(k)).second)
            addIssue(r, Issue::DuplicateKeyword, err, e.id, k);
    }

    if (e.intents.size() > kMaxIntents)
        addIssue(r, Issue::TooManyIntents, err, e.id, "too many intents");
    if (e.kind == EntryKind::Recipe && e.intents.empty())
        addIssue(r, Issue::NoIntents, Severity::Warning, e.id, "recipe without intents");
    std::set<std::string> seenIntent;
    for (const auto& phrase : e.intents) {
        if (phrase.empty()) addIssue(r, Issue::EmptyIntent, err, e.id, "empty intent");
        if (phrase.size() > kMaxIntentLen)
            addIssue(r, Issue::IntentTooLong, err, e.id, "intent too long");
        if (hasControl(phrase))
            addIssue(r, Issue::ControlChars, err, e.id, "control chars in intent");
        if (!seenIntent.insert(lower(phrase)).second)
            addIssue(r, Issue::DuplicateIntent, err, e.id, phrase);
    }

    if (e.actions.size() > kMaxActions)
        addIssue(r, Issue::TooManyActions, err, e.id, "too many actions");
    if (e.kind == EntryKind::Recipe && e.actions.empty())
        addIssue(r, Issue::NoActions, Severity::Warning, e.id, "recipe without actions");
    std::set<std::string> seenAction;
    for (const auto& a : e.actions) {
        if (!validId(a.id)) addIssue(r, Issue::BadActionId, err, a.id, "bad action id");
        if (!seenAction.insert(lower(a.id)).second)
            addIssue(r, Issue::DuplicateActionId, err, a.id, "duplicate action id");
        if (a.target.empty()) addIssue(r, Issue::EmptyTarget, err, a.id, "empty target");
        if (a.target.size() > kMaxTargetLen)
            addIssue(r, Issue::TargetTooLong, err, a.id, "target too long");
        if (hasControl(a.target))
            addIssue(r, Issue::ControlChars, err, a.id, "control chars in target");
        if (a.confidencePermille < 0 || a.confidencePermille > 1000)
            addIssue(r, Issue::ConfidenceOutOfRange, err, a.id, "confidence 0..1000");
        else if (a.confidencePermille < 300)
            addIssue(r, Issue::LowConfidenceAction, Severity::Warning, a.id,
                     "confidence below 300 permille");
        if (!a.physicalOutputBlocked)
            addIssue(r, Issue::PhysicalOutputNotBlocked, Severity::Fatal, a.id,
                     "physical output must stay blocked in demo model");
        if (a.kind == ActionKind::ApplyIntent &&
            (!a.requiresConfirmation || !a.undoable))
            addIssue(r, Issue::UnsafeApplyIntent, err, a.id,
                     "apply-intent needs confirmation and undo");
    }

    if (e.presets.size() > kMaxPresets)
        addIssue(r, Issue::TooManyPresets, err, e.id, "too many presets");
    std::set<std::string> seenPreset;
    for (const auto& p : e.presets) {
        if (!validId(p.id)) addIssue(r, Issue::BadPresetId, err, p.id, "bad preset id");
        if (!seenPreset.insert(lower(p.id)).second)
            addIssue(r, Issue::DuplicatePresetId, err, p.id, "duplicate preset id");
        if (p.name.empty()) addIssue(r, Issue::EmptyPresetName, err, p.id, "empty name");
        if (p.name.size() > kMaxNameLen)
            addIssue(r, Issue::PresetNameTooLong, err, p.id, "name too long");
        if (hasControl(p.name))
            addIssue(r, Issue::ControlChars, err, p.id, "control chars in preset name");
        if (p.verbosity < 1 || p.verbosity > 5)
            addIssue(r, Issue::PresetVerbosityOutOfRange, err, p.id, "verbosity 1..5");
        if (p.maxTokens < 0 || p.maxTokens > 8192)
            addIssue(r, Issue::PresetTokensOutOfRange, err, p.id, "tokens 0..8192");
    }
    return r;
}

// ---- Registry ---------------------------------------------------------------
const Entry* Registry::find(const std::string& id) const {
    for (const auto& e : entries_) if (ieq(e.id, id)) return &e;
    return nullptr;
}
Entry* Registry::findMutable(const std::string& id) {
    for (auto& e : entries_) if (ieq(e.id, id)) return &e;
    return nullptr;
}
AddResult Registry::add(const Entry& e) {
    if (entries_.size() >= kMaxEntries) return AddResult::Full;
    if (contains(e.id)) return AddResult::DuplicateId;
    if (!validate(e).ok()) return AddResult::Invalid;
    entries_.push_back(e);
    return AddResult::Added;
}
bool Registry::remove(const std::string& id) {
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        if (ieq(entries_[i].id, id)) {
            if (entries_[i].locked) return false;
            entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(i));
            return true;
        }
    }
    return false;
}

namespace {
std::optional<Entry> derive(const Registry& reg, const std::string& id,
                            const std::string& newId, const std::string& newTitle,
                            std::int64_t nowMin, bool needTemplate, bool asTemplate) {
    const Entry* src = reg.find(id);
    if (!src || nowMin < 0 || !validId(newId) || newTitle.empty() ||
        newTitle.size() > kMaxTitleLen)
        return std::nullopt;
    if (needTemplate && !src->isTemplate) return std::nullopt;
    Entry out = *src;
    out.id = newId;
    out.title = newTitle;
    out.createdMin = nowMin;
    out.modifiedMin = nowMin;
    out.locked = false;
    if (asTemplate) {
        out.isTemplate = true;
        out.favorite = false;
        out.usageCount = 0;
        out.helpfulVotes = 0;
    }
    if (needTemplate) { // instantiate
        out.isTemplate = false;
        out.favorite = false;
        out.usageCount = 0;
        out.helpfulVotes = 0;
    }
    if (!validate(out).ok()) return std::nullopt;
    return out;
}
} // namespace

std::optional<Entry> Registry::clone(const std::string& id, const std::string& newId,
                                     const std::string& newTitle,
                                     std::int64_t nowMin) const {
    return derive(*this, id, newId, newTitle, nowMin, false, false);
}
std::optional<Entry> Registry::instantiateTemplate(const std::string& templateId,
                                                   const std::string& newId,
                                                   const std::string& newTitle,
                                                   std::int64_t nowMin) const {
    return derive(*this, templateId, newId, newTitle, nowMin, true, false);
}
std::optional<Entry> Registry::extractTemplate(const std::string& entryId,
                                               const std::string& newId,
                                               const std::string& newTitle,
                                               std::int64_t nowMin) const {
    return derive(*this, entryId, newId, newTitle, nowMin, false, true);
}

std::vector<SearchHit> Registry::search(const Query& q) const {
    struct Row { const Entry* e; int score; };
    std::vector<Row> rows;
    for (const auto& e : entries_)
        if (matchesQuery(e, q)) rows.push_back(Row{&e, scoreEntry(e, q.text)});
    const bool asc = q.ascending;
    std::sort(rows.begin(), rows.end(), [&](const Row& a, const Row& b) {
        int cmp = 0;
        switch (q.sortBy) {
            case SortBy::Relevance:
                cmp = (a.score < b.score) ? 1 : (a.score > b.score ? -1 : 0);
                break;
            case SortBy::Title: {
                const std::string ta = lower(a.e->title), tb = lower(b.e->title);
                cmp = ta < tb ? -1 : (ta > tb ? 1 : 0);
                break;
            }
            case SortBy::Updated:
                cmp = a.e->modifiedMin < b.e->modifiedMin ? -1
                      : (a.e->modifiedMin > b.e->modifiedMin ? 1 : 0);
                break;
            case SortBy::Usage:
                cmp = a.e->usageCount < b.e->usageCount ? -1
                      : (a.e->usageCount > b.e->usageCount ? 1 : 0);
                break;
            case SortBy::Rating:
                cmp = a.e->ratingTenths < b.e->ratingTenths ? -1
                      : (a.e->ratingTenths > b.e->ratingTenths ? 1 : 0);
                break;
            case SortBy::Difficulty:
                cmp = a.e->difficulty < b.e->difficulty ? -1
                      : (a.e->difficulty > b.e->difficulty ? 1 : 0);
                break;
        }
        if (q.sortBy != SortBy::Relevance && !asc) cmp = -cmp;
        if (cmp != 0) return cmp < 0;
        return lower(a.e->id) < lower(b.e->id);
    });
    std::vector<SearchHit> hits;
    hits.reserve(rows.size());
    for (const Row& row : rows) hits.push_back(SearchHit{row.e->id, row.score});
    return hits;
}

Stats Registry::stats() const {
    Stats s;
    s.entries = entries_.size();
    for (const auto& e : entries_) {
        if (e.kind == EntryKind::Article) ++s.articles; else ++s.recipes;
        if (e.isTemplate) ++s.templates;
        if (e.favorite) ++s.favorites;
        if (e.locked) ++s.locked;
        s.actions += e.actions.size();
        s.presets += e.presets.size();
        s.keywords += e.keywords.size();
        s.intents += e.intents.size();
        for (const auto& a : e.actions) {
            if (a.requiresConfirmation) ++s.confirmationActions;
            if (a.physicalOutputBlocked) ++s.blockedActions;
        }
        s.totalUsage += e.usageCount;
        s.totalHelpful += e.helpfulVotes;
        ++s.byTopic[static_cast<std::size_t>(e.topic)];
        s.ratingSumTenths += e.ratingTenths;
    }
    return s;
}

Report Registry::validateAll() const {
    Report r;
    std::set<std::string> seen;
    for (const auto& e : entries_) {
        Report one = validate(e);
        r.issues.insert(r.issues.end(), one.issues.begin(), one.issues.end());
        if (!seen.insert(lower(e.id)).second)
            addIssue(r, Issue::DuplicateEntryId, Severity::Error, e.id,
                     "duplicate entry id in registry");
    }
    return r;
}

ImportReport Registry::importEntries(const std::vector<Entry>& incoming,
                                     ConflictPolicy policy) {
    ImportReport rep;
    for (Entry e : incoming) {
        if (!validate(e).ok()) { ++rep.rejected; continue; }
        Entry* existing = findMutable(e.id);
        if (!existing) {
            if (entries_.size() >= kMaxEntries) { ++rep.rejected; continue; }
            entries_.push_back(e);
            ++rep.added;
            rep.finalIds.push_back(e.id);
            continue;
        }
        switch (policy) {
            case ConflictPolicy::Skip:
                ++rep.skipped;
                break;
            case ConflictPolicy::Replace:
                if (existing->locked) { ++rep.skipped; break; }
                *existing = e;
                ++rep.replaced;
                rep.finalIds.push_back(e.id);
                break;
            case ConflictPolicy::Rename: {
                if (entries_.size() >= kMaxEntries) { ++rep.rejected; break; }
                std::string base = e.id;
                for (int n = 2;; ++n) {
                    const std::string suffix = "-" + std::to_string(n);
                    std::string candidate = base;
                    if (candidate.size() + suffix.size() > kMaxIdLen)
                        candidate.resize(kMaxIdLen - suffix.size());
                    candidate += suffix;
                    if (!contains(candidate)) { e.id = candidate; break; }
                }
                entries_.push_back(e);
                ++rep.added;
                ++rep.renamed;
                rep.finalIds.push_back(e.id);
                break;
            }
        }
    }
    return rep;
}

std::vector<Entry> Registry::exportSelection(const std::vector<std::string>& ids) const {
    std::vector<Entry> out;
    std::set<std::string> seen;
    for (const auto& id : ids) {
        if (!seen.insert(lower(id)).second) continue;
        if (const Entry* e = find(id)) out.push_back(*e);
    }
    return out;
}

// ---- Batch ops ----------------------------------------------------------------
BatchReport Registry::batchSetFavorite(const std::vector<std::string>& ids, bool value) {
    BatchReport rep;
    rep.requested = ids.size();
    for (const auto& id : ids) {
        Entry* e = findMutable(id);
        if (!e) { ++rep.notFound; continue; }
        if (e->locked) { ++rep.skippedLocked; continue; }
        if (e->favorite == value) { ++rep.unchanged; continue; }
        e->favorite = value;
        ++rep.changed;
    }
    return rep;
}
BatchReport Registry::batchAddKeyword(const std::vector<std::string>& ids,
                                      const std::string& keyword) {
    BatchReport rep;
    rep.requested = ids.size();
    if (!validKeyword(keyword)) { rep.invalid = ids.size(); return rep; }
    for (const auto& id : ids) {
        Entry* e = findMutable(id);
        if (!e) { ++rep.notFound; continue; }
        if (e->locked) { ++rep.skippedLocked; continue; }
        if (hasKeyword(*e, keyword) || e->keywords.size() >= kMaxKeywords) {
            ++rep.unchanged;
            continue;
        }
        e->keywords.push_back(keyword);
        ++rep.changed;
    }
    return rep;
}
BatchReport Registry::batchSetTopic(const std::vector<std::string>& ids, Topic topic) {
    BatchReport rep;
    rep.requested = ids.size();
    for (const auto& id : ids) {
        Entry* e = findMutable(id);
        if (!e) { ++rep.notFound; continue; }
        if (e->locked) { ++rep.skippedLocked; continue; }
        if (e->topic == topic) { ++rep.unchanged; continue; }
        e->topic = topic;
        ++rep.changed;
    }
    return rep;
}
BatchReport Registry::batchRemove(const std::vector<std::string>& ids) {
    BatchReport rep;
    rep.requested = ids.size();
    for (const auto& id : ids) {
        const Entry* e = find(id);
        if (!e) { ++rep.notFound; continue; }
        if (e->locked) { ++rep.skippedLocked; continue; }
        if (remove(id)) ++rep.changed; else ++rep.notFound;
    }
    return rep;
}

// ---- AI intent preview (explainable, never applied) ---------------------------
IntentPreview Registry::previewIntent(const std::string& text) const {
    IntentPreview pv;
    pv.applied = false;
    pv.physicalOutputBlocked = true;
    pv.requiresConfirmation = true;
    struct Cand { const Entry* e; int score; };
    std::vector<Cand> cands;
    for (const auto& e : entries_) {
        if (e.actions.empty()) continue;
        const int s = scoreEntry(e, text);
        if (s > 0) cands.push_back(Cand{&e, s});
    }
    std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) {
        if (a.score != b.score) return a.score > b.score;
        return lower(a.e->id) < lower(b.e->id);
    });
    if (cands.empty()) {
        pv.explanation =
            "Nessuna corrispondenza locale: nessuna azione proposta, "
            "uscita fisica bloccata.";
        return pv;
    }
    const Entry& best = *cands[0].e;
    pv.matched = true;
    pv.entryId = best.id;
    pv.entryTitle = best.title;
    pv.score = cands[0].score;
    for (std::size_t i = 1; i < cands.size() && pv.alternatives.size() < 3; ++i)
        pv.alternatives.push_back(cands[i].e->id);

    // Best action: highest declared confidence, id tie-break.
    const ActionIntent* action = &best.actions[0];
    for (const auto& a : best.actions) {
        if (a.confidencePermille > action->confidencePermille ||
            (a.confidencePermille == action->confidencePermille &&
             lower(a.id) < lower(action->id)))
            action = &a;
    }
    pv.actionId = action->id;
    pv.actionKind = action->kind;
    pv.target = action->target;
    pv.requiresConfirmation = action->requiresConfirmation;
    pv.undoable = action->undoable;
    pv.physicalOutputBlocked = true; // model invariant, regardless of stored data
    // Deterministic confidence: declared confidence scaled by match strength.
    pv.confidencePermille =
        std::min(1000, action->confidencePermille * pv.score / (pv.score + 10));

    for (const std::string& phrase : best.intents)
        if (scoreEntry(best, phrase) > 0 && containsCI(text, tokenize(phrase).empty()
                                                                ? phrase
                                                                : tokenize(phrase)[0])) {
            pv.matchedIntent = phrase;
            break;
        }
    if (pv.matchedIntent.empty() && !best.intents.empty())
        pv.matchedIntent = best.intents[0];

    for (const std::string& tok : tokenize(text)) {
        bool hit = false;
        if (containsCI(best.title, tok)) {
            pv.reasons.push_back("token '" + tok + "' nel titolo (+5)");
            hit = true;
        }
        if (hasKeyword(best, tok)) {
            pv.reasons.push_back("keyword esatta '" + tok + "' (+4)");
            hit = true;
        }
        for (const auto& phrase : best.intents)
            if (containsCI(phrase, tok)) {
                pv.reasons.push_back("token '" + tok + "' in un intent (+3)");
                hit = true;
                break;
            }
        if (containsCI(best.summary, tok)) {
            pv.reasons.push_back("token '" + tok + "' nel sommario (+2)");
            hit = true;
        }
        if (hit && std::find(pv.matchedKeywords.begin(), pv.matchedKeywords.end(),
                             tok) == pv.matchedKeywords.end())
            pv.matchedKeywords.push_back(tok);
    }
    pv.explanation = "Anteprima locale da '" + best.id + "': azione " +
                     actionKindName(action->kind) + " su '" + action->target +
                     "', punteggio " + std::to_string(pv.score) +
                     ", confidenza " + std::to_string(pv.confidencePermille) +
                     "/1000. Solo anteprima: nulla applicato, uscita fisica bloccata" +
                     (pv.requiresConfirmation ? ", conferma richiesta." : ".");
    return pv;
}

// ---- Codec ---------------------------------------------------------------------
std::uint32_t checksum(const std::string& payload) {
    std::uint32_t h = 2166136261u; // FNV-1a 32
    for (unsigned char c : payload) {
        h ^= c;
        h *= 16777619u;
    }
    return h;
}
std::string encodeEntry(const Entry& e) { return wrap("LCP1\n" + entryLines(e)); }
std::string encodeBundle(const std::vector<Entry>& entries) {
    std::string payload = "LCB1|" + std::to_string(entries.size()) + "\n";
    for (const auto& e : entries) payload += entryLines(e);
    return wrap(payload);
}
std::string encodeBundle(const Registry& r) { return encodeBundle(r.entries()); }
Corruption classify(const std::string& blob) { return parseBlob(blob).corruption; }
std::optional<Entry> decodeEntry(const std::string& blob) {
    Parsed p = parseBlob(blob);
    if (p.corruption != Corruption::Ok || p.isBundle || p.entries.size() != 1)
        return std::nullopt;
    return p.entries[0];
}
std::optional<std::vector<Entry>> decodeBundle(const std::string& blob) {
    Parsed p = parseBlob(blob);
    if (p.corruption != Corruption::Ok || !p.isBundle) return std::nullopt;
    return p.entries;
}

// ---- Demo seed ------------------------------------------------------------------
Registry demoRegistry() {
    Registry reg;
    reg.add(makeEntry(
        "patch-basics", "Patch di base", EntryKind::Article, Topic::Patch, "it",
        29000000, 2, 46, 120, 840, true, false, false,
        "Come assegnare fixture agli universi e controllare gli indirizzi DMX.",
        {"patch", "universo", "indirizzo"},
        {"come faccio il patch", "assegna le fixture"},
        {act("explain-patch", ActionKind::Explain, "patch-page", 920, false, false),
         act("open-patch", ActionKind::Navigate, "patch-page", 880, false, false)},
        {preset("concise-it", "Risposta concisa", PresetKind::Tone, 2, 256),
         preset("patch-checklist", "Checklist patch", PresetKind::Checklist, 3, 512)}));
    reg.add(makeEntry(
        "cue-playback", "Playback cue passo passo", EntryKind::Recipe,
        Topic::Playback, "it", 29010000, 3, 44, 86, 620, false, false, false,
        "Ricetta conversazionale per preparare e avanzare le cue in playback.",
        {"cue", "playback", "go"},
        {"avvia la cue", "vai alla prossima cue"},
        {act("preview-cue", ActionKind::Preview, "playback-page", 900, true, true),
         act("apply-cue", ActionKind::ApplyIntent, "playback-page", 840, true, true)},
        {preset("cue-shortcut", "Scorciatoia cue", PresetKind::Shortcut, 1, 128)}));
    reg.add(makeEntry(
        "fx-sinus", "Sinus effect recipe", EntryKind::Recipe, Topic::Effects, "en",
        29020000, 4, 42, 54, 310, false, false, false,
        "Build a sinus movement effect with phase spread across fixtures.",
        {"effect", "sinus", "phase"},
        {"create a sinus effect", "add movement"},
        {act("suggest-fx", ActionKind::Suggest, "effects-page", 860, true, true),
         act("preview-fx", ActionKind::Preview, "effects-page", 890, true, true)},
        {preset("fx-prompt", "Effect prompt", PresetKind::Prompt, 3, 640)}));
    reg.add(makeEntry(
        "safety-output", "Sicurezza: uscita fisica bloccata", EntryKind::Article,
        Topic::Safety, "it", 29030000, 1, 50, 200, 990, true, true, false,
        "In demo nessuna uscita fisica: il copilot propone solo anteprime locali.",
        {"sicurezza", "output", "bloccato"},
        {"perche output bloccato", "sicurezza demo"},
        {act("explain-safety", ActionKind::Explain, "safety-page", 980, false, false)},
        {preset("safety-tone", "Tono sicurezza", PresetKind::Tone, 2, 320)}));
    reg.add(makeEntry(
        "template-diagnosi", "Template diagnosi guasti", EntryKind::Recipe,
        Topic::Troubleshooting, "it", 29040000, 3, 40, 0, 0, false, false, true,
        "Template riutilizzabile per diagnosticare problemi di segnale e fixture.",
        {"diagnosi", "errore", "segnale"},
        {"diagnostica il problema", "fixture non risponde"},
        {act("diagnose-signal", ActionKind::Diagnose, "diagnostics-page", 870, true,
             true)},
        {preset("diag-checklist", "Checklist diagnosi", PresetKind::Checklist, 4, 768)}));
    reg.add(makeEntry(
        "template-help", "Copilot help template", EntryKind::Article,
        Topic::AiCopilot, "en", 29050000, 1, 38, 0, 0, false, false, true,
        "Reusable help article template for local copilot answers.",
        {"copilot", "help", "guida"},
        {"how does copilot help", "guida copilot"},
        {act("teach-copilot", ActionKind::Teach, "copilot-page", 850, true, true)},
        {preset("help-prompt", "Help prompt", PresetKind::Prompt, 3, 512)}));
    return reg;
}

std::vector<Entry> demoImportEntries() {
    return {
        makeEntry("programmer-color", "Colore nel programmer", EntryKind::Article,
                  Topic::Programmer, "it", 29060000, 2, 43, 12, 90, false, false,
                  false, "Impostare colore e palette dal programmer in anteprima.",
                  {"colore", "palette", "programmer"},
                  {"imposta il colore"},
                  {act("suggest-color", ActionKind::Suggest, "programmer-page", 870,
                       true, true)},
                  {preset("color-tone", "Tono colore", PresetKind::Tone, 2, 256)}),
        makeEntry("fixture-profile", "Profilo fixture", EntryKind::Recipe,
                  Topic::Fixtures, "it", 29070000, 3, 41, 9, 60, false, false, false,
                  "Creare un profilo fixture locale con canali e modi.",
                  {"fixture", "profilo", "canali"},
                  {"crea profilo fixture"},
                  {act("preview-profile", ActionKind::Preview, "fixtures-page", 880,
                       true, true)},
                  {preset("profile-checklist", "Checklist profilo",
                          PresetKind::Checklist, 3, 512)}),
    };
}

} // namespace lumen::copdata

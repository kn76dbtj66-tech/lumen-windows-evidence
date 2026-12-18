#pragma once
// S30.91 copdata — Copilot data depth (Nova).
// Deterministic, fully local/offline model only: knowledge/help article +
// conversation recipe registry (topics, intent phrases, validated action
// intents), presets/templates, import/export merge policies, keyword-scored
// search/filter/sort, validation taxonomy, checksummed codec, batch ops and
// AI intent preview with explainability. No cloud, no real language model,
// no network, no physical DMX/TX/RDM/laser output: every action intent is
// preview-only data and must carry physicalOutputBlocked=true.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::copdata {

inline constexpr int kSchemaVersion = 1;
inline constexpr std::size_t kMaxEntries = 1024;
inline constexpr std::size_t kMaxActions = 32;
inline constexpr std::size_t kMaxIntents = 32;
inline constexpr std::size_t kMaxPresets = 64;
inline constexpr std::size_t kMaxKeywords = 16;
inline constexpr std::size_t kMaxTitleLen = 96;
inline constexpr std::size_t kMaxSummaryLen = 512;
inline constexpr std::size_t kMaxNameLen = 64;
inline constexpr std::size_t kMaxIdLen = 48;
inline constexpr std::size_t kMaxKeywordLen = 32;
inline constexpr std::size_t kMaxIntentLen = 96;
inline constexpr std::size_t kMaxTargetLen = 64;

enum class Topic {
    Patch, Programmer, Playback, Effects, Fixtures,
    ShowFile, Safety, Troubleshooting, AiCopilot, Other
};
inline constexpr std::size_t kTopicCount = 10;
enum class EntryKind { Article, Recipe };
enum class ActionKind { Explain, Navigate, Suggest, Preview, ApplyIntent, Teach, Diagnose };
inline constexpr std::size_t kActionKindCount = 7;
enum class PresetKind { Prompt, Tone, Checklist, Shortcut };
enum class Severity { Info, Warning, Error, Fatal };
enum class SortBy { Relevance, Title, Updated, Usage, Rating, Difficulty };
enum class ConflictPolicy { Skip, Replace, Rename };
enum class AddResult { Added, DuplicateId, Invalid, Full };

enum class Issue {
    None, EmptyTitle, TitleTooLong, BadId, BadSchema, EmptySummary,
    SummaryTooLong, AuthorTooLong, BadLocale, ControlChars, TimeOrder,
    NegativeTime, DifficultyOutOfRange, RatingOutOfRange, VotesOutOfRange,
    UsageOutOfRange, TooManyKeywords, BadKeyword, DuplicateKeyword,
    TooManyIntents, EmptyIntent, IntentTooLong, DuplicateIntent,
    TooManyActions, DuplicateActionId, BadActionId, EmptyTarget,
    TargetTooLong, ConfidenceOutOfRange, PhysicalOutputNotBlocked,
    UnsafeApplyIntent, LowConfidenceAction, NoActions, NoIntents,
    NoKeywords, TooManyPresets, DuplicatePresetId, BadPresetId,
    EmptyPresetName, PresetNameTooLong, PresetVerbosityOutOfRange,
    PresetTokensOutOfRange, TemplateWithUsage, DuplicateEntryId
};

enum class Corruption {
    Ok, Empty, BadMagic, UnsupportedSchema, Truncated, ChecksumMismatch,
    MalformedLine, UnknownEnum, BadNumber, OutOfRange, DuplicateId, TrailingData
};
inline constexpr std::size_t kCorruptionCount = 12;

// A validated action intent: data only. It can be previewed and explained,
// never executed by this module. physicalOutputBlocked must stay true.
struct ActionIntent {
    std::string id;
    ActionKind kind = ActionKind::Explain;
    std::string target;              // logical page/feature id, never a device
    int confidencePermille = 0;      // [0,1000]
    bool requiresConfirmation = false;
    bool undoable = false;
    bool physicalOutputBlocked = true;
    bool operator==(const ActionIntent&) const = default;
};

// Copilot response preset/template fragment attached to an entry.
struct Preset {
    std::string id, name;
    PresetKind kind = PresetKind::Prompt;
    int verbosity = 3;   // [1,5]
    int maxTokens = 512; // [0,8192] local budget hint only
    bool operator==(const Preset&) const = default;
};

struct Entry {
    std::string id, title, summary, author;
    EntryKind kind = EntryKind::Article;
    Topic topic = Topic::Other;
    std::string locale = "it"; // "it" | "en"
    int schemaVersion = kSchemaVersion;
    std::int64_t createdMin = 0;  // deterministic epoch minutes, >= 0
    std::int64_t modifiedMin = 0; // >= createdMin
    int difficulty = 1;           // [1,5]
    int ratingTenths = 0;         // [0,50] -> 0.0..5.0
    int helpfulVotes = 0;         // [0,1000000]
    int usageCount = 0;           // [0,1000000]
    bool favorite = false;
    bool locked = false;
    bool isTemplate = false;
    std::vector<std::string> keywords;
    std::vector<std::string> intents; // example user phrases
    std::vector<ActionIntent> actions;
    std::vector<Preset> presets;
    bool operator==(const Entry&) const = default;
};

struct IssueRecord {
    Issue issue = Issue::None;
    Severity severity = Severity::Error;
    std::string subjectId; // entry/action/preset id, empty = entry level
    std::string detail;
};

struct Report {
    std::vector<IssueRecord> issues;
    std::size_t count(Severity s) const;
    bool ok() const;    // no Error/Fatal
    bool fatal() const;
    int score() const;  // 100 clean, floored at 0
    bool has(Issue i) const;
};

struct Query {
    std::string text; // keyword-scored, case-insensitive
    std::optional<Topic> topic;
    std::optional<EntryKind> kind;
    std::string locale;  // empty = any
    std::string keyword; // exact keyword, case-insensitive; empty = any
    bool favoritesOnly = false;
    bool templatesOnly = false;
    bool unlockedOnly = false;
    bool confirmationOnly = false; // has an action requiring confirmation
    int minRatingTenths = 0;
    int maxDifficulty = 5;
    int minScore = 1; // applies only when text is non-empty
    SortBy sortBy = SortBy::Relevance;
    bool ascending = false; // ignored for Relevance (always best first)
};

struct SearchHit {
    std::string id;
    int score = 0;
    bool operator==(const SearchHit&) const = default;
};

struct Stats {
    std::size_t entries = 0, articles = 0, recipes = 0, templates = 0;
    std::size_t favorites = 0, locked = 0;
    std::size_t actions = 0, presets = 0, keywords = 0, intents = 0;
    std::size_t confirmationActions = 0, blockedActions = 0;
    std::int64_t totalUsage = 0, totalHelpful = 0;
    std::size_t byTopic[kTopicCount] = {};
    double ratingSumTenths = 0.0;
    double averageRating() const; // 0..5, 0 when empty
};

struct ImportReport {
    std::size_t added = 0, replaced = 0, skipped = 0, renamed = 0, rejected = 0;
    std::vector<std::string> finalIds; // ids as stored, input order, accepted only
};

struct BatchReport {
    std::size_t requested = 0, changed = 0, skippedLocked = 0;
    std::size_t notFound = 0, invalid = 0, unchanged = 0;
};

// Explainable preview of what the local copilot would propose. Never applied.
struct IntentPreview {
    bool matched = false;
    bool applied = false;                 // always false in this model
    bool physicalOutputBlocked = true;    // always true
    bool requiresConfirmation = true;
    bool undoable = false;
    std::string entryId, entryTitle, matchedIntent;
    std::string actionId, target;
    ActionKind actionKind = ActionKind::Explain;
    int score = 0;
    int confidencePermille = 0;           // [0,1000]
    std::vector<std::string> matchedKeywords;
    std::vector<std::string> reasons;     // per-field score explainability
    std::vector<std::string> alternatives; // other candidate entry ids
    std::string explanation;
};

class Registry {
public:
    AddResult add(const Entry& e); // validates; case-insensitive id uniqueness
    bool remove(const std::string& id); // locked entries protected
    const Entry* find(const std::string& id) const; // case-insensitive
    bool contains(const std::string& id) const { return find(id) != nullptr; }
    std::size_t size() const { return entries_.size(); }
    bool empty() const { return entries_.empty(); }
    const std::vector<Entry>& entries() const { return entries_; }
    void clear() { entries_.clear(); }

    std::optional<Entry> clone(const std::string& id, const std::string& newId,
                               const std::string& newTitle, std::int64_t nowMin) const;
    // Instantiate a template as a fresh entry: usage/votes reset, favorite off.
    std::optional<Entry> instantiateTemplate(const std::string& templateId,
                                             const std::string& newId,
                                             const std::string& newTitle,
                                             std::int64_t nowMin) const;
    // Extract a reusable template: usage/votes reset, locked/favorite off.
    std::optional<Entry> extractTemplate(const std::string& entryId,
                                         const std::string& newId,
                                         const std::string& newTitle,
                                         std::int64_t nowMin) const;

    std::vector<SearchHit> search(const Query& q) const; // sorted, id tie-break
    Stats stats() const;
    Report validateAll() const;
    ImportReport importEntries(const std::vector<Entry>& incoming, ConflictPolicy policy);
    std::vector<Entry> exportSelection(const std::vector<std::string>& ids) const;

    // Batch ops; locked entries are never mutated/removed.
    BatchReport batchSetFavorite(const std::vector<std::string>& ids, bool value);
    BatchReport batchAddKeyword(const std::vector<std::string>& ids,
                                const std::string& keyword);
    BatchReport batchSetTopic(const std::vector<std::string>& ids, Topic topic);
    BatchReport batchRemove(const std::vector<std::string>& ids);

    IntentPreview previewIntent(const std::string& text) const;
    bool operator==(const Registry& o) const { return entries_ == o.entries_; }

private:
    Entry* findMutable(const std::string& id);
    std::vector<Entry> entries_;
};

std::string topicName(Topic t);
std::optional<Topic> parseTopic(const std::string& s); // case-insensitive
std::string entryKindName(EntryKind k);
std::optional<EntryKind> parseEntryKind(const std::string& s);
std::string actionKindName(ActionKind k);
std::optional<ActionKind> parseActionKind(const std::string& s);
std::string presetKindName(PresetKind k);
std::optional<PresetKind> parsePresetKind(const std::string& s);
std::string issueName(Issue i);
std::string corruptionName(Corruption c);
std::string severityName(Severity s);
bool validId(const std::string& id);
bool validKeyword(const std::string& keyword);
bool hasKeyword(const Entry& e, const std::string& keyword); // case-insensitive
const ActionIntent* findAction(const Entry& e, const std::string& id);
const Preset* findPreset(const Entry& e, const std::string& id);
std::vector<std::string> tokenize(const std::string& text); // lower, alnum runs
int scoreEntry(const Entry& e, const std::string& text);   // keyword scoring
bool matchesQuery(const Entry& e, const Query& q);

Report validate(const Entry& e);

// Codec: "LCP1" single entry / "LCB1" bundle header, escaped pipe lines
// (E| entry, K| keyword, I| intent, A| action, R| preset),
// FNV-1a checksum trailer "C|xxxxxxxx".
std::string encodeEntry(const Entry& e);
std::string encodeBundle(const std::vector<Entry>& entries);
std::string encodeBundle(const Registry& r);
Corruption classify(const std::string& blob);
std::optional<Entry> decodeEntry(const std::string& blob); // strict, LCP1 only
std::optional<std::vector<Entry>> decodeBundle(const std::string& blob); // strict, LCB1 only
std::uint32_t checksum(const std::string& payload);

Registry demoRegistry();                   // clean seed used by demo/tests
std::vector<Entry> demoImportEntries();    // two fresh entries for import demo

} // namespace lumen::copdata

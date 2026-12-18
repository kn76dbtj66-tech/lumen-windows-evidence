#pragma once
// S29.91 teachdata — Director/Teach data depth (model only, demo).
// Teach session/example registry: style tags, situation, ratings, feedback,
// presets/templates, import/export, search/filter/sort, validation taxonomy,
// batch ops, undo/redo, AI intent preview, checksummed codec.
// Synthetic/demo data only: no real concert data, external dataset
// provenance is BLOCKED, physical output is BLOCKED. Deterministic C++20,
// zero dependencies.
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::teachdata {

enum class Situation {
    Intro, Verse, PreChorus, Chorus, Drop, Breakdown, Bridge, Outro,
    Transition, Ambient
};
enum class Feedback { None, Accepted, Rejected, Edited };
// Provenance guard: there is deliberately no external-dataset source.
enum class Source { Synthetic, UserTeach, Imported };
enum class SortKey { Registry, Name, Situation, Rating, Energy, Updated, Usage };
enum class MergePolicy { SkipExisting, ReplaceExisting, RenameIncoming };
enum class ReportFormat { Text, Csv, Markdown };

struct Example {
    std::string id;          // slug [a-z0-9][a-z0-9-_]{0,63}
    std::string name;        // 1..80 chars, no control chars
    std::string session;     // teach session, 1..48 chars, no control chars
    std::string description; // <=240 chars, no control chars
    Situation situation = Situation::Chorus;
    std::vector<std::string> styleTags; // <=16 lowercase slugs, unique
    std::vector<std::string> palette;   // 1..8 unique #RRGGBB look colors
    double energy = 0.5;     // [0,1], quantized to 0.001
    double intensity = 0.5;  // [0,1], quantized to 0.001
    double movement = 0.5;   // [0,1], quantized to 0.001
    double confidence = 0.5; // [0,1], quantized to 0.001
    int tempoBpm = 0;        // [0,300], 0 = unknown
    int rating = 0;          // [0,5], 0 = unrated
    Feedback feedback = Feedback::None;
    std::string feedbackNote; // <=240 chars, only with feedback != None
    Source source = Source::Synthetic;
    bool favorite = false;
    bool locked = false;    // locked examples reject mutation/removal/batch
    bool isTemplate = false;
    bool builtin = false;   // builtin implies isTemplate
    int updatedDay = 0;     // deterministic day number [0, 100000]
    int usageCount = 0;     // [0, 1000000]
    bool operator==(const Example&) const = default;
};

// Validation issue taxonomy.
enum class IssueCode {
    BadId, BadName, BadSession, BadDescription, BadStyleTag, DuplicateStyleTag,
    TooManyStyleTags, BadPalette, DuplicatePalette, PaletteSize,
    EnergyOutOfRange, IntensityOutOfRange, MovementOutOfRange,
    ConfidenceOutOfRange, TempoOutOfRange, RatingOutOfRange,
    BadFeedbackNote, FeedbackNoteWithoutFeedback, BuiltinNotTemplate,
    DayOutOfRange, UsageOutOfRange, DuplicateId
};
struct Issue {
    IssueCode code;
    std::string field;
    std::string message;
    bool operator==(const Issue&) const = default;
};

struct Filter {
    std::string query; // case-insensitive substring: id/name/session/description/tags/situation/feedback/source
    std::string tag;   // exact style tag, case-insensitive
    std::string session; // exact session, case-insensitive
    std::optional<Situation> situation;
    std::optional<Feedback> feedback;
    bool favoritesOnly = false;
    bool templatesOnly = false;
    bool builtinOnly = false;
    int minRating = 0;
    double minEnergy = 0.0;
    double maxEnergy = 1.0;
    SortKey sort = SortKey::Registry;
    bool ascending = true;
};

struct BatchResult {
    int changed = 0;
    int missing = 0;
    int skippedLocked = 0;
};

struct ImportResult {
    int added = 0;
    int replaced = 0;
    int renamed = 0;
    int skipped = 0;  // existing id (skip policy) or locked target (replace)
    int invalid = 0;  // 1 when the whole payload was rejected, registry untouched
};

struct Stats {
    std::size_t total = 0;
    std::size_t templates = 0;
    std::size_t favorites = 0;
    std::size_t rated = 0;
    std::size_t accepted = 0;
    std::size_t rejected = 0;
    std::size_t edited = 0;
    std::size_t sessions = 0;           // distinct teach sessions
    std::size_t situationsCovered = 0;  // distinct situations present
    double averageRating = 0.0;         // over rated examples only
    double averageEnergy = 0.0;
    std::string mostUsedId;  // empty when registry is empty
    std::string bestRatedId; // empty when nothing is rated
};

struct A11yNode {
    std::string id;
    std::string label;
    std::string role;
    std::string description;
    bool focusable = true;
    bool selected = false;
};

// AI-native hook: applying a teach example is only ever a validated,
// previewable intent. Physical output stays BLOCKED in demo mode.
struct Intent {
    bool valid = false;
    std::string exampleId;
    double confidence = 0.0;
    std::string explanation;
    bool requiresOutputEnable = true;
    bool physicalOutputBlocked = true;
};

struct TeachStats {
    int accepted = 0;
    int rejected = 0;
    int edited = 0;
};

std::string situationName(Situation situation);
std::optional<Situation> parseSituation(std::string_view text);
std::string feedbackName(Feedback feedback);
std::optional<Feedback> parseFeedback(std::string_view text);
std::string sourceName(Source source);
std::optional<Source> parseSource(std::string_view text);
std::string issueCodeName(IssueCode code);
bool validColor(std::string_view text); // #RRGGBB
std::vector<Issue> validateExample(const Example& example);
bool validExample(const Example& example);
// Whole-set validation: per-example issues plus DuplicateId detection.
std::vector<std::pair<std::string, std::vector<Issue>>>
validateSet(const std::vector<Example>& examples);
// Synthetic factory teach templates (demo data only, no concert dataset).
std::vector<Example> builtinTemplates();

class Registry {
public:
    // Example registry CRUD (undoable). Locked examples reject mutation.
    bool add(Example example);
    bool remove(std::string_view id);
    bool rename(std::string_view id, std::string name);
    bool duplicate(std::string_view id, std::string newId);
    const Example* find(std::string_view id) const;
    std::size_t size() const { return examples_.size(); }
    bool empty() const { return examples_.empty(); }
    const std::vector<Example>& examples() const { return examples_; }
    std::vector<std::string> ids() const;

    // Single-example edits (undoable, locked-safe, validated).
    bool setFavorite(std::string_view id, bool value);
    bool setLocked(std::string_view id, bool value); // unlocking always allowed
    bool setTemplate(std::string_view id, bool value);
    bool setSession(std::string_view id, std::string session);
    bool setDescription(std::string_view id, std::string description);
    bool setSituation(std::string_view id, Situation situation);
    bool setStyleTags(std::string_view id, std::vector<std::string> tags);
    bool addStyleTag(std::string_view id, std::string tag);
    bool removeStyleTag(std::string_view id, std::string_view tag);
    bool setPalette(std::string_view id, std::vector<std::string> palette);
    bool setEnergy(std::string_view id, double value);
    bool setIntensity(std::string_view id, double value);
    bool setMovement(std::string_view id, double value);
    bool setConfidence(std::string_view id, double value);
    bool setTempo(std::string_view id, int bpm);
    bool setRating(std::string_view id, int rating);
    bool setFeedback(std::string_view id, Feedback feedback, std::string note = "");
    bool recordUse(std::string_view id, int day); // usageCount+1, updatedDay=day
    bool move(std::string_view id, std::size_t newIndex); // registry reorder

    // Templates: load synthetic factory set (existing ids skipped), then
    // instantiate a template as an editable, unrated user example.
    int loadTemplates();
    bool instantiateTemplate(std::string_view templateId, std::string newId,
                             std::string name, int day);

    // Search / filter / sort.
    std::vector<std::string> search(const Filter& filter) const;
    std::vector<std::pair<std::string, int>> sessions() const; // name-sorted counts
    std::vector<std::pair<std::string, int>> styleTags() const; // name-sorted counts
    std::vector<std::pair<std::string, int>> situations() const; // name-sorted counts
    Stats stats() const;
    std::vector<std::pair<std::string, std::vector<Issue>>> validateAll() const;

    // Batch operations over explicit ids; locked examples are skipped.
    // changed counts examples whose value actually changed.
    BatchResult batchSetFavorite(const std::vector<std::string>& ids, bool value);
    BatchResult batchAddStyleTag(const std::vector<std::string>& ids, std::string tag);
    BatchResult batchRemoveStyleTag(const std::vector<std::string>& ids, std::string_view tag);
    BatchResult batchMoveSession(const std::vector<std::string>& ids, std::string session);
    BatchResult batchSetRating(const std::vector<std::string>& ids, int rating);
    BatchResult batchPrefixName(const std::vector<std::string>& ids, std::string_view prefix);
    BatchResult batchDelete(const std::vector<std::string>& ids);

    // Print/report model: deterministic text, CSV or Markdown table.
    std::string report(ReportFormat format, const Filter& filter = Filter{}) const;

    // Import/export: same checksummed text profile as the codec.
    // exportText with empty ids exports everything; unknown ids are skipped.
    std::string exportText(const std::vector<std::string>& ids = {}) const;
    // Parse is all-or-nothing; merging then follows the policy per example.
    ImportResult importText(std::string_view text, MergePolicy policy);

    // Accessibility hooks.
    std::vector<A11yNode> a11yNodes() const;
    std::string announce(std::string_view id) const;

    // Undo / redo of registry mutations (capped history).
    bool undo();
    bool redo();
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }

    // AI hooks (read/suggest/preview/apply/teach/explain; never direct
    // output). read = search()/stats()/examples(); suggest =
    // proposeForSituation(); preview = proposeApply(); apply =
    // applyIntent(); teach = teach(); explain = explainIntent().
    Intent proposeApply(std::string_view id) const;
    // Best accepted/rated example for a situation (deterministic tie-breaks);
    // rejected examples are never proposed.
    Intent proposeForSituation(Situation situation, int minRating = 0) const;
    // Apply hook: the only mutation an AI intent may cause here is
    // recording the use of a validated example (usageCount/updatedDay,
    // undoable). Rejected, locked or missing examples and out-of-range
    // days are refused with an invalid intent and no mutation. Physical
    // output stays BLOCKED and requiresOutputEnable stays true: applying
    // a teach example never drives DMX/network/laser output.
    Intent applyIntent(std::string_view id, int day);
    // Explain hook: announce() inputs (session/situation/rating/feedback)
    // plus the preview intent verdict, confidence and safety envelope.
    std::string explainIntent(std::string_view id) const;
    bool teach(std::string_view id, bool accepted, bool edited = false);
    TeachStats teachStats() const { return teach_; }

    // Deterministic text codec with checksum; decode is all-or-nothing
    // and replaces the whole registry (history and teach counters cleared).
    std::string encode() const;
    bool decode(std::string_view text);

private:
    void pushHistory();
    void pushSnapshot(std::vector<Example> snapshot);
    bool commitEdit(std::size_t index, Example copy); // locked-safe, validated, undoable
    Example* findMut(std::string_view id);
    std::optional<std::size_t> indexOf(std::string_view id) const;
    static std::optional<std::vector<Example>> parseProfile(std::string_view text);
    static std::string encodeExamples(const std::vector<Example>& examples);

    std::vector<Example> examples_;
    std::vector<std::vector<Example>> undo_;
    std::vector<std::vector<Example>> redo_;
    TeachStats teach_;
};

} // namespace lumen::teachdata

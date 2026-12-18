#pragma once
// S03.91 showdata — Show File & Persistence data depth (Nova).
// Deterministic model only: show-file metadata / template registry,
// presets, import/export with conflict policies, search/filter/sort,
// checksummed encode/decode of profiles and bundles. No file I/O, no
// physical output, no network.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::showdata {

inline constexpr int kSchemaVersion = 1;
inline constexpr std::size_t kMaxProfiles = 1024;
inline constexpr std::size_t kMaxPresets = 512;
inline constexpr std::size_t kMaxTags = 16;
inline constexpr std::size_t kMaxTitleLen = 96;
inline constexpr std::size_t kMaxNameLen = 64;
inline constexpr std::size_t kMaxIdLen = 48;
inline constexpr std::size_t kMaxTagLen = 32;

enum class Category { Concert, Theatre, Touring, Corporate, Festival, Club, Broadcast, Other };
inline constexpr std::size_t kCategoryCount = 8;
enum class PresetKind { All, Dimmer, Position, Color, Beam, Fx };
enum class Severity { Info, Warning, Error, Fatal };
enum class SortBy { Title, Created, Modified, Size, Fixtures, Cues, Rating };
enum class ConflictPolicy { Skip, Replace, Rename };
enum class AddResult { Added, DuplicateId, Invalid, Full };

enum class Issue {
    None, EmptyTitle, TitleTooLong, BadId, BadSchema, AuthorTooLong,
    VenueTooLong, ControlChars, TimeOrder, NegativeTime, FixturesOutOfRange,
    UniversesOutOfRange, CuesOutOfRange, SizeOutOfRange, RatingOutOfRange,
    TooManyTags, BadTag, DuplicateTag, TooManyPresets, DuplicatePresetId,
    BadPresetId, EmptyPresetName, PresetNameTooLong, PresetFixturesOutOfRange,
    PresetValuesOutOfRange, TemplateWithCues, NoPresets, DuplicateProfileId
};

enum class Corruption {
    Ok, Empty, BadMagic, UnsupportedSchema, Truncated, ChecksumMismatch,
    MalformedLine, UnknownEnum, BadNumber, OutOfRange, DuplicateId, TrailingData
};
inline constexpr std::size_t kCorruptionCount = 12;

struct Preset {
    std::string id, name;
    PresetKind kind = PresetKind::All;
    int fixtureCount = 0; // [0,10000]
    int valueCount = 0;   // stored attribute values [0,1000000]
    bool operator==(const Preset&) const = default;
};

struct Profile {
    std::string id, title, author, venue;
    Category category = Category::Concert;
    int schemaVersion = kSchemaVersion;
    std::int64_t createdMin = 0;  // deterministic epoch minutes, >= 0
    std::int64_t modifiedMin = 0; // >= createdMin
    int fixtureCount = 0;  // [0,10000]
    int universeCount = 0; // [0,256]
    int cueCount = 0;      // [0,100000]
    std::int64_t sizeBytes = 0; // [0, 2^31)
    int ratingTenths = 0;  // [0,50] -> 0.0..5.0
    bool favorite = false;
    bool locked = false;
    bool isTemplate = false;
    std::vector<std::string> tags;
    std::vector<Preset> presets;
    bool operator==(const Profile&) const = default;
};

struct IssueRecord {
    Issue issue = Issue::None;
    Severity severity = Severity::Error;
    std::string subjectId; // profile/preset id, empty = profile level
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
    std::string text; // case-insensitive substring: id/title/author/venue/tags
    std::optional<Category> category;
    std::string tag;  // exact tag, case-insensitive; empty = any
    bool favoritesOnly = false;
    bool templatesOnly = false;
    bool showsOnly = false;
    bool unlockedOnly = false;
    int minFixtures = 0;
    int minRatingTenths = 0;
    std::int64_t maxSizeBytes = -1; // -1 = unbounded
    SortBy sortBy = SortBy::Modified;
    bool ascending = false;
};

struct Stats {
    std::size_t profiles = 0, templates = 0, favorites = 0, locked = 0;
    std::size_t presets = 0, tags = 0;
    std::int64_t totalSizeBytes = 0, totalCues = 0, totalFixtures = 0;
    std::size_t byCategory[kCategoryCount] = {};
    double ratingSumTenths = 0.0;
    double averageRating() const; // 0..5, 0 when empty
};

struct ImportReport {
    std::size_t added = 0, replaced = 0, skipped = 0, renamed = 0, rejected = 0;
    std::vector<std::string> finalIds; // ids as stored, in input order (accepted only)
};

class Registry {
public:
    AddResult add(const Profile& p); // validates; case-insensitive id uniqueness
    bool remove(const std::string& id);
    const Profile* find(const std::string& id) const; // case-insensitive
    bool contains(const std::string& id) const { return find(id) != nullptr; }
    std::size_t size() const { return profiles_.size(); }
    bool empty() const { return profiles_.empty(); }
    const std::vector<Profile>& profiles() const { return profiles_; }
    void clear() { profiles_.clear(); }

    // Copy an existing profile under a new id/title (presets/tags kept).
    std::optional<Profile> clone(const std::string& id, const std::string& newId,
                                 const std::string& newTitle, std::int64_t nowMin) const;
    // Instantiate a template as a fresh show: cues reset, favorite cleared.
    std::optional<Profile> instantiateTemplate(const std::string& templateId,
                                               const std::string& newId,
                                               const std::string& newTitle,
                                               std::int64_t nowMin) const;
    // Extract a reusable template from a show: cues reset, locked cleared.
    std::optional<Profile> extractTemplate(const std::string& showId,
                                           const std::string& newId,
                                           const std::string& newTitle,
                                           std::int64_t nowMin) const;

    std::vector<std::string> search(const Query& q) const; // ids, sorted, id tie-break
    Stats stats() const;
    Report validateAll() const; // per-profile + duplicate-id across registry
    ImportReport importProfiles(const std::vector<Profile>& incoming, ConflictPolicy policy);
    std::vector<Profile> exportSelection(const std::vector<std::string>& ids) const;
    bool operator==(const Registry& o) const { return profiles_ == o.profiles_; }

private:
    std::vector<Profile> profiles_;
};

std::string categoryName(Category c);
std::optional<Category> parseCategory(const std::string& s); // case-insensitive
std::string presetKindName(PresetKind k);
std::optional<PresetKind> parsePresetKind(const std::string& s);
std::string issueName(Issue i);
std::string corruptionName(Corruption c);
std::string severityName(Severity s);
bool validId(const std::string& id);
bool hasTag(const Profile& p, const std::string& tag); // case-insensitive
const Preset* findPreset(const Profile& p, const std::string& id);
bool matchesQuery(const Profile& p, const Query& q);

Report validate(const Profile& p);

// Codec: "LSF1" single profile / "LSB1" bundle header, escaped pipe lines
// (P| profile, T| tag, R| preset), FNV-1a checksum trailer "C|xxxxxxxx".
std::string encodeProfile(const Profile& p);
std::string encodeBundle(const std::vector<Profile>& profiles);
std::string encodeBundle(const Registry& r);
Corruption classify(const std::string& blob);
std::optional<Profile> decodeProfile(const std::string& blob); // strict, LSF1 only
std::optional<std::vector<Profile>> decodeBundle(const std::string& blob); // strict, LSB1 only
std::uint32_t checksum(const std::string& payload);

Registry demoRegistry();                    // clean seed used by demo/tests
std::vector<Profile> demoImportProfiles();  // two fresh profiles for import demo

} // namespace lumen::showdata

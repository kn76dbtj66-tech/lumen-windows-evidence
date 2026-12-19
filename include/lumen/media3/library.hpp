#pragma once
// LUMEN media3 — content-library depth on top of media2::ContentLibrary:
// boolean/fuzzy search with ranking, rule trees, batch ingest with conflict
// policies, hierarchical collections, typed custom metadata, usage graph,
// integrity audit + repair plan, proxy/cache planning, asset revisions,
// near-duplicate detection and contact sheets. Metadata logic only:
// nothing here opens/decodes user media or touches physical output.
#include "lumen/media2/content.hpp"
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace lumen::media3 {

using media2::ContentLibrary;
using media2::MediaAsset;
using media2::MediaKind;

// ---- text helpers -----------------------------------------------------------
std::string slugify(const std::string& s);            // ascii, '-' separated
std::vector<std::string> tokenize(const std::string& s); // lowercase words
int levenshtein(const std::string& a, const std::string& b);
double similarity01(const std::string& a, const std::string& b); // 1 = identical
// Deterministic id from path (+checksum when known): "<slug>-<hash8>".
std::string stableAssetId(const std::string& path, std::uint64_t checksum = 0);

// ---- boolean / fielded search ----------------------------------------------
// Grammar: expr := orExpr; orExpr := andExpr (OR andExpr)*;
// andExpr := unary ((AND)? unary)*; unary := (NOT|'-') unary | '(' expr ')'
// | term. Terms: bare word (fuzzy substring over name/path/tags/notes),
// tag:x kind:video folder:show label:red codec:hap, rating>=4 dur<30
// width>=1920 height>=1080 size>1000000 plays>=3 missing:true healthy:true.
struct SearchHit {
    std::string assetId;
    double score = 0;                 // higher = better; exact > prefix > fuzzy
    std::vector<std::string> matched; // leaf terms that matched (positive side)
};
struct ParsedQuery {
    bool ok = false;
    std::string error;
    std::string normalized; // canonical re-print of the expression
};
ParsedQuery parseQuery(const std::string& text); // validation + normalization

class SearchIndex {
public:
    void build(const ContentLibrary& lib); // snapshot; rebuild after edits
    [[nodiscard]] std::size_t size() const { return assets_.size(); }
    // Empty query returns everything (score 0, name order).
    [[nodiscard]] std::vector<SearchHit> query(const std::string& text,
                                               std::size_t limit = 0) const;
    // Autocomplete over indexed tokens + tag:/kind: completions.
    [[nodiscard]] std::vector<std::string> suggest(const std::string& prefix,
                                                   std::size_t limit = 8) const;
private:
    std::vector<MediaAsset> assets_;
    std::set<std::string> vocabulary_;
};

// ---- smart rule trees --------------------------------------------------------
enum class RuleOp { All, Any, Not, Leaf };
enum class Cmp { Eq, Ne, Contains, Gt, Ge, Lt, Le, HasTag, InFolder };
// Leaf fields: name kind folder label codec rating duration width height
// size plays missing healthy tag.
struct Rule {
    RuleOp op = RuleOp::Leaf;
    std::string field, value;
    Cmp cmp = Cmp::Eq;
    std::vector<Rule> children;
    [[nodiscard]] bool matches(const MediaAsset& a) const;
    [[nodiscard]] std::string describe() const; // human-readable tree
    [[nodiscard]] std::string serialize() const;
    static std::optional<Rule> deserialize(const std::string& s);
    static Rule leaf(std::string field, Cmp cmp, std::string value);
    static Rule all(std::vector<Rule> kids);
    static Rule any(std::vector<Rule> kids);
    static Rule negate(Rule kid);
};
std::vector<const MediaAsset*> applyRule(const ContentLibrary& lib, const Rule& r);

// ---- batch ingest ------------------------------------------------------------
enum class ConflictPolicy { Skip, Replace, KeepBoth, RenameIncoming };
struct IngestOptions {
    ConflictPolicy policy = ConflictPolicy::Skip;
    std::string defaultFolder;              // applied when asset folder empty
    std::set<std::string> defaultTags;
    bool inferId = true;                    // stableAssetId when id empty
    bool skipUnhealthy = false;             // reject assets failing health()
};
struct IngestReport {
    std::size_t added = 0, skipped = 0, replaced = 0, renamed = 0, rejected = 0;
    std::vector<std::string> errors;        // "path: reason"
    std::vector<std::string> addedIds;
};
IngestReport ingestBatch(ContentLibrary& lib, std::vector<MediaAsset> items,
                         const IngestOptions& opts = {});

// ---- hierarchical collections -------------------------------------------------
struct Collection {
    std::string id, name, parentId;         // parentId "" = root
    std::set<std::string> assetIds;
    std::set<std::string> inheritedTags;    // flow down to descendants
    std::string colorLabel;
};
class CollectionTree {
public:
    bool add(Collection c, std::string* error = nullptr);
    bool remove(const std::string& id);     // children reparent to its parent
    bool move(const std::string& id, const std::string& newParentId); // cycle-safe
    [[nodiscard]] const Collection* find(const std::string& id) const;
    [[nodiscard]] std::size_t size() const { return cols_.size(); }
    [[nodiscard]] std::vector<std::string> childrenOf(const std::string& id) const;
    [[nodiscard]] std::vector<std::string> descendantsOf(const std::string& id) const;
    [[nodiscard]] std::string pathOf(const std::string& id) const; // "A/B/C"
    [[nodiscard]] std::set<std::string> assetsRecursive(const std::string& id) const;
    [[nodiscard]] std::set<std::string> effectiveTags(const std::string& id) const;
    bool addAsset(const std::string& colId, const std::string& assetId);
    bool removeAssetEverywhere(const std::string& assetId);
    [[nodiscard]] std::vector<std::string> collectionsOf(const std::string& assetId) const;
    [[nodiscard]] std::string serialize() const;
    bool deserialize(const std::string& s, std::string* error = nullptr);
private:
    std::map<std::string, Collection> cols_;
};

// ---- typed custom metadata -----------------------------------------------------
enum class FieldType { Text, Number, Bool, Date, Choice };
struct CustomFieldDef {
    std::string key, label;
    FieldType type = FieldType::Text;
    std::vector<std::string> choices;       // Choice only
    bool required = false;
    std::string defaultValue;
};
class MetadataSchema {
public:
    bool define(CustomFieldDef def, std::string* error = nullptr);
    [[nodiscard]] const CustomFieldDef* field(const std::string& key) const;
    [[nodiscard]] std::vector<std::string> keys() const;
    // Validates one value; returns error text or "" when valid.
    [[nodiscard]] std::string validateValue(const std::string& key,
                                            const std::string& value) const;
    [[nodiscard]] std::vector<std::string> validateRecord(
        const std::map<std::string, std::string>& values) const;
    [[nodiscard]] std::map<std::string, std::string> withDefaults(
        std::map<std::string, std::string> values) const;
private:
    std::map<std::string, CustomFieldDef> defs_;
};
class MetadataStore {
public:
    explicit MetadataStore(MetadataSchema schema = {}) : schema_(std::move(schema)) {}
    [[nodiscard]] const MetadataSchema& schema() const { return schema_; }
    MetadataSchema& schema() { return schema_; }
    bool set(const std::string& assetId, const std::string& key,
             const std::string& value, std::string* error = nullptr);
    [[nodiscard]] std::optional<std::string> get(const std::string& assetId,
                                                 const std::string& key) const;
    [[nodiscard]] std::map<std::string, std::string> record(const std::string& assetId) const;
    [[nodiscard]] std::vector<std::string> assetsWhere(const std::string& key,
                                                       const std::string& value) const;
    void eraseAsset(const std::string& assetId);
    [[nodiscard]] std::string serialize() const;
    bool deserialize(const std::string& s, std::string* error = nullptr);
private:
    MetadataSchema schema_;
    std::map<std::string, std::map<std::string, std::string>> data_;
};

// ---- usage graph ----------------------------------------------------------------
struct UsageRef {
    std::string assetId;
    std::string consumerKind;  // playlist|zone|cue|layer|collection|other
    std::string consumerId, consumerName;
    bool operator==(const UsageRef&) const = default;
};
class UsageIndex {
public:
    void add(UsageRef ref);                       // duplicates ignored
    void removeConsumer(const std::string& kind, const std::string& consumerId);
    void clear() { refs_.clear(); }
    [[nodiscard]] std::vector<UsageRef> usagesOf(const std::string& assetId) const;
    [[nodiscard]] std::size_t usageCount(const std::string& assetId) const;
    [[nodiscard]] std::vector<std::string> unusedAssets(const ContentLibrary& lib) const;
    // Deleting these assets would break these consumers (grouped, sorted).
    [[nodiscard]] std::map<std::string, std::vector<UsageRef>> impactOf(
        const std::vector<std::string>& assetIds) const;
    // Rebuild playlist usages from the library itself.
    void indexPlaylists(const ContentLibrary& lib);
private:
    std::vector<UsageRef> refs_;
};

// ---- audit + repair --------------------------------------------------------------
enum class Severity { Info, Warning, Error };
struct AuditIssue {
    std::string assetId, code, message, fixHint;
    Severity severity = Severity::Warning;
};
struct AuditOptions {
    std::int64_t nowUs = 0;
    std::int64_t staleAfterUs = 0;          // 0 = no staleness check
    std::int64_t proxyAboveBytes = 200'000'000; // big video without proxy
    int minVideoHeight = 0;                 // flag videos below this height
    bool flagUnused = false;                // needs UsageIndex (may be null)
};
std::vector<AuditIssue> auditLibrary(const ContentLibrary& lib,
                                     const AuditOptions& opts = {},
                                     const UsageIndex* usage = nullptr);
enum class RepairAction { Relink, GenerateProxy, ReviewDuplicate, Normalize,
                          MarkMissing, RemoveAsset, None };
struct RepairStep { std::string assetId, code; RepairAction action = RepairAction::None; };
std::vector<RepairStep> repairPlan(const std::vector<AuditIssue>& issues);
// Applies only safe, reversible steps (Normalize). Returns steps applied.
std::size_t applySafeRepairs(ContentLibrary& lib, const std::vector<RepairStep>& plan);

// ---- proxy / cache planning ---------------------------------------------------------
struct ProxyJob {
    std::string assetId;
    int srcW = 0, srcH = 0, proxyW = 0, proxyH = 0;
    std::int64_t estBytes = 0;
    double priority = 0;    // rating + playCount + recency-ish score
    std::string reason;
};
// Bitrate-model estimate (metadata only; no transcoding happens here).
std::int64_t estimateProxyBytes(const MediaAsset& a, int proxyHeight);
// Greedy by priority-per-byte until budget exhausted; already-proxied and
// stills are skipped. maxProxyHeight caps the ladder rung.
std::vector<ProxyJob> planProxies(const ContentLibrary& lib, std::int64_t budgetBytes,
                                  int maxProxyHeight = 540);
struct CacheEntry {
    std::string id;
    std::int64_t bytes = 0;
    std::int64_t lastUsedUs = 0;
    bool pinned = false;
};
struct EvictionPlan {
    std::vector<std::string> evictIds;      // LRU first, pinned never evicted
    std::int64_t bytesFreed = 0;
    bool fitsBudget = false;                // false if pinned alone exceed budget
};
EvictionPlan planEviction(std::vector<CacheEntry> entries, std::int64_t budgetBytes);

// ---- revisions -----------------------------------------------------------------------
struct FieldChange { std::string field, before, after; };
struct AssetRevision {
    int rev = 0;
    std::int64_t atUs = 0;
    std::string note;
    MediaAsset snapshot;
};
class RevisionStore {
public:
    // Records a snapshot; returns new rev number (1-based per asset).
    int record(const MediaAsset& asset, std::string note, std::int64_t atUs);
    [[nodiscard]] std::vector<AssetRevision> history(const std::string& assetId) const;
    [[nodiscard]] std::optional<AssetRevision> at(const std::string& assetId, int rev) const;
    [[nodiscard]] std::vector<FieldChange> diff(const std::string& assetId,
                                                int revA, int revB) const;
    bool rollback(ContentLibrary& lib, const std::string& assetId, int rev,
                  std::string* error = nullptr) const;
    void prune(const std::string& assetId, std::size_t keepLast);
private:
    std::map<std::string, std::vector<AssetRevision>> revs_;
};
std::vector<FieldChange> diffAssets(const MediaAsset& a, const MediaAsset& b);

// ---- near duplicates + contact sheet ---------------------------------------------------
struct NearDupGroup { std::vector<std::string> assetIds; double minSimilarity = 0; };
// Same kind, similar name (similarity >= threshold) and close duration/size.
// Exact-checksum duplicates are media2's duplicateGroups(); this catches
// re-exports like "intro_v2.mp4" vs "intro final.mp4".
std::vector<NearDupGroup> nearDuplicateGroups(const ContentLibrary& lib,
                                              double threshold = 0.72);
// Deterministic thumbnail grid: thumb colour, kind stripe, rating pips,
// missing = magenta X. No decoded media involved.
ledvideo::Frame makeContactSheet(const ContentLibrary& lib,
                                 const std::vector<std::string>& assetIds,
                                 int cols = 4, int thumbW = 96, int thumbH = 54,
                                 int gap = 4,
                                 ledvideo::Pixel background = {17, 19, 24, 255});

} // namespace lumen::media3

#pragma once
// LUMEN mcp3 — MCP depth layer (depth 3), transport-agnostic C++ core.
//
// Depth over tools/mcp (stdio v1) and tools/mcp2 (Python server v2): the same
// safety contract, as a reusable in-process library any transport (stdio,
// localhost HTTP, in-app copilot) can sit on. Offline, zero-cost, demo-only:
// there is NO physical DMX/network output path here, and tools/ops targeting
// output/transmit collections are rejected by construction.
//
// Three systems, all deterministic and clock-injected (nowMs parameters):
//  1. Tools  — registry of typed tool descriptors (EN/IT titles, JSON-Schema-
//     shaped params, annotations, required scope + minimum mode), argument
//     validation with localized diagnostics, ranked search, cursor
//     pagination, deprecation, and a built-in catalog mirroring mcp2.
//  2. Auth   — principals with scopes, SHA-256-hashed bearer tokens compared
//     in constant time, expiry, allow/deny tool globs (deny wins), server
//     modes (readonly < draft < full) as defence-in-depth, token-bucket
//     rate limiting with retryAfter, failed-auth lockout, anonymous policy.
//  3. Drafts — draft transactions over a virtual show model: atomic validated
//     ops, optimistic-concurrency baseRevision, idempotency keys, TTL expiry,
//     preview diff, confirm/reject (optional separation of duties), Teach
//     feedback, rollback snapshots as new revisions, hash-chained audit log
//     with tamper detection, JSON persistence round-trip.
//
// AI-native contract: an AI may read/suggest/explain and create *pending*
// drafts only. Applying a change always goes preview -> draft -> human
// confirm; there is no direct-mutation tool. Every call is audited.
#include "lumen/core/json.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::mcp3 {

using Json = core::json::Value;
using Clock = std::int64_t;  // milliseconds, injected by caller

enum class Lang { En, It };
Lang parseLang(const std::string& tag);  // "it", "it-IT", "italiano", else En
std::string fold(const std::string& s);  // lowercase + strip Latin diacritics
bool globMatch(const std::string& pattern, const std::string& value);  // * ? only

// --------------------------------------------------------------------- modes
enum class Mode { ReadOnly = 0, Draft = 1, Full = 2 };
const char* modeName(Mode m);
std::optional<Mode> modeFromName(const std::string& s);

// -------------------------------------------------------------------- scopes
enum class Scope : std::uint32_t {
    None = 0, Read = 1u << 0, Draft = 1u << 1, Confirm = 1u << 2,
    Rollback = 1u << 3, Audit = 1u << 4, Teach = 1u << 5, Admin = 1u << 6,
};
using ScopeSet = std::uint32_t;
constexpr ScopeSet scopeBit(Scope s) { return static_cast<ScopeSet>(s); }
bool hasScope(ScopeSet set, Scope s);  // Admin implies every scope
const char* scopeName(Scope s);
std::optional<Scope> scopeFromName(const std::string& s);
ScopeSet parseScopes(const std::string& csv, bool* ok = nullptr);  // "read,draft"
std::string scopeList(ScopeSet set);                               // "read,draft"

// --------------------------------------------------------------------- tools
enum class ParamType { String, Number, Integer, Bool, Object, Array, Any };
const char* paramTypeName(ParamType t);

struct ToolParam {
    std::string name;
    ParamType type = ParamType::String;
    bool required = false;
    std::string descriptionEn, descriptionIt;
    std::vector<std::string> enumValues;      // String params only
    bool hasRange = false;
    double minValue = 0, maxValue = 0;        // Number/Integer
    std::size_t maxLength = 0;                // String, 0 = unbounded
    Json defaultValue;                        // null = no default
    bool hasDefault = false;
};

struct ToolAnnotations {
    bool readOnly = true;
    bool destructive = false;
    bool idempotent = true;
    bool openWorld = false;  // must stay false: offline by construction
};

struct ToolDef {
    std::string name;        // "lumen.<feature>.<verb>" / "lumen.<verb>"
    std::string titleEn, titleIt;
    std::string descriptionEn, descriptionIt;
    std::string feature;     // fixtures|cues|...|core|safety|docs
    Scope requiredScope = Scope::Read;
    Mode minMode = Mode::ReadOnly;
    ToolAnnotations annotations;
    std::vector<ToolParam> params;
    std::vector<std::string> outputFields;
    bool deprecated = false;
    std::string replacedBy;  // when deprecated
    int version = 1;
    bool isWrite() const { return !annotations.readOnly; }
};

// Why a descriptor / call was refused. Stable machine codes (mcp2-compatible).
enum class ErrorCode {
    Ok, Validation, PermissionDenied, ReadOnly, RevisionConflict, NotFound,
    Conflict, RateLimited, UnknownTool, Forbidden, Expired, AuthFailed, Locked,
};
const char* errorCodeName(ErrorCode c);

struct ToolError {
    ErrorCode code = ErrorCode::Ok;
    std::string message;             // English, operator-facing
    std::string messageIt;
    std::string field;               // offending param/field, if any
    std::int64_t retryAfterMs = 0;   // RateLimited / Locked
    bool ok() const { return code == ErrorCode::Ok; }
    Json toJson(Lang lang = Lang::En) const;
};

// Validates a descriptor itself (naming, forbidden output tools, schema
// sanity, scope/mode coherence). Empty result = registrable.
std::vector<ToolError> validateToolDef(const ToolDef& def);
bool isForbiddenToolName(const std::string& name);       // output/transmit/...
bool isForbiddenCollection(const std::string& name);     // dmx/output/...
bool isValidToolName(const std::string& name);

class ToolRegistry {
public:
    // Returns "" on success, else reason. Duplicate name = error (use replace).
    std::string add(ToolDef def);
    std::string replace(ToolDef def);  // version must not decrease
    bool remove(const std::string& name);
    const ToolDef* find(const std::string& name) const;
    std::size_t size() const { return tools_.size(); }
    std::vector<const ToolDef*> all(bool includeDeprecated = true) const;

    struct Page {
        std::vector<const ToolDef*> items;
        std::string nextCursor;  // empty = last page
        std::size_t total = 0;
    };
    // Filtered, name-sorted listing with opaque cursor pagination.
    Page list(const std::function<bool(const ToolDef&)>& visible,
              std::size_t pageSize, const std::string& cursor = "") const;
    // Ranked folded search over name/title/description/feature (EN+IT).
    std::vector<const ToolDef*> search(const std::string& query,
                                       std::size_t limit = 20) const;
    std::vector<std::string> features() const;
    Json describe(const ToolDef& def, Lang lang = Lang::En) const;  // MCP shape
    // Argument validation + default injection. On success `normalized` holds
    // the args with defaults applied; unknown params are rejected.
    ToolError validateArgs(const ToolDef& def, const Json& args,
                           Json& normalized, Lang lang = Lang::En) const;
private:
    std::map<std::string, ToolDef> tools_;
};

// Built-in catalog mirroring tools/mcp2 (read, draft, confirm, rollback,
// audit, teach, per-feature read/suggest, ai_suggest/ai_explain, whoami).
ToolRegistry builtinRegistry();
std::vector<std::string> builtinFeatures();

// ---------------------------------------------------------------------- auth
struct Principal {
    std::string id;                  // "alice", "copilot-local", "anonymous"
    std::string tokenHashHex;        // sha256 hex; empty only for anonymous
    ScopeSet scopes = 0;
    std::vector<std::string> allowTools;  // globs; empty = allow all in scope
    std::vector<std::string> denyTools;   // globs; deny wins over allow/admin
    Clock expiresAtMs = 0;           // 0 = never
    bool disabled = false;
};
std::string hashToken(const std::string& token);  // sha256 hex (store this)

struct AuthDecision {
    bool allowed = false;
    ErrorCode code = ErrorCode::PermissionDenied;
    std::string reason;              // EN; never leaks token material
    std::string principalId;
};

class Authenticator {
public:
    Mode mode = Mode::ReadOnly;      // defence-in-depth above scopes
    bool requireAuth = false;        // anonymous gets whoami only
    // Rate limits (per principal, per category); burst = half the per-minute.
    int rateReadPerMin = 600, rateWritePerMin = 60, rateAuthFailPerMin = 10;
    int maxAuthFailures = 5;         // then lockout...
    Clock lockoutMs = 60'000;        // ...for this long (per source key)

    std::string addPrincipal(Principal p);   // "" ok, else reason
    bool removePrincipal(const std::string& id);
    const Principal* find(const std::string& id) const;
    std::size_t size() const { return principals_.size(); }
    std::vector<std::string> ids() const;

    // Resolve a bearer token ("" = anonymous) to a principal. Failed lookups
    // are counted per sourceKey and eventually lock that source out.
    struct Identity {
        const Principal* principal = nullptr;  // nullptr = anonymous/failed
        bool anonymous = true;
        ToolError error;                       // AuthFailed/Locked when set
    };
    Identity authenticate(const std::string& token, const std::string& sourceKey,
                          Clock nowMs);
    // Scope + mode + glob decision for one tool. whoami is always allowed.
    AuthDecision authorize(const Principal* principal, const ToolDef& tool) const;
    bool visible(const Principal* principal, const ToolDef& tool) const {
        return authorize(principal, tool).allowed;
    }
    // Token-bucket gate; call before executing. retryAfterMs when refused.
    ToolError checkRate(const std::string& principalId, bool write, Clock nowMs);
    Json whoami(const Principal* principal) const;
    // Persistence: principals only, hashes only — never plaintext tokens.
    Json serialize() const;
    std::string deserialize(const Json& j);  // "" ok; atomic
private:
    struct Bucket { double tokens = -1; Clock lastMs = 0; };
    struct Failures { int count = 0; Clock lockedUntilMs = 0; Clock windowStartMs = 0; };
    std::map<std::string, Principal> principals_;
    std::map<std::string, Bucket> buckets_;
    std::map<std::string, Failures> failures_;
    Principal anonymous_{"anonymous", "", 0, {}, {}, 0, false};
public:
    const Principal& anonymousPrincipal() const { return anonymous_; }
    void setAnonymousScopes(ScopeSet s) { anonymous_.scopes = s; }
};

// -------------------------------------------------------------------- drafts
// Virtual show: collection -> key -> fields object. Demo model only.
using Entity = Json;  // object
using ShowModel = std::map<std::string, std::map<std::string, Entity>>;

struct DraftOp {
    std::string op;          // add | update | remove
    std::string collection;  // fixtures|cues|groups|presets|effects|stage|...
    std::string key;
    Json fields;             // object for add/update
};

enum class DraftStatus { Pending, Confirmed, Rejected, Expired };
const char* draftStatusName(DraftStatus s);

struct Draft {
    std::string id;
    std::string description, rationale;
    std::string author;              // principal id
    std::vector<DraftOp> ops;
    std::int64_t baseRevision = 0;
    double confidence = -1;          // 0..1, -1 = unspecified
    DraftStatus status = DraftStatus::Pending;
    Clock createdMs = 0, expiresMs = 0, decidedMs = 0;
    std::string decidedBy;
    std::string idempotencyKey;
    std::string teach;               // "", "accept", "reject", "edit"
    std::string teachNote;
};

struct DiffEntry {
    std::string collection, key, kind;  // added|removed|changed
    std::vector<std::string> changedFields;
    Json before, after;                 // null when absent on that side
};

struct AuditEntry {
    std::int64_t seq = 0;
    Clock atMs = 0;
    std::string actor, action, detail;
    std::string prevHash, hash;      // sha256 chain over canonical text
};

class DraftStore {
public:
    Clock draftTtlMs = 3600'000;
    std::size_t maxOpsPerDraft = 50;
    std::size_t maxSnapshots = 100;
    bool separationOfDuties = false;  // confirmer must differ from author

    const ShowModel& show() const { return show_; }
    std::int64_t revision() const { return revision_; }
    // Seed/replace the virtual show (setup/import-preview path); bumps nothing.
    void seedShow(ShowModel show);
    std::size_t entityCount() const;
    Json showSummary() const;
    Json exportShow() const;

    struct CreateResult {
        ToolError error;
        std::string draftId;
        bool replayed = false;  // idempotency-key replay of an earlier create
    };
    // Validates ops against a clone; a bad op rejects the whole transaction
    // and nothing is stored. Stale baseRevision -> RevisionConflict.
    CreateResult createDraft(const std::string& author, std::string description,
                             std::vector<DraftOp> ops, std::int64_t baseRevision,
                             std::string rationale, double confidence,
                             std::string idempotencyKey, Clock nowMs);
    const Draft* findDraft(const std::string& id) const;
    std::vector<const Draft*> listDrafts(std::optional<DraftStatus> status = {},
                                         const std::string& author = "",
                                         const std::string& query = "") const;
    // Preview diff of a pending draft against the current show (no mutation).
    ToolError preview(const std::string& draftId, std::vector<DiffEntry>& out,
                      Clock nowMs);
    // confirm=true applies atomically + bumps revision + snapshots;
    // confirm=false rejects. Stale/expired drafts can never be confirmed.
    ToolError decide(const std::string& draftId, bool confirm,
                     const std::string& actor, Clock nowMs);
    ToolError teach(const std::string& draftId, const std::string& verdict,
                    const std::string& note, const std::string& actor, Clock nowMs);
    // Restore a retained snapshot AS A NEW revision (history never rewritten).
    ToolError rollback(std::int64_t toRevision, const std::string& actor, Clock nowMs);
    std::vector<std::int64_t> snapshotRevisions() const;
    ToolError revisionDiff(std::int64_t fromRev, std::int64_t toRev,
                           std::vector<DiffEntry>& out) const;
    std::size_t expireDrafts(Clock nowMs);  // pending past TTL -> Expired

    void audit(const std::string& actor, const std::string& action,
               const std::string& detail, Clock nowMs);
    const std::vector<AuditEntry>& auditLog() const { return audit_; }
    bool verifyAudit(std::string* why = nullptr) const;  // recompute the chain
    Json auditJson(std::size_t limit = 100) const;

    Json serialize() const;                 // show+drafts+snapshots+audit
    std::string deserialize(const Json& j); // "" ok; atomic, verifies audit
    Json draftJson(const Draft& d) const;
    static Json diffJson(const std::vector<DiffEntry>& diff);
    // Validate ops against a model without storing (import-preview path).
    ToolError validateOps(const ShowModel& model, const std::vector<DraftOp>& ops,
                          ShowModel* appliedOut = nullptr) const;
private:
    ShowModel show_;
    std::int64_t revision_ = 0;
    std::map<std::string, Draft> drafts_;
    std::map<std::int64_t, ShowModel> snapshots_;  // revision -> show
    std::vector<AuditEntry> audit_;
    std::int64_t nextDraft_ = 1;
    void snapshot();
    Draft* findDraftMut(const std::string& id);
};

// ------------------------------------------------------------------ dispatch
struct CallResult {
    ToolError error;
    Json content;             // structured result when ok
    std::string tool;
    bool ok() const { return error.ok(); }
    Json toJson(Lang lang = Lang::En) const;  // {isError, structuredContent...}
};

// Ties registry + auth + drafts together: authenticate -> authorize ->
// rate-limit -> validate args -> execute -> audit. Unknown/invisible tools
// are refused identically-shaped; write tools never mutate directly, they
// create/decide drafts. Deterministic offline suggest/explain included.
class Dispatcher {
public:
    ToolRegistry registry = builtinRegistry();
    Authenticator auth;
    DraftStore store;
    Lang lang = Lang::En;

    CallResult call(const std::string& toolName, const Json& args,
                    const std::string& token, const std::string& sourceKey,
                    Clock nowMs);
    // tools/list for this caller: only visible tools, cursor-paginated.
    Json listTools(const std::string& token, const std::string& sourceKey,
                   std::size_t pageSize, const std::string& cursor, Clock nowMs);
    // Deterministic suggestion for a feature goal (no model, no network):
    // rationale + confidence + warnings + optional pending draft.
    CallResult suggest(const std::string& feature, const std::string& goal,
                       bool createDraft, const Principal& author, Clock nowMs);
    std::string explain(const std::string& featureOrDraftId) const;
    Json diagnostics() const;
private:
    CallResult execute(const ToolDef& def, const Json& args,
                       const Principal& principal, Clock nowMs);
};

} // namespace lumen::mcp3

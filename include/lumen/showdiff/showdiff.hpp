#pragma once
// LUMEN show file diff & three-way merge (M12.05).
//
// Structural, entity-level diff/merge of two/three .lumen-style JSON show
// documents. Standalone module (stdlib only): it owns a minimal JSON value
// parser/serializer and a typed in-memory model mirroring the show payload
// sections used by lumen/show2/showfile.hpp (fixtures/profiles patch,
// groups, presets, cues, sequences, executors, stageObjects, effects,
// macros, users, media, layouts, timecode, ...). It is NOT yet fused with
// the core Project/show2 types: any top-level array of objects carrying an
// "id" becomes an entity section (unknown sections survive round-trips),
// every other top-level key is a settings field. A full .lumen envelope
// ({format:"lumen", version, checksum, payload}) is accepted on input; the
// payload is diffed/merged and canonical payload JSON is emitted (checksum
// regeneration stays with the core envelope writer).
//
// Guarantees: deterministic ordering everywhere (sections, entity ids and
// field names sorted), typed errors, input size/depth/node caps, duplicate
// ids and dangling references reported by validation, merge conflicts typed
// with ours/theirs/manual resolution, and an inverse patch that undoes a
// merge back to the pre-merge ("ours") document. Demo/virtual only: this
// layer never touches DMX/network output (see SAFETY.md). AI hooks are the
// read-only diffShows()/explain*() preview path; applying a merge/patch is
// the caller's explicit, undoable step.
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace lumen::showdiff {

// Input caps: a show payload is pretty JSON; 16 MiB / depth 64 / 500k nodes
// bound a crafted file while holding far more entities than a real show.
inline constexpr std::size_t kMaxInputBytes = 16u * 1024 * 1024;
inline constexpr std::size_t kMaxDepth = 64;
inline constexpr std::size_t kMaxNodes = 500000;
inline constexpr std::size_t kMaxEntities = 100000;

// ------------------------------------------------------------------- errors
enum class ErrorCode {
    None, TooLarge, TooDeep, TooManyNodes, Parse, DuplicateId,
    InvalidDocument, InvalidPatch, InvalidArgument
};
struct Error {
    ErrorCode code = ErrorCode::None;
    std::string message;
    std::size_t offset = 0; // byte offset for parse errors
    [[nodiscard]] bool ok() const { return code == ErrorCode::None; }
};
template <typename T> struct Result {
    std::optional<T> value;
    Error error;
    [[nodiscard]] bool ok() const { return value.has_value(); }
    explicit operator bool() const { return ok(); }
    static Result success(T v) { Result r; r.value = std::move(v); return r; }
    static Result fail(Error e) { Result r; r.error = std::move(e); return r; }
    static Result fail(ErrorCode c, std::string m, std::size_t off = 0) {
        return fail(Error{c, std::move(m), off});
    }
};

// --------------------------------------------------------------------- JSON
class JsonValue {
public:
    using Array = std::vector<JsonValue>;
    using Object = std::vector<std::pair<std::string, JsonValue>>;
    JsonValue() = default;
    JsonValue(std::nullptr_t) {}
    JsonValue(bool b) : data_(b) {}
    JsonValue(int n) : data_(static_cast<double>(n)) {}
    JsonValue(long long n) : data_(static_cast<double>(n)) {}
    JsonValue(double n) : data_(n) {}
    JsonValue(const char* s) : data_(std::string(s)) {}
    JsonValue(std::string s) : data_(std::move(s)) {}
    JsonValue(Array a) : data_(std::move(a)) {}
    JsonValue(Object o) : data_(std::move(o)) {}

    [[nodiscard]] bool isNull() const { return std::holds_alternative<std::nullptr_t>(data_); }
    [[nodiscard]] bool isBool() const { return std::holds_alternative<bool>(data_); }
    [[nodiscard]] bool isNumber() const { return std::holds_alternative<double>(data_); }
    [[nodiscard]] bool isString() const { return std::holds_alternative<std::string>(data_); }
    [[nodiscard]] bool isArray() const { return std::holds_alternative<Array>(data_); }
    [[nodiscard]] bool isObject() const { return std::holds_alternative<Object>(data_); }
    [[nodiscard]] bool asBool(bool fb = false) const {
        return isBool() ? std::get<bool>(data_) : fb;
    }
    [[nodiscard]] double asNumber(double fb = 0.0) const {
        return isNumber() ? std::get<double>(data_) : fb;
    }
    [[nodiscard]] std::string asString(const std::string& fb = {}) const {
        return isString() ? std::get<std::string>(data_) : fb;
    }
    [[nodiscard]] const Array& asArray() const {
        static const Array empty; return isArray() ? std::get<Array>(data_) : empty;
    }
    [[nodiscard]] const Object& asObject() const {
        static const Object empty; return isObject() ? std::get<Object>(data_) : empty;
    }
    [[nodiscard]] const JsonValue* find(const std::string& key) const;
    void set(const std::string& key, JsonValue v); // object insert/replace
    void push(JsonValue v);                        // array append
    // Canonical dump: object keys sorted, integral numbers without ".0".
    [[nodiscard]] std::string dump() const;
    bool operator==(const JsonValue& o) const; // object order-insensitive
    bool operator!=(const JsonValue& o) const { return !(*this == o); }
private:
    std::variant<std::nullptr_t, bool, double, std::string, Array, Object> data_;
};

// Strict JSON parse (duplicate object keys rejected) under the caps above.
Result<JsonValue> parseJson(const std::string& text);

// ------------------------------------------------------------------- model
struct Entity {
    std::string section;
    std::string id; // normalized: integral numbers -> "11", strings verbatim
    std::map<std::string, JsonValue> fields; // includes the "id" field itself
    [[nodiscard]] std::string label() const; // "name" field or ""
    [[nodiscard]] JsonValue toJson() const;
    bool operator==(const Entity& o) const {
        return section == o.section && id == o.id && fields == o.fields;
    }
};

struct ShowDocument {
    std::map<std::string, JsonValue> settings;               // scalar/object keys
    std::map<std::string, std::vector<Entity>> sections;     // id-keyed arrays
    void canonicalize(); // sort entities by id within every section
    [[nodiscard]] std::size_t entityCount() const;
    [[nodiscard]] const Entity* find(const std::string& section,
                                     const std::string& id) const;
    [[nodiscard]] std::string name() const; // settings["name"] or ""
    bool operator==(const ShowDocument& o) const {
        return settings == o.settings && sections == o.sections;
    }
};

// Accepts a bare payload object or a .lumen envelope (payload extracted).
// Known sections must be arrays of objects with an id; unknown arrays of
// id-objects become sections too, everything else lands in settings.
Result<ShowDocument> parseShow(const std::string& text);
JsonValue documentToJson(const ShowDocument& doc);   // canonical payload
std::string serializeShow(const ShowDocument& doc);  // canonical JSON text
bool isKnownSection(const std::string& name);

// --------------------------------------------------------------- validation
struct ValidationIssue {
    enum class Kind { DuplicateId, DanglingReference, MissingId };
    Kind kind;
    std::string section;
    std::string id;
    std::string field;  // referencing field for DanglingReference
    std::string detail;
};
struct ValidationReport {
    std::vector<ValidationIssue> issues;
    [[nodiscard]] bool ok() const { return issues.empty(); }
};
// Duplicate ids, empty ids, dangling references (profileId, fixtureId(s),
// presetId(s), sequenceId, cueId, executorId, groupId(s), stageObjectId,
// macroId, effectId, preset/cue "values" keys -> fixtures,
// settings activeSequenceId -> sequences). Non-strict mode only checks a
// reference when its target section is present in the document (partial
// shows stay quiet); strict mode checks every reference.
ValidationReport validateShow(const ShowDocument& doc, bool strictRefs = false);

// --------------------------------------------------------------------- diff
struct FieldChange {
    std::string field;
    std::optional<JsonValue> oldValue; // nullopt = field absent
    std::optional<JsonValue> newValue;
};
struct DiffEntry {
    enum class Kind { Added, Removed, Changed };
    Kind kind;
    std::string section; // "settings" for top-level scalar/object keys
    std::string id;      // "" for settings
    std::string label;
    std::vector<FieldChange> fieldChanges; // Changed only, fields sorted
};
struct DiffStats {
    std::size_t added = 0, removed = 0, changed = 0, unchanged = 0;
    std::size_t fieldChanges = 0;
    std::map<std::string, std::size_t> entriesPerSection;
};
struct DiffResult {
    std::vector<DiffEntry> entries; // sorted by (section, id)
    DiffStats stats;
};
// Entity-level diff a -> b. Fails (DuplicateId) if either side has
// duplicate ids in a section: identity would be ambiguous.
Result<DiffResult> diffShows(const ShowDocument& a, const ShowDocument& b);
std::string explainDiff(const DiffResult& diff);

// -------------------------------------------------------------------- patch
struct PatchOp {
    enum class Kind { Upsert, Remove, SetSettings };
    Kind kind;
    std::string section;
    std::string id;
    std::optional<Entity> entity;                    // Upsert
    std::map<std::string, JsonValue> settings;       // SetSettings (whole map)
};
struct Patch {
    std::vector<PatchOp> ops; // deterministic order
    [[nodiscard]] bool empty() const { return ops.empty(); }
};
Result<Patch> makePatch(const ShowDocument& from, const ShowDocument& to);
Result<ShowDocument> applyPatch(const ShowDocument& doc, const Patch& patch);
JsonValue patchToJson(const Patch& patch);
Result<Patch> patchFromJson(const JsonValue& json);

// -------------------------------------------------------------------- merge
enum class ConflictKind { BothModified, DeleteVsModify, AddAdd };
struct Conflict {
    ConflictKind kind;
    std::string section;
    std::string id;    // "" for settings
    std::string field; // "" = whole entity (delete-vs-modify)
    std::optional<JsonValue> base;
    std::optional<JsonValue> ours;
    std::optional<JsonValue> theirs;
    bool resolved = false;
    std::string resolution; // "ours" | "theirs" | "base" | "custom" | ""
};
enum class MergePolicy { Ours, Theirs, Manual };
struct ManualResolution {
    enum class Choice { Ours, Theirs, Base, Custom };
    Choice choice = Choice::Ours;
    JsonValue custom; // Choice::Custom (null = delete field/entity)
};
struct MergeOptions {
    MergePolicy policy = MergePolicy::Ours;
    // Manual policy: key = conflictKey(section, id, field). Conflicts with
    // no entry stay unresolved and keep the base value (add/add: absent);
    // the outcome then has ok=false and must not be applied as final.
    std::map<std::string, ManualResolution> manual;
};
std::string conflictKey(const std::string& section, const std::string& id,
                        const std::string& field);
struct MergeStats {
    std::size_t entitiesAdded = 0;    // vs ours
    std::size_t entitiesRemoved = 0;  // vs ours
    std::size_t entitiesChanged = 0;  // vs ours
    std::size_t autoMergedEntities = 0; // both sides touched, no conflict
    std::size_t autoMergedFields = 0;
    std::size_t conflicts = 0;
    std::size_t unresolved = 0;
};
struct MergeOutcome {
    bool ok = false; // true iff every conflict was resolved
    ShowDocument document;
    std::vector<Conflict> conflicts; // sorted by (section, id, field)
    MergeStats stats;
    Patch forward;  // ours -> merged
    Patch inverse;  // merged -> ours (undo)
    ValidationReport validation; // of the merged document
};
// Three-way merge: one-sided changes win, identical changes converge,
// disjoint field edits auto-merge, same-field divergence conflicts.
Result<MergeOutcome> merge3(const ShowDocument& base, const ShowDocument& ours,
                            const ShowDocument& theirs,
                            const MergeOptions& options = {});
std::string explainMerge(const MergeOutcome& outcome);

// ------------------------------------------------------- JSON result shapes
JsonValue diffToJson(const DiffResult& diff);
JsonValue validationToJson(const ValidationReport& report);
JsonValue mergeToJson(const MergeOutcome& outcome); // incl. document+patches

} // namespace lumen::showdiff

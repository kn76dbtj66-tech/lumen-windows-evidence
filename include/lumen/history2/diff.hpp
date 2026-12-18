#pragma once
// LUMEN history2 — show document model + structural diff / patch.
//
// A show, for history purposes, is a Document: a name, global settings and a
// set of entities (fixtures, groups, cues, presets, sequences, pages,
// macros, views, ...). Entities are generic on purpose: the global undo tree
// must cover every subsystem without depending on any of them, so each
// subsystem projects its state into entities with string fields (the same
// values its own undo memento would hold). Field values are opaque strings;
// numeric formatting is the producer's job (use a stable format so equal
// values diff as equal).
//
// diffDocuments() produces a DocumentDiff that doubles as a Patch:
// applyPatch() replays it, invertPatch() reverses it. Patches carry full
// before/after entities, so apply can verify it is being applied to the
// document it was computed from (strict mode) instead of silently
// corrupting state. Everything is deterministic and clock-free.
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::history2 {

struct Entity {
    std::string id;   // stable, unique in the document, e.g. "cue:1.5"
    std::string kind; // "fixture" | "cue" | "preset" | ... (free-form)
    std::string name;
    std::map<std::string, std::string> fields;
    bool operator==(const Entity&) const = default;
};

struct Document {
    std::string name;
    std::map<std::string, std::string> settings;
    std::map<std::string, Entity> entities; // keyed by Entity::id
    bool operator==(const Document&) const = default;

    // Canonical text form (sorted, escaped): equal documents produce equal
    // bytes on every platform. This is what hashes and files are built on.
    [[nodiscard]] std::string canonical() const;
    [[nodiscard]] std::uint64_t hash() const; // FNV-1a 64 over canonical()
    [[nodiscard]] std::size_t entityCount() const { return entities.size(); }
    [[nodiscard]] std::vector<Entity> entitiesOfKind(const std::string& kind) const;
};

// Text persistence for one document (versioned, escaped, CRC-checked).
std::string serializeDocument(const Document& doc);
bool parseDocument(const std::string& text, Document& out, std::string& error);

// Field escaping shared by all history2 text formats (\, tab, LF, CR).
std::string escapeField(const std::string& s);
bool unescapeField(const std::string& s, std::string& out);
std::uint32_t crc32(const std::string& data);          // IEEE 802.3
std::uint64_t fnv1a64(const std::string& data);
std::string hex64(std::uint64_t v);
std::string hex32(std::uint32_t v);

// ---------------------------------------------------------------- diff ----
struct FieldChange {
    std::string field;
    std::optional<std::string> before; // nullopt = field absent
    std::optional<std::string> after;
    bool operator==(const FieldChange&) const = default;
};

enum class EntityChangeKind { Added, Removed, Modified };

struct EntityChange {
    std::string id;
    std::string kind;
    EntityChangeKind change = EntityChangeKind::Modified;
    std::optional<Entity> before; // set for Removed/Modified
    std::optional<Entity> after;  // set for Added/Modified
    std::vector<FieldChange> fieldChanges; // Modified only (incl. "@name"/"@kind")
    bool operator==(const EntityChange&) const = default;
};

struct DiffOptions {
    // Field names (exact) or prefixes ending in '*' to ignore, e.g.
    // "ui.*" for view state that should not create undo steps.
    std::vector<std::string> ignoreFields;
    bool ignoreSettings = false;
};

struct DocumentDiff {
    std::optional<std::string> nameBefore; // both set iff the name changed
    std::optional<std::string> nameAfter;
    std::vector<FieldChange> settingChanges;
    std::vector<EntityChange> entityChanges; // sorted by entity id

    [[nodiscard]] bool empty() const {
        return !nameAfter && settingChanges.empty() && entityChanges.empty();
    }
    [[nodiscard]] std::size_t addedCount() const;
    [[nodiscard]] std::size_t removedCount() const;
    [[nodiscard]] std::size_t modifiedCount() const;
    [[nodiscard]] std::size_t fieldChangeCount() const;
    // "3 cues changed, 1 fixture added, 2 settings" style one-liner.
    [[nodiscard]] std::string summary() const;
    // Human-readable lines for a diff view / explain hook (capped).
    [[nodiscard]] std::vector<std::string> lines(std::size_t maxLines = 200) const;
    [[nodiscard]] std::string toJson() const;
    bool operator==(const DocumentDiff&) const = default;
};

DocumentDiff diffDocuments(const Document& before, const Document& after,
                           const DiffOptions& options = {});

// A diff is a patch. Strict apply verifies every "before" value matches the
// document (catches applying a patch to the wrong base); non-strict forces.
struct PatchResult {
    bool ok = false;
    std::string error;
    explicit operator bool() const { return ok; }
};
PatchResult applyPatch(Document& doc, const DocumentDiff& patch, bool strict = true);
DocumentDiff invertPatch(const DocumentDiff& patch);

// 0..1 similarity (1 = identical): entity + field overlap. For "how big is
// this change" UI and merge confidence.
double similarity(const Document& a, const Document& b);

// Patch text form (used by history persistence; CRC is the caller's job).
std::string serializePatch(const DocumentDiff& patch);
bool parsePatch(const std::string& text, DocumentDiff& out, std::string& error);

} // namespace lumen::history2

#pragma once
// Fixture type library operations: the editable, validated collection of
// fixture *types* (definitions) the console patches instances from.
//
// This is the core2 model: deliberately smaller than lumen/fixtures'
// universal import model (no OFL capabilities/provenance), but built on the
// attribute registry + value scaling, so every channel knows its canonical
// attribute, resolution, defaults and physical range, and every mutation is
// validated against the registry and applied atomically (a rejected edit
// changes nothing). Importers can project lumen/fixtures definitions onto
// this model; the programmer/patch layers consume it directly.
//
// Demo mode only, like everything in LUMEN: a library describes fixtures,
// it never outputs DMX.
#include <optional>
#include <string>
#include <vector>

#include "lumen/core2/attribute_registry.hpp"
#include "lumen/core2/scaling.hpp"

namespace lumen::core2 {

struct ChannelSpec {
    std::string attribute; // canonical registry name, e.g. "ColorAdd_R"
    int bits = 8;          // 8/16/24/32; footprint = bits/8 slots
    double defaultNormalized = 0.0;
    std::optional<double> highlightNormalized{}; // "highlight" solo value
    bool invert = false;
    bool constant = false; // fixed-value channel (e.g. a mode-select slot)
    // Per-fixture physical range narrowing the registry default
    // (this mover pans 540deg, that one 630deg). Both or neither.
    std::optional<double> physicalMin{};
    std::optional<double> physicalMax{};
    std::string comment{};

    [[nodiscard]] int byteWidth() const { return scaling::isValidBits(bits) ? bits / 8 : 0; }
    bool operator==(const ChannelSpec&) const = default;
};

struct ModeSpec {
    std::string name; // unique within the type, case-insensitive
    std::vector<ChannelSpec> channels; // DMX order

    [[nodiscard]] int footprint() const; // total slots
    // 0-based slot offset of every occurrence of an attribute (pixels repeat),
    // matched by registry lookup key so spelling variants still find it.
    [[nodiscard]] std::vector<int> attributeOffsets(const std::string& attribute) const;
    [[nodiscard]] const ChannelSpec* firstChannel(const std::string& attribute) const;
    [[nodiscard]] int attributeCount(const std::string& attribute) const;
    [[nodiscard]] std::vector<std::string> distinctAttributes() const; // first-seen order
    bool operator==(const ModeSpec&) const = default;
};

struct FixtureType {
    std::string id; // unique library key, e.g. "acme-spot-200"
    std::string manufacturer;
    std::string model;
    std::string shortName;
    std::vector<std::string> categories; // "Moving Head", "Wash", ...
    std::vector<ModeSpec> modes;
    int revision = 1;
    std::string comment;

    [[nodiscard]] std::string displayName() const; // "Manufacturer Model"
    [[nodiscard]] const ModeSpec* mode(const std::string& name) const; // case-insensitive
    [[nodiscard]] ModeSpec* mode(const std::string& name);
    [[nodiscard]] bool hasCategory(const std::string& category) const; // case-insensitive
    [[nodiscard]] std::vector<std::string> distinctAttributes() const;  // across modes
    [[nodiscard]] int minFootprint() const; // 0 when modeless
    [[nodiscard]] int maxFootprint() const;
    bool operator==(const FixtureType&) const = default;
};

// --- validation -------------------------------------------------------------
enum class IssueSeverity { Error, Warning };
struct ValidationIssue {
    IssueSeverity severity = IssueSeverity::Error;
    std::string code;    // stable machine code: "unknown-attribute", ...
    std::string message; // human-readable, names the offending thing
    std::string mode;    // empty when type-level
    int channelIndex = -1;
};
// Errors block library admission; warnings (pan without tilt, colour
// components with no dimmer/shutter, duplicate attribute in a mode...) are
// surfaced for the fixture editor but do not block. Unknown attributes are
// errors when strictUnknown, warnings otherwise (importing a library whose
// vocabulary is newer than ours should not lose fixtures).
std::vector<ValidationIssue> validateFixtureType(const FixtureType& type,
                                                 const AttributeRegistry& registry,
                                                 bool strictUnknown = true);
bool hasErrors(const std::vector<ValidationIssue>& issues);

// Effective per-channel scale: registry defaults narrowed by the channel.
scaling::ValueScale channelScale(const ChannelSpec& channel, const AttributeRegistry& registry);

// --- diff / compatibility ---------------------------------------------------
struct ChannelChange {
    std::string attribute;
    std::string detail; // "bits 8 -> 16", "default 0.50 -> 0.00", ...
};
struct ModeDiff {
    std::string mode;
    int footprintBefore = 0;
    int footprintAfter = 0;
    std::vector<std::string> addedChannels;   // attribute names, with repeats
    std::vector<std::string> removedChannels;
    std::vector<ChannelChange> changedChannels;
    [[nodiscard]] bool identical() const {
        return addedChannels.empty() && removedChannels.empty() && changedChannels.empty() &&
               footprintBefore == footprintAfter;
    }
};
struct TypeDiff {
    std::vector<std::string> addedModes;
    std::vector<std::string> removedModes;
    std::vector<ModeDiff> modeDiffs; // modes present in both, only if different
    std::vector<std::string> addedAttributes;   // distinct, across modes
    std::vector<std::string> removedAttributes;
    [[nodiscard]] bool identical() const {
        return addedModes.empty() && removedModes.empty() && modeDiffs.empty();
    }
};
// What changed from `before` to `after` (revision review, library updates).
TypeDiff diffTypes(const FixtureType& before, const FixtureType& after);

struct Compatibility {
    std::vector<std::string> common;  // attributes both have (distinct)
    std::vector<std::string> missing; // in source, absent in target: would be lost
    std::vector<std::string> extra;   // only in target
    double coverage = 0.0;            // |common| / |source attributes|, 1 = lossless swap
};
// Substitution readiness of target for source, optionally within one mode
// name on each side (empty = whole type). Unknown mode = empty source set.
Compatibility compatibility(const FixtureType& source, const FixtureType& target,
                            const std::string& sourceMode = "",
                            const std::string& targetMode = "");

// --- the library ------------------------------------------------------------
enum class ConflictPolicy { Skip, Replace, Rename }; // Rename: id, id-2, id-3...
struct MergeReport {
    int added = 0;
    int skipped = 0;
    int replaced = 0;
    int renamed = 0;
    std::vector<std::string> errors; // per-type validation failures, named
    [[nodiscard]] bool clean() const { return errors.empty(); }
};

struct LibraryFilter {
    std::string manufacturer; // case-insensitive exact; empty = any
    std::string category;     // case-insensitive exact; empty = any
    std::string attribute;    // type must offer it in some mode
    std::optional<AttributeFamily> family; // ...or any attribute of a family
    std::optional<int> minFootprint;       // applies to the smallest mode
    std::optional<int> maxFootprint;       // applies to the largest mode
    std::string text; // substring over id/manufacturer/model/shortName/categories
};

struct LibraryStats {
    std::size_t typeCount = 0;
    std::size_t modeCount = 0;
    std::size_t channelCount = 0;
    std::size_t manufacturerCount = 0;
    int largestFootprint = 0;
    double averageModesPerType = 0.0;
};

class FixtureLibrary {
public:
    explicit FixtureLibrary(AttributeRegistry registry = makeDefaultRegistry(),
                            bool strictUnknownAttributes = true);

    [[nodiscard]] const AttributeRegistry& registry() const { return registry_; }
    // Swap vocabulary (e.g. after registering user attributes). Existing
    // types are NOT revalidated implicitly; call validateAll() to audit.
    void setRegistry(AttributeRegistry registry) { registry_ = std::move(registry); }
    [[nodiscard]] bool strictUnknownAttributes() const { return strict_; }
    void setStrictUnknownAttributes(bool strict) { strict_ = strict; }

    // Admission is validated + atomic. replace=true overwrites same id.
    Result add(FixtureType type, bool replace = false);
    Result remove(const std::string& id);
    Result update(FixtureType type); // must exist; validated before commit
    Result cloneType(const std::string& id, const std::string& newId);
    Result renameId(const std::string& id, const std::string& newId);
    void clear();

    [[nodiscard]] const FixtureType* get(const std::string& id) const;
    [[nodiscard]] bool contains(const std::string& id) const { return get(id) != nullptr; }
    [[nodiscard]] std::size_t size() const { return types_.size(); }
    [[nodiscard]] bool empty() const { return types_.empty(); }
    // Copies sorted by manufacturer, model, id (browser order).
    [[nodiscard]] std::vector<FixtureType> list() const;
    [[nodiscard]] std::vector<std::string> ids() const; // same order as list()
    [[nodiscard]] std::vector<std::string> search(const std::string& text) const;
    [[nodiscard]] std::vector<std::string> filter(const LibraryFilter& filter) const;
    [[nodiscard]] std::vector<std::string> manufacturers() const; // sorted, distinct
    [[nodiscard]] std::vector<std::string> categories() const;
    [[nodiscard]] LibraryStats stats() const;
    // id -> issues, only for types that have any (audit after registry swap).
    [[nodiscard]] std::vector<std::pair<std::string, std::vector<ValidationIssue>>> validateAll() const;

    // --- mode / channel editing (each edit revalidates the whole type and
    // commits only on success, so the library never holds a broken type) ---
    Result addMode(const std::string& id, ModeSpec mode);
    Result removeMode(const std::string& id, const std::string& modeName);
    Result renameMode(const std::string& id, const std::string& modeName, std::string newName);
    Result duplicateMode(const std::string& id, const std::string& modeName, std::string newName);
    Result appendChannel(const std::string& id, const std::string& modeName, ChannelSpec channel);
    Result insertChannel(const std::string& id, const std::string& modeName, std::size_t index,
                         ChannelSpec channel);
    Result removeChannel(const std::string& id, const std::string& modeName, std::size_t index);
    Result moveChannel(const std::string& id, const std::string& modeName, std::size_t from,
                       std::size_t to);
    Result setChannel(const std::string& id, const std::string& modeName, std::size_t index,
                      ChannelSpec channel);

    // Bulk import from another library / JSON. atomic=true: any error means
    // nothing is applied (the report still describes every failure).
    MergeReport merge(const FixtureLibrary& other, ConflictPolicy policy, bool atomic = false);
    // "lumen-core2-library/1" JSON (see README). Export is total and stable-
    // ordered; import validates every type through the same admission path.
    [[nodiscard]] std::string exportJson() const;
    MergeReport importJson(const std::string& text, ConflictPolicy policy, bool atomic = false);

private:
    Result commitEdited(FixtureType edited); // validate + replace by id
    AttributeRegistry registry_;
    bool strict_ = true;
    std::vector<FixtureType> types_; // insertion order; list() sorts a copy
};

// Small original generic types for demo/tests (no vendor data).
FixtureType makeGenericDimmerType();
FixtureType makeGenericRgbwType();
FixtureType makeGenericMovingHeadType();

} // namespace lumen::core2

#pragma once
// Attribute registry: the canonical vocabulary of console attributes.
//
// Every other subsystem (fixture library, programmer, effects, AI intents)
// refers to attributes by canonical name ("Dimmer", "ColorAdd_R", "Pan").
// The registry owns what those names mean: family (encoder grouping), unit,
// physical range, default, merge behaviour, aliases. Lookup is forgiving
// (case / separators / aliases: "color-add r", "COLORADD_R" and "red" all
// resolve to ColorAdd_R) while registration is strict, so the vocabulary
// cannot silently fork into near-duplicates. Pure logic, no Qt, no I/O.
#include <optional>
#include <string>
#include <vector>

namespace lumen::core2 {

// Shared result type for core2 operations (empty error == success).
struct Result {
    bool ok = false;
    std::string error;
    static Result success() { return {true, {}}; }
    static Result fail(std::string e) { return {false, std::move(e)}; }
    explicit operator bool() const { return ok; }
};

enum class AttributeFamily {
    Intensity, // Dimmer, Shutter, Strobe
    Position,  // Pan, Tilt, rotation
    Color,     // additive/subtractive components, wheels, CTO/CTC, hue
    Beam,      // Zoom, Focus, Iris, Frost, gobos, prisms, blades
    Effect,    // effect/macro selection and speed
    Control,   // reset, lamp, fan, generic control channels
    Generic    // anything not yet classified
};
std::string toString(AttributeFamily family);
std::optional<AttributeFamily> familyFromString(const std::string& text); // case-insensitive
int familyOrder(AttributeFamily family); // encoder-page order, Intensity first

enum class AttributeUnit { None, Percent, Degree, Hertz, Kelvin, Rpm, Millimetre };
std::string toString(AttributeUnit unit);        // "%", "deg", "Hz", "K", ...
std::optional<AttributeUnit> unitFromString(const std::string& text);

enum class MergeMode { Htp, Ltp }; // highest-takes-precedence / latest-takes-precedence
std::string toString(MergeMode mode);

struct AttributeDef {
    std::string name;        // canonical, [A-Za-z][A-Za-z0-9_]*
    std::string displayName; // UI label; defaults to name when empty
    AttributeFamily family = AttributeFamily::Generic;
    AttributeUnit unit = AttributeUnit::Percent;
    // Physical range the normalized 0..1 span maps onto (pan degrees, strobe
    // Hz, colour temperature K...). Absent = no meaningful physical scale;
    // unknown is never replaced by a plausible default.
    bool hasPhysicalRange = false;
    double physicalMin = 0.0;
    double physicalMax = 1.0;
    double defaultNormalized = 0.0; // 0..1; bipolar attributes default to 0.5
    MergeMode merge = MergeMode::Ltp;
    bool bipolar = false;   // centre is neutral (Pan/Tilt): encoders/fades pivot at 0.5
    bool wrap = false;      // rotating: value wraps 1->0 instead of clamping
    bool invertable = true; // fixture may invert this channel
    std::string encoderGroup; // e.g. "Color"; defaults to the family name
    int sortOrder = 0;        // within family; ties break by name
    std::vector<std::string> aliases; // extra lookup names ("intensity", "red")
    std::string description;
    bool builtin = false; // set by makeDefaultRegistry(); protected from removal
};

// Lookup key: lowercase alphanumerics only, so "ColorAdd_R", "color-add r"
// and "COLORADD R" share one key. Exposed for fixture-library comparisons.
std::string attributeKey(const std::string& nameOrAlias);
// Human normalization for display of user input: trim, collapse separators
// to single underscores (" color-add  r " -> "color_add_r").
std::string normalizeAttributeName(const std::string& raw);
bool isValidAttributeName(const std::string& name);

class AttributeRegistry {
public:
    AttributeRegistry() = default;

    // Strict registration: valid name, finite in-range fields, and neither
    // the name nor any alias may collide (by lookup key) with an existing
    // name/alias. replace=true swaps an existing definition of the same
    // canonical name (aliases of other attributes still may not be stolen).
    Result registerAttribute(AttributeDef def, bool replace = false);
    // Builtins refuse removal unless force=true (show-file migration tooling).
    Result unregisterAttribute(const std::string& nameOrAlias, bool force = false);
    void clearUserAttributes(); // keeps builtins
    void clear();

    [[nodiscard]] const AttributeDef* find(const std::string& nameOrAlias) const;
    [[nodiscard]] bool contains(const std::string& nameOrAlias) const {
        return find(nameOrAlias) != nullptr;
    }
    // Canonical name for any accepted spelling, nullopt when unknown.
    [[nodiscard]] std::optional<std::string> canonicalName(const std::string& nameOrAlias) const;
    [[nodiscard]] std::size_t size() const { return defs_.size(); }
    [[nodiscard]] bool empty() const { return defs_.empty(); }

    // Sorted by family order, then sortOrder, then name: encoder-page order.
    [[nodiscard]] std::vector<AttributeDef> all() const;
    [[nodiscard]] std::vector<AttributeDef> byFamily(AttributeFamily family) const;
    [[nodiscard]] std::vector<AttributeFamily> familiesPresent() const;
    // Substring search over name/display/aliases/description, case-insensitive.
    [[nodiscard]] std::vector<AttributeDef> search(const std::string& query) const;
    // "Did you mean" candidates for a mistyped name (edit distance on lookup
    // keys), best first. Empty when nothing is close enough to be honest.
    [[nodiscard]] std::vector<std::string> suggest(const std::string& input,
                                                   std::size_t maxResults = 3) const;

    // Validate a definition in isolation (no collision checks).
    static std::vector<std::string> validateDef(const AttributeDef& def);

private:
    std::vector<AttributeDef> defs_; // registration order; lookups are linear
    // (vocabulary is dozens of entries; a hash index would be premature and
    // would need invalidation on every mutation).
};

// The built-in vocabulary (~50 attributes covering the names already used by
// lumen/fixtures, the programmer and effects). Physical ranges are generic
// console conventions, not copied fixture data: a fixture type may narrow
// them per channel (see fixture_library.hpp).
AttributeRegistry makeDefaultRegistry();

} // namespace lumen::core2

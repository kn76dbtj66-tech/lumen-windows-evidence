#pragma once
// S11.04 preset import/export packs. Deterministic model only: no file,
// network, DMX TX, RDM or laser path. Demo mode only.
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::presetpack {

enum class Category { Color, Position, Beam, Intensity, Effect, Mixed };
enum class ConflictPolicy { Skip, Overwrite, Merge };

struct Version {
    int major = 1, minor = 0, patch = 0;
    bool operator==(const Version&) const = default;
    auto operator<=>(const Version&) const = default;
};
std::optional<Version> parse_version(std::string_view text);
std::string to_string(Version v);
std::string_view category_name(Category c);
std::optional<Category> parse_category(std::string_view text);

struct Value {  // amount in [0,1]
    std::string attribute; double amount = 0.0;
    bool operator==(const Value&) const = default;
};
struct PresetEntry {
    std::string id, name;
    Category category = Category::Mixed;
    std::vector<Value> values;
    std::vector<std::string> fixture_deps;  // fixture type ids required
    int revision = 1;
    bool operator==(const PresetEntry&) const = default;
};
struct Manifest {
    std::string name, author, description;
    Version version{};
    bool operator==(const Manifest&) const = default;
};
struct Pack {
    Manifest manifest;
    std::vector<PresetEntry> entries;
    std::uint32_t checksum = 0;  // FNV-1a over canonical payload, set by seal()
    bool operator==(const Pack&) const = default;
};

struct Validation {
    std::vector<std::string> errors, warnings;
    bool ok() const { return errors.empty(); }
};

bool valid_id(std::string_view id);  // [a-z0-9._-], 1..64, no leading dot/dash
std::uint32_t checksum_of(const Pack& pack);  // ignores pack.checksum
Pack seal(Pack pack);
Validation validate_pack(const Pack& pack,
                         const std::set<std::string>& available_fixtures = {});
// Missing fixture deps are warnings (importable, flagged), structural
// problems and a stale checksum are errors.

struct ImportReport {
    std::vector<std::string> added, skipped, overwritten, merged, conflicts,
        missing_deps;  // "entry:fixture"
    bool rejected = false;
    std::string reject_reason;
};

class Library {
  public:
    bool put(PresetEntry entry);  // false on invalid/duplicate id
    const PresetEntry* find(std::string_view id) const;
    std::size_t size() const { return entries_.size(); }
    std::vector<const PresetEntry*> search(std::string_view query,
                                           std::optional<Category> cat = {}) const;
    ImportReport import_pack(const Pack& pack, ConflictPolicy policy,
                             const std::set<std::string>& available_fixtures = {});
    // Export selected ids (empty = all), optionally one category. Sealed pack.
    std::optional<Pack> export_pack(Manifest manifest,
                                    const std::vector<std::string>& ids = {},
                                    std::optional<Category> cat = {}) const;
  private:
    std::vector<PresetEntry> entries_;  // insertion order, ids unique
};

// Versioned text codec: "LUMEN-PRESETPACK 1" header, escaped fields,
// values as per-mille integers, trailing checksum line verified on decode.
std::optional<std::string> encode(const Pack& pack);  // nullopt if invalid
std::optional<Pack> decode(std::string_view text);    // nullopt on any defect

}  // namespace lumen::presetpack

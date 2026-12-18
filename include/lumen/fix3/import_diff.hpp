#pragma once
// Import diff & merge (lumen::fix3): structured, severity-classified diff
// between two fixture definitions (current vs. imported), selective apply
// of chosen hunks, 3-way merge with conflict reporting, and an import
// preview that parses + diffs + deep-validates without touching the library.
// Severity: Breaking = existing patch/programming would change meaning
// (slot order, attribute, removed mode/channel); Functional = behaviour
// changes but patch survives; Cosmetic = text/provenance only.
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "lumen/fix2/common.hpp"
#include "lumen/fixtures/fixture.hpp"

namespace lumen::fix3 {

using fixtures::FixtureDefinition;

enum class DiffSeverity { Cosmetic, Functional, Breaking };
enum class DiffKind { Added, Removed, Changed };
[[nodiscard]] std::string diffSeverityName(DiffSeverity s);

struct DiffEntry {
    std::string path; // "model", "physical.weightKg", "channels[Pan].attribute",
                      // "modes[16ch].slots", "categories", ...
    DiffKind kind = DiffKind::Changed;
    DiffSeverity severity = DiffSeverity::Functional;
    std::string before, after; // human-readable renderings ("" when absent)
    std::string message;
};

struct DefinitionDiff {
    std::vector<DiffEntry> entries;
    [[nodiscard]] bool empty() const { return entries.empty(); }
    [[nodiscard]] int count(DiffSeverity s) const;
    [[nodiscard]] bool hasBreaking() const { return count(DiffSeverity::Breaking) > 0; }
    [[nodiscard]] std::vector<DiffEntry> filter(DiffSeverity minSeverity) const;
    [[nodiscard]] std::vector<std::string> summaryLines() const;
};

[[nodiscard]] DefinitionDiff diffDefinitions(const FixtureDefinition& before,
                                             const FixtureDefinition& after);

// Apply only the selected hunks of `imported` onto `base`. Selection is by
// path prefix: "physical" takes all physical changes, "channels[Pan]"
// takes that channel (add/remove/replace), "modes[16ch]" likewise,
// "manufacturer"/"model"/"shortName"/"comment"/"categories"/"links"/
// "provenance" take those fields. Unselected parts keep base values.
[[nodiscard]] FixtureDefinition applyDiffSelection(
    const FixtureDefinition& base, const FixtureDefinition& imported,
    const std::set<std::string>& selectedPaths);

enum class MergePolicy { PreferMine, PreferTheirs, KeepBaseOnConflict };
struct MergeConflict {
    std::string path;
    std::string base, mine, theirs;
};
struct MergeResult {
    FixtureDefinition merged;
    std::vector<MergeConflict> conflicts;
    std::vector<std::string> appliedFromMine;   // paths changed only by mine
    std::vector<std::string> appliedFromTheirs; // paths changed only by theirs
    [[nodiscard]] bool clean() const { return conflicts.empty(); }
};
// 3-way merge at field granularity for identity/physical, whole-object
// granularity for channels (by key) and modes (by name), set merge for
// categories. Delete-vs-modify is a conflict.
[[nodiscard]] MergeResult mergeDefinitions(const FixtureDefinition& base,
                                           const FixtureDefinition& mine,
                                           const FixtureDefinition& theirs,
                                           MergePolicy policy = MergePolicy::KeepBaseOnConflict);

struct ImportPreview {
    bool parsed = false;
    std::vector<std::string> errors;   // fatal parse errors
    std::vector<std::string> warnings; // parse warnings
    std::optional<FixtureDefinition> imported;
    std::optional<DefinitionDiff> diff;      // vs. current, when parsed
    fix2::Issues validationIssues;           // deep validation of imported
    [[nodiscard]] bool safeToApply() const;  // parsed, no errors, no breaking diff
};
// Parse universal JSON, diff against `current`, deep-validate the import.
// Pure: nothing is written anywhere.
[[nodiscard]] ImportPreview previewImport(const FixtureDefinition& current,
                                          const std::string& universalJsonText);

} // namespace lumen::fix3

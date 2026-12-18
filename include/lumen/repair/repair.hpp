#pragma once
// S03.06 corrupt-file repair wizard with report (Vega).
// Synthetic .lumen-like JSON payloads only; in-memory model, no file IO,
// no DMX/TX/RDM/laser path. Original payload is never mutated: it is kept
// verbatim in quarantine and every dropped/renamed entry is reported.
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::repair {

inline constexpr int kSupportedVersion = 3;
inline constexpr const char* kFormat = "lumen-show";

enum class Severity { Info, Warning, Error, Critical };
enum class IssueCode {
    EmptyPayload, NotLumenFormat, Truncated, UnterminatedString,
    TrailingGarbage, BadChecksum, MissingChecksum, UnknownVersion,
    MissingVersion, MissingSection, MalformedEntry, MissingId,
    DuplicateId, InvalidRef, UnknownSection
};
enum class Action {
    None, QuarantineOriginal, SalvageSection, DropInvalidEntry,
    RenameDuplicate, ClearInvalidRef, RebuildDefaultSection,
    RecomputeChecksum, MapVersion, CloseTruncated, RefuseRepair
};
enum class RefStrategy { DropEntry, ClearRef };
enum class DuplicateStrategy { Rename, DropLater };

struct Issue {
    IssueCode code; Severity severity; Action action;
    std::string section;   // "" = payload level
    std::string detail;    // ids / values involved, never silent
};

struct Options {
    bool allow_drop_invalid = true;    // false => refuse if a drop is needed
    bool rebuild_defaults = true;      // missing sections get empty defaults
    bool salvage_truncated = true;     // keep complete entries before the cut
    RefStrategy ref_strategy = RefStrategy::DropEntry;
    DuplicateStrategy duplicate_strategy = DuplicateStrategy::Rename;
};

struct Report {
    std::vector<Issue> issues;
    std::vector<std::string> salvaged_sections;
    std::vector<std::string> dropped_entries;   // "section:id-or-raw-prefix"
    std::vector<std::string> renamed_entries;   // "section:old->new"
    std::vector<std::string> rebuilt_sections;
    std::string quarantine_copy;       // original payload, verbatim
    std::uint64_t quarantine_hash = 0; // FNV-1a 64 of quarantine_copy
    std::string repaired_payload;      // empty when repair refused
    bool original_preserved = true;    // input string never modified
    bool recoverable = false;
    bool repair_applied = false;
    int health_milli = 1000;           // 1000 = clean, penalties per issue
    int kept_entries = 0;
    int errors() const;
    int warnings() const;
    std::string summary() const;
};

// Checksum: FNV-1a 64 hex of payload with the checksum value blanked to "".
std::uint64_t fnv1a(const std::string& s);
std::string compute_checksum(const std::string& payload);
std::vector<std::string> known_sections();
// Build a valid synthetic payload (for demos/tests; sections as raw JSON
// arrays, e.g. R"([{"id":"fx1"}])"). Checksum filled in correctly.
std::string make_payload(const std::string& fixtures, const std::string& cues,
                         const std::string& palettes = "[]",
                         const std::string& groups = "[]",
                         const std::string& macros = "[]",
                         int version = kSupportedVersion);

class RepairWizard {
public:
    // Diagnosis only: issues + quarantine copy, no repaired payload.
    Report analyze(const std::string& payload) const;
    // Full repair per options. Refuses (recoverable=false, no output) when
    // payload is empty/not lumen-format, or a needed drop is disallowed.
    Report repair(const std::string& payload, const Options& opt = {}) const;
    // Synthetic damaged demo: bad checksum + duplicate id + invalid ref +
    // missing section. Returns repaired report.
    Report seed_demo();
    const Report& last() const { return last_; }
    bool seeded() const { return seeded_; }
private:
    Report last_{};
    bool seeded_ = false;
};

const char* to_string(Severity s);
const char* to_string(IssueCode c);
const char* to_string(Action a);

} // namespace lumen::repair

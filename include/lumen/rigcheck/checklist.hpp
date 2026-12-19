#pragma once
// LUMEN rig check: pre-show checklist automation.
// Generates a checklist from the rig snapshot (one item per automated rule
// per fixture, plus rig-wide items), auto-evaluates what can be measured,
// leaves genuinely physical confirmations (safety cables, focus, haze) as
// manual sign-offs, and produces a go / no-go verdict with an exportable
// report. Re-running preserves manual states by stable item key, so the
// operator can fix a fault, re-check, and not lose earlier sign-offs.
// Pure model: no output is sent to fixtures; "tests" are recorded results.
#include "lumen/rigcheck/diagnostics.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::rigcheck {

enum class CheckCategory { Patch, Power, Lamp, Sensors, Output, Safety, Backup, Rig };
[[nodiscard]] const char* toString(CheckCategory c);

enum class CheckState {
    Pending,     // not yet evaluated / signed off
    Pass,
    Fail,
    Waived,      // operator accepted the risk, with reason
    NotApplicable,
};
[[nodiscard]] const char* toString(CheckState s);

struct CheckItem {
    std::string key;            // stable across re-runs, e.g. "fx12.lamp.life"
    CheckCategory category = CheckCategory::Rig;
    Severity severity = Severity::Warning;
    int fixtureId = 0;          // 0 = rig-wide
    std::string title;
    std::string detail;         // measured values / what to do
    bool automated = false;     // true: state comes from evaluate()
    CheckState state = CheckState::Pending;
    std::string signedBy;       // manual sign-off / waiver author
    std::int64_t signedAt = 0;
    std::string waiverReason;
};

struct ChecklistOptions {
    DiagOptions diag;
    bool requireIdentifyTest = true;   // per RDM fixture
    bool requireOutputTest = true;     // per fixture
    bool requireMovementTest = true;   // per mover
    bool includeManualSafety = true;   // safety cables, rigging, FOH comms...
    bool includeBackupItems = true;    // show saved, backup copy, spare lamp...
    // Fixtures with no lamp tracking / no sensors: warn (default) or skip.
    bool warnOnUntrackedLamp = true;
    bool warnOnNoSensors = false;
};

enum class Verdict { Go, GoWithWarnings, NoGo, Incomplete };
[[nodiscard]] const char* toString(Verdict v);

class PreShowChecklist {
public:
    // Build (or rebuild) from a rig snapshot. Manual states, sign-offs and
    // waivers from the previous build survive for items whose key persists;
    // automated items are re-evaluated from the new snapshot. Items for
    // removed fixtures disappear.
    void build(const std::vector<FixtureDiag>& fixtures,
               const ChecklistOptions& opts = {});

    [[nodiscard]] const std::vector<CheckItem>& items() const { return items_; }
    [[nodiscard]] const CheckItem* find(const std::string& key) const;

    // Manual operations. Return false + error for unknown key, automated
    // item, or (waive) a blocker without a reason. Waiving a blocker is
    // allowed only with a non-empty reason and author: the show caller
    // owns that call, the log keeps it.
    bool signOff(const std::string& key, std::string by, std::int64_t nowEpoch,
                 std::string* error = nullptr);
    bool failManual(const std::string& key, std::string by, std::int64_t nowEpoch,
                    std::string note = {}, std::string* error = nullptr);
    bool waive(const std::string& key, std::string by, std::string reason,
               std::int64_t nowEpoch, std::string* error = nullptr);
    bool resetItem(const std::string& key, std::string* error = nullptr);
    // Bulk: sign off every pending manual item in a category.
    std::size_t signOffCategory(CheckCategory c, std::string by, std::int64_t nowEpoch);

    struct Summary {
        std::size_t total = 0, pass = 0, fail = 0, pending = 0, waived = 0, na = 0;
        std::size_t blockerFail = 0, blockerPending = 0, warningFail = 0;
        double percentComplete = 0.0;  // (pass+fail+waived+na)/total
        Verdict verdict = Verdict::Incomplete;
    };
    [[nodiscard]] Summary summary() const;
    [[nodiscard]] Verdict verdict() const { return summary().verdict; }
    [[nodiscard]] std::vector<const CheckItem*> outstanding() const;  // pending+fail, blockers first

    // Reports (offline text; paperwork module can render richer formats).
    [[nodiscard]] std::string toText(const std::string& showName = {}) const;
    [[nodiscard]] std::string toMarkdown(const std::string& showName = {}) const;
    [[nodiscard]] std::string toCsv() const;

private:
    CheckItem* findMut(const std::string& key);
    std::vector<CheckItem> items_;
};

}  // namespace lumen::rigcheck

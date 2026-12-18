#pragma once
// Library audit depth (lumen::fix5): a whole-library health pass over fixture
// definitions -- duplicate identities, dangling mode references, orphan
// channels, field completeness (unknown stays unknown, counted as missing,
// never as a plausible default), category/manufacturer rollups, a
// prioritised remediation queue, and audit-vs-audit deltas so a cleanup
// pass can prove it helped. Demo mode only: definitions are data.
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "lumen/fix2/common.hpp"
#include "lumen/fixtures/fixture.hpp"

namespace lumen::fix5 {

using fixtures::FixtureDefinition;

// Identity key for duplicate detection: manufacturer + model, lower-cased,
// punctuation/whitespace collapsed ("Acme  Spot-200!" == "acme spot 200").
[[nodiscard]] std::string normalizeIdentity(const std::string& manufacturer,
                                            const std::string& model);

struct FixtureHealth {
    std::string displayName;
    std::string manufacturer, model;
    int errors = 0, warnings = 0, infos = 0;
    // Share of the 10 tracked fields present: manufacturer, model,
    // categories, modes, channels, weight, power, dimensions, DMX
    // connector, manual link.
    double completenessPercent = 0.0;
    int modeCount = 0, channelCount = 0;
    int orphanChannels = 0; // defined, referenced by no mode (fine channels
                            // of a referenced coarse channel are not orphans)
    int missingRefs = 0;    // mode slots naming an undefined channel
    std::vector<std::string> issueCodes; // stable codes, sorted, de-duplicated
};

struct RemediationItem {
    std::string fixture; // display name
    fix2::Severity severity = fix2::Severity::Info;
    std::string code;
    std::string action;  // concrete next step for a human/AI editor
    int priority = 0;    // higher first: error 100 / warning 50 / info 10,
                         // plus per-code boosts (structural > cosmetic)
};

struct LibraryAudit {
    int fixtureCount = 0;
    int manufacturerCount = 0; // distinct, case-insensitive, non-empty
    int modeCount = 0, channelCount = 0;
    int duplicateIdentityGroups = 0;
    int fixturesInDuplicateGroups = 0;
    std::vector<std::vector<std::string>> duplicateGroups; // display names
    std::map<std::string, int> categoryCounts;
    std::map<std::string, int> manufacturerCounts; // as written, first-seen case
    std::map<std::string, int> issueCounts;        // code -> fixtures affected
    // Tracked field -> percent of fixtures that have it (0..100).
    std::map<std::string, double> fieldCompletenessPercent;
    std::optional<double> meanCompletenessPercent; // nullopt: empty library
    int minFootprint = 0, maxFootprint = 0;         // over all modes
    // Mean completeness minus 5 per error-fixture share... precisely:
    // meanCompleteness - 20*(fixturesWithErrors/fixtureCount)
    //                  - 10*(fixturesInDuplicateGroups/fixtureCount),
    // clamped 0..100. nullopt for an empty library (no fake 100).
    std::optional<double> healthScorePercent;
    std::vector<FixtureHealth> health;       // worst first (errors, completeness)
    std::vector<RemediationItem> remediation; // priority desc, then fixture/code
    [[nodiscard]] std::vector<std::string> summaryLines() const;
};

[[nodiscard]] LibraryAudit auditLibrary(const std::vector<FixtureDefinition>& library);

struct AuditDelta {
    int fixtureDelta = 0;
    std::optional<double> healthDelta; // after - before, when both known
    std::map<std::string, int> issueDelta; // code -> after-before (non-zero only)
    std::vector<std::string> improved; // codes whose count went down
    std::vector<std::string> regressed; // codes whose count went up
    [[nodiscard]] bool netImproved() const;
};
[[nodiscard]] AuditDelta compareAudits(const LibraryAudit& before,
                                       const LibraryAudit& after);

} // namespace lumen::fix5

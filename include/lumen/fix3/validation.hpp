#pragma once
// Deep whole-definition validation (lumen::fix3): fix2 editor validation
// plus channel semantics, physical/optics consistency, personality checks,
// provenance, links, pixel-matrix and emitter integrity, and a quality
// score for the library browser. Demo mode only.
#include <map>
#include <string>
#include <vector>

#include "lumen/fix2/common.hpp"
#include "lumen/fixtures/fixture.hpp"

namespace lumen::fix3 {

using fixtures::FixtureDefinition;

struct ValidationOptions {
    bool includeFix2 = true;       // editor-level checks (gaps, overlaps, ...)
    bool requireProvenance = false;
    bool requirePhysical = false;  // warn when physical data mostly absent
    bool strictCategories = false; // warn on unknown category names
};

struct ValidationReport {
    fix2::Issues issues;
    int errors = 0, warnings = 0, infos = 0;
    double scorePercent = 100.0; // 100 - 15/error - 4/warning - 1/info, floored
    [[nodiscard]] bool publishable() const { return errors == 0; }
    [[nodiscard]] std::map<std::string, int> countByCode() const;
    [[nodiscard]] std::vector<std::string> summaryLines() const;
};

[[nodiscard]] ValidationReport validateDefinitionDeep(
    const FixtureDefinition& def, const ValidationOptions& options = {});
[[nodiscard]] bool isKnownCategory(const std::string& category);
[[nodiscard]] bool isPlausibleUrl(const std::string& url);

} // namespace lumen::fix3

#include "lumen/fix5/audit.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <set>

#include "common.hpp"

namespace lumen::fix5 {
namespace {

struct FieldSpec {
    const char* name;
    bool (*present)(const FixtureDefinition&);
};
const FieldSpec kFields[] = {
    {"manufacturer", [](const FixtureDefinition& d) { return !detail::trim(d.manufacturer).empty(); }},
    {"model", [](const FixtureDefinition& d) { return !detail::trim(d.model).empty(); }},
    {"categories", [](const FixtureDefinition& d) { return !d.categories.empty(); }},
    {"modes", [](const FixtureDefinition& d) { return !d.modes.empty(); }},
    {"channels", [](const FixtureDefinition& d) { return !d.channels.empty(); }},
    {"weight", [](const FixtureDefinition& d) { return d.physical.weightKg.has_value(); }},
    {"power", [](const FixtureDefinition& d) { return d.physical.powerW.has_value(); }},
    {"dimensions", [](const FixtureDefinition& d) { return d.physical.dimensionsMm.has_value(); }},
    {"connector", [](const FixtureDefinition& d) { return !detail::trim(d.physical.dmxConnector).empty(); }},
    {"manual", [](const FixtureDefinition& d) {
         for (const auto& [k, v] : d.links)
             if (detail::containsCi(k, "manual") && !detail::trim(v).empty()) return true;
         return false;
     }},
};
constexpr int kFieldCount = static_cast<int>(sizeof(kFields) / sizeof(kFields[0]));

struct IssueSpec {
    const char* code;
    fix2::Severity severity;
    int boost;
    const char* action;
};
const IssueSpec* specFor(const std::string& code) {
    static const IssueSpec kSpecs[] = {
        {"identity.missing_manufacturer", fix2::Severity::Error, 20, "set the manufacturer name"},
        {"identity.missing_model", fix2::Severity::Error, 20, "set the model name"},
        {"identity.duplicate", fix2::Severity::Warning, 15, "merge or rename duplicate definitions"},
        {"structure.no_modes", fix2::Severity::Error, 25, "add at least one personality (mode)"},
        {"structure.no_channels", fix2::Severity::Error, 25, "define the DMX channels"},
        {"structure.missing_channel_ref", fix2::Severity::Error, 25, "fix mode slots naming undefined channels"},
        {"structure.orphan_channels", fix2::Severity::Warning, 10, "add orphan channels to a mode or remove them"},
        {"structure.duplicate_mode_name", fix2::Severity::Warning, 10, "rename duplicate personalities"},
        {"structure.empty_mode", fix2::Severity::Warning, 10, "fill or remove the empty personality"},
        {"structure.footprint_over_universe", fix2::Severity::Warning, 5, "check the personality footprint against 512 slots"},
        {"data.no_categories", fix2::Severity::Warning, 0, "add at least one category for the browser"},
        {"data.missing_weight", fix2::Severity::Info, 0, "add weight from the datasheet (rigging plans need it)"},
        {"data.missing_power", fix2::Severity::Info, 0, "add power draw from the datasheet (circuit plans need it)"},
        {"data.missing_dimensions", fix2::Severity::Info, 0, "add dimensions from the datasheet"},
        {"data.missing_connector", fix2::Severity::Info, 0, "record the DMX connector type"},
        {"data.missing_manual", fix2::Severity::Info, 0, "link the manual"},
        {"data.missing_provenance", fix2::Severity::Info, 0, "record source/license provenance"},
    };
    for (const auto& s : kSpecs)
        if (code == s.code) return &s;
    return nullptr;
}

} // namespace

std::string normalizeIdentity(const std::string& manufacturer, const std::string& model) {
    std::string out;
    bool lastSpace = true; // also trims the front
    for (char c : manufacturer + " " + model) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (std::isalnum(u)) {
            out += static_cast<char>(std::tolower(u));
            lastSpace = false;
        } else if (!lastSpace) {
            out += ' ';
            lastSpace = true;
        }
    }
    return detail::trim(out);
}

LibraryAudit auditLibrary(const std::vector<FixtureDefinition>& library) {
    LibraryAudit a;
    a.fixtureCount = static_cast<int>(library.size());
    if (library.empty()) return a;

    std::map<std::string, std::vector<std::string>> byIdentity;
    std::map<std::string, std::string> manufacturerCase; // lower -> first seen
    std::map<std::string, int> fieldPresent;
    double completenessSum = 0.0;
    int fixturesWithErrors = 0;
    bool firstFootprint = true;

    for (const auto& def : library) {
        FixtureHealth h;
        h.displayName = def.displayName();
        h.manufacturer = def.manufacturer;
        h.model = def.model;
        h.modeCount = static_cast<int>(def.modes.size());
        h.channelCount = static_cast<int>(def.channels.size());
        a.modeCount += h.modeCount;
        a.channelCount += h.channelCount;

        int present = 0;
        for (const auto& f : kFields) {
            if (f.present(def)) {
                ++present;
                ++fieldPresent[f.name];
            }
        }
        h.completenessPercent = present * 100.0 / kFieldCount;
        completenessSum += h.completenessPercent;

        std::vector<std::string> codes;
        auto add = [&](const char* code) { detail::pushUnique(codes, code); };
        if (detail::trim(def.manufacturer).empty()) add("identity.missing_manufacturer");
        if (detail::trim(def.model).empty()) add("identity.missing_model");
        if (def.modes.empty()) add("structure.no_modes");
        if (def.channels.empty()) add("structure.no_channels");
        if (def.categories.empty()) add("data.no_categories");
        if (!def.physical.weightKg) add("data.missing_weight");
        if (!def.physical.powerW) add("data.missing_power");
        if (!def.physical.dimensionsMm) add("data.missing_dimensions");
        if (detail::trim(def.physical.dmxConnector).empty()) add("data.missing_connector");
        bool hasManual = false;
        for (const auto& [k, v] : def.links)
            if (detail::containsCi(k, "manual") && !detail::trim(v).empty()) hasManual = true;
        if (!hasManual) add("data.missing_manual");
        if (detail::trim(def.provenance.source).empty() &&
            detail::trim(def.provenance.license).empty())
            add("data.missing_provenance");

        std::set<std::string> referenced;
        std::set<std::string> modeNames;
        for (const auto& mode : def.modes) {
            if (!modeNames.insert(detail::lower(detail::trim(mode.name))).second)
                add("structure.duplicate_mode_name");
            if (mode.channels.empty()) add("structure.empty_mode");
            if (mode.footprint() > 512) add("structure.footprint_over_universe");
            if (firstFootprint || mode.footprint() < a.minFootprint)
                a.minFootprint = mode.footprint();
            if (firstFootprint || mode.footprint() > a.maxFootprint)
                a.maxFootprint = mode.footprint();
            firstFootprint = false;
            for (const auto& slot : mode.channels) {
                if (!slot) continue;
                if (def.channel(*slot)) referenced.insert(*slot);
                else ++h.missingRefs;
            }
        }
        if (h.missingRefs > 0) add("structure.missing_channel_ref");
        // A fine channel is used when its coarse channel is referenced.
        for (const auto& [key, ch] : def.channels) {
            if (referenced.count(key)) continue;
            if (ch.isFine() && referenced.count(ch.fineOf)) continue;
            ++h.orphanChannels;
        }
        if (h.orphanChannels > 0 && !def.modes.empty())
            add("structure.orphan_channels");

        for (const auto& code : codes) {
            const IssueSpec* spec = specFor(code);
            const auto sev = spec ? spec->severity : fix2::Severity::Info;
            if (sev == fix2::Severity::Error) ++h.errors;
            else if (sev == fix2::Severity::Warning) ++h.warnings;
            else ++h.infos;
            ++a.issueCounts[code];
            RemediationItem item;
            item.fixture = h.displayName;
            item.severity = sev;
            item.code = code;
            item.action = spec ? spec->action : "review";
            item.priority = (sev == fix2::Severity::Error ? 100
                             : sev == fix2::Severity::Warning ? 50 : 10) +
                            (spec ? spec->boost : 0);
            a.remediation.push_back(std::move(item));
        }
        if (h.errors > 0) ++fixturesWithErrors;
        std::sort(codes.begin(), codes.end());
        h.issueCodes = codes;
        a.health.push_back(std::move(h));

        byIdentity[normalizeIdentity(def.manufacturer, def.model)]
            .push_back(def.displayName());
        if (!detail::trim(def.manufacturer).empty()) {
            const std::string key = detail::lower(detail::trim(def.manufacturer));
            manufacturerCase.try_emplace(key, detail::trim(def.manufacturer));
            ++a.manufacturerCounts[manufacturerCase[key]];
        }
        for (const auto& cat : def.categories) ++a.categoryCounts[cat];
    }

    a.manufacturerCount = static_cast<int>(manufacturerCase.size());
    for (const auto& [identity, names] : byIdentity) {
        if (names.size() < 2 || identity.empty()) continue;
        ++a.duplicateIdentityGroups;
        a.fixturesInDuplicateGroups += static_cast<int>(names.size());
        a.duplicateGroups.push_back(names);
    }
    std::sort(a.duplicateGroups.begin(), a.duplicateGroups.end());
    if (a.duplicateIdentityGroups > 0) {
        // Flag every fixture in a duplicate group in the queue + counts.
        std::set<std::string> dupNames;
        for (const auto& g : a.duplicateGroups)
            for (const auto& n : g) dupNames.insert(n);
        a.issueCounts["identity.duplicate"] = a.fixturesInDuplicateGroups;
        const IssueSpec* spec = specFor("identity.duplicate");
        for (auto& h : a.health) {
            if (!dupNames.count(h.displayName)) continue;
            detail::pushUnique(h.issueCodes, "identity.duplicate");
            std::sort(h.issueCodes.begin(), h.issueCodes.end());
            ++h.warnings;
            RemediationItem item;
            item.fixture = h.displayName;
            item.severity = fix2::Severity::Warning;
            item.code = "identity.duplicate";
            item.action = spec ? spec->action : "review";
            item.priority = 50 + (spec ? spec->boost : 0);
            a.remediation.push_back(std::move(item));
        }
    }

    for (const auto& f : kFields)
        a.fieldCompletenessPercent[f.name] =
            fieldPresent[f.name] * 100.0 / a.fixtureCount;
    a.meanCompletenessPercent = completenessSum / a.fixtureCount;
    const double health = *a.meanCompletenessPercent -
                          20.0 * fixturesWithErrors / a.fixtureCount -
                          10.0 * a.fixturesInDuplicateGroups / a.fixtureCount;
    a.healthScorePercent = std::clamp(health, 0.0, 100.0);

    std::sort(a.health.begin(), a.health.end(),
              [](const FixtureHealth& x, const FixtureHealth& y) {
                  if (x.errors != y.errors) return x.errors > y.errors;
                  if (x.completenessPercent != y.completenessPercent)
                      return x.completenessPercent < y.completenessPercent;
                  return x.displayName < y.displayName;
              });
    std::sort(a.remediation.begin(), a.remediation.end(),
              [](const RemediationItem& x, const RemediationItem& y) {
                  if (x.priority != y.priority) return x.priority > y.priority;
                  if (x.fixture != y.fixture) return x.fixture < y.fixture;
                  return x.code < y.code;
              });
    return a;
}

std::vector<std::string> LibraryAudit::summaryLines() const {
    std::vector<std::string> lines;
    lines.push_back(std::to_string(fixtureCount) + " fixtures, " +
                    std::to_string(manufacturerCount) + " manufacturers, " +
                    std::to_string(modeCount) + " modes, " +
                    std::to_string(channelCount) + " channels");
    if (healthScorePercent)
        lines.push_back("health score " +
                        std::to_string(static_cast<int>(std::lround(*healthScorePercent))) +
                        "% (mean completeness " +
                        std::to_string(static_cast<int>(
                            std::lround(meanCompletenessPercent.value_or(0)))) +
                        "%)");
    else
        lines.push_back("health score unknown (empty library)");
    if (duplicateIdentityGroups > 0)
        lines.push_back(std::to_string(duplicateIdentityGroups) +
                        " duplicate identity group(s), " +
                        std::to_string(fixturesInDuplicateGroups) + " fixtures");
    lines.push_back(std::to_string(remediation.size()) + " remediation item(s)");
    return lines;
}

AuditDelta compareAudits(const LibraryAudit& before, const LibraryAudit& after) {
    AuditDelta d;
    d.fixtureDelta = after.fixtureCount - before.fixtureCount;
    if (before.healthScorePercent && after.healthScorePercent)
        d.healthDelta = *after.healthScorePercent - *before.healthScorePercent;
    std::set<std::string> codes;
    for (const auto& [c, n] : before.issueCounts) codes.insert(c);
    for (const auto& [c, n] : after.issueCounts) codes.insert(c);
    for (const auto& c : codes) {
        const int b = before.issueCounts.count(c) ? before.issueCounts.at(c) : 0;
        const int a = after.issueCounts.count(c) ? after.issueCounts.at(c) : 0;
        if (a == b) continue;
        d.issueDelta[c] = a - b;
        (a < b ? d.improved : d.regressed).push_back(c);
    }
    return d;
}

bool AuditDelta::netImproved() const {
    if (healthDelta) return *healthDelta > 0.0;
    return improved.size() > regressed.size();
}

} // namespace lumen::fix5

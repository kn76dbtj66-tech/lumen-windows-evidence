#include "lumen/paper2/patch_sheet.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <set>

namespace lumen::paper2 {
namespace {

std::string join(const std::vector<std::string>& parts, const char* sep) {
    std::string out;
    for (const auto& p : parts) {
        if (!out.empty()) out += sep;
        out += p;
    }
    return out;
}

int unitKey(const std::string& unit) {
    if (unit.empty()) return 1 << 28;
    char* end = nullptr;
    const long v = std::strtol(unit.c_str(), &end, 10);
    return (end && *end == '\0') ? static_cast<int>(v) : (1 << 28);
}

} // namespace

const char* columnTitle(PatchColumn c) {
    switch (c) {
        case PatchColumn::Fixture: return "Fixture";
        case PatchColumn::Name: return "Name";
        case PatchColumn::Type: return "Type";
        case PatchColumn::Mode: return "Mode";
        case PatchColumn::Universe: return "Universe";
        case PatchColumn::Address: return "Address";
        case PatchColumn::EndAddress: return "End";
        case PatchColumn::Footprint: return "Channels";
        case PatchColumn::Position: return "Position";
        case PatchColumn::Unit: return "Unit";
        case PatchColumn::Circuit: return "Circuit";
        case PatchColumn::Color: return "Colour";
        case PatchColumn::Gobo: return "Gobo";
        case PatchColumn::Purpose: return "Purpose";
        case PatchColumn::Power: return "Power (W)";
        case PatchColumn::Weight: return "Weight (kg)";
        case PatchColumn::Groups: return "Groups";
        case PatchColumn::Notes: return "Notes";
    }
    return "";
}

double columnWeight(PatchColumn c) {
    switch (c) {
        case PatchColumn::Name: case PatchColumn::Type: return 2.2;
        case PatchColumn::Purpose: case PatchColumn::Notes: return 1.8;
        case PatchColumn::Position: case PatchColumn::Groups: return 1.4;
        case PatchColumn::Fixture: case PatchColumn::Address:
        case PatchColumn::EndAddress: case PatchColumn::Circuit:
        case PatchColumn::Color: case PatchColumn::Power:
        case PatchColumn::Weight: return 1.0;
        default: return 0.8;
    }
}

std::vector<PatchColumn> defaultPatchColumns() {
    return {PatchColumn::Fixture, PatchColumn::Name, PatchColumn::Type,
            PatchColumn::Mode, PatchColumn::Address, PatchColumn::EndAddress,
            PatchColumn::Footprint, PatchColumn::Position, PatchColumn::Unit,
            PatchColumn::Circuit, PatchColumn::Color, PatchColumn::Purpose};
}

std::string PatchRow::cell(PatchColumn c) const {
    switch (c) {
        case PatchColumn::Fixture: return std::to_string(fixtureId);
        case PatchColumn::Name: return name;
        case PatchColumn::Type: return type;
        case PatchColumn::Mode: return mode;
        case PatchColumn::Universe: return std::to_string(universe);
        case PatchColumn::Address: return paperwork::formatAddress(universe, address);
        case PatchColumn::EndAddress:
            return endAddress > 0 ? paperwork::formatAddress(universe, endAddress) : "?";
        case PatchColumn::Footprint:
            return footprint > 0 ? std::to_string(footprint) : "?";
        case PatchColumn::Position: return position;
        case PatchColumn::Unit: return unit;
        case PatchColumn::Circuit: return circuit;
        case PatchColumn::Color: return color;
        case PatchColumn::Gobo: return gobo;
        case PatchColumn::Purpose: return purpose;
        case PatchColumn::Power: return powerW > 0 ? formatNumber(powerW, 0) : "";
        case PatchColumn::Weight: return weightKg > 0 ? formatNumber(weightKg, 1) : "";
        case PatchColumn::Groups: return join(groups, ", ");
        case PatchColumn::Notes: return notes;
    }
    return "";
}

bool PatchFilter::accepts(const PatchRow& row) const {
    if (!universes.empty() && !universes.count(row.universe)) return false;
    if (!positionContains.empty() && !containsIgnoreCase(row.position, positionContains))
        return false;
    if (!typeContains.empty() && !containsIgnoreCase(row.type, typeContains)) return false;
    if (onlyWithIssues && !row.hasIssue) return false;
    if (row.footprint < minFootprint) return false;
    return true;
}

PatchSheetModel buildPatchSheet(const core::PatchManager& patch,
                                const paperwork::FixtureMetaMap& meta,
                                PatchSheetOptions options) {
    return buildPatchSheet(patch.fixtures(), patch, meta, std::move(options));
}

PatchSheetModel buildPatchSheet(const std::vector<core::FixtureInstance>& fixtures,
                                const core::PatchManager& profiles,
                                const paperwork::FixtureMetaMap& meta,
                                PatchSheetOptions options) {
    PatchSheetModel sheet;
    sheet.header = options.header;
    sheet.options = options;

    // Fixture id -> group names (from the profile/group manager).
    std::map<int, std::vector<std::string>> groupsOf;
    for (const auto& g : profiles.groups())
        for (int id : g.fixtureIds) groupsOf[id].push_back(g.name);

    std::vector<PatchRow> all;
    std::set<int> seenIds;
    for (const auto& f : fixtures) {
        PatchRow row;
        row.fixtureId = f.id;
        row.name = f.name;
        row.profileId = f.profileId;
        row.mode = f.modeName;
        row.universe = f.universe;
        row.address = f.address;
        const auto* profile = profiles.profile(f.profileId);
        row.type = profile ? (profile->manufacturer.empty()
                                  ? profile->name
                                  : profile->manufacturer + " " + profile->name)
                           : f.profileId;
        const int fp = profiles.footprintOf(f);
        row.footprint = fp > 0 ? fp : 0;
        row.endAddress = row.footprint > 0 ? f.address + row.footprint - 1 : 0;
        if (auto it = meta.find(f.id); it != meta.end()) {
            row.position = it->second.position;
            row.unit = it->second.unit;
            row.circuit = it->second.circuit;
            row.color = it->second.color;
            row.gobo = it->second.gobo;
            row.purpose = it->second.purpose;
            row.notes = it->second.notes;
            row.powerW = it->second.powerW;
            row.weightKg = it->second.weightKg;
        }
        if (auto it = groupsOf.find(f.id); it != groupsOf.end()) row.groups = it->second;

        auto flag = [&](Severity sev, const char* code, std::string msg) {
            row.hasIssue = true;
            sheet.issues.push_back({sev, code, std::move(msg), f.id, std::nullopt});
        };
        if (!seenIds.insert(f.id).second)
            flag(Severity::Error, "patch.duplicate-id",
                 "Fixture id " + std::to_string(f.id) + " appears more than once");
        if (!profile)
            flag(Severity::Error, "patch.unknown-profile",
                 "Fixture " + std::to_string(f.id) + " uses unknown profile '" +
                     f.profileId + "'");
        else if (!profile->findMode(f.modeName))
            flag(Severity::Error, "patch.unknown-mode",
                 "Fixture " + std::to_string(f.id) + " uses unknown mode '" + f.modeName +
                     "' of " + row.type);
        if (f.universe < 1)
            flag(Severity::Error, "patch.bad-universe",
                 "Fixture " + std::to_string(f.id) + " universe " +
                     std::to_string(f.universe) + " is not valid");
        if (f.address < 1 || f.address > 512)
            flag(Severity::Error, "patch.bad-address",
                 "Fixture " + std::to_string(f.id) + " address " +
                     std::to_string(f.address) + " is outside 1..512");
        else if (row.endAddress > 512)
            flag(Severity::Error, "patch.spill",
                 "Fixture " + std::to_string(f.id) + " footprint spills past channel 512 (" +
                     paperwork::formatAddress(f.universe, f.address) + ".." +
                     std::to_string(row.endAddress) + ")");
        if (options.requirePosition && row.position.empty())
            flag(Severity::Warning, "patch.missing-position",
                 "Fixture " + std::to_string(f.id) + " has no hang position");
        if (options.requireCircuit && row.circuit.empty())
            flag(Severity::Warning, "patch.missing-circuit",
                 "Fixture " + std::to_string(f.id) + " has no circuit/dimmer");
        all.push_back(std::move(row));
    }

    // Overlaps (pairwise, same universe, known footprints, valid starts).
    for (std::size_t i = 0; i < all.size(); ++i) {
        for (std::size_t j = i + 1; j < all.size(); ++j) {
            PatchRow& a = all[i];
            PatchRow& b = all[j];
            if (a.universe != b.universe || a.footprint == 0 || b.footprint == 0) continue;
            if (a.address <= b.endAddress && b.address <= a.endAddress) {
                a.hasIssue = b.hasIssue = true;
                sheet.issues.push_back(
                    {Severity::Error, "patch.overlap",
                     "Fixtures " + std::to_string(a.fixtureId) + " (" +
                         paperwork::formatAddress(a.universe, a.address) + ".." +
                         std::to_string(a.endAddress) + ") and " +
                         std::to_string(b.fixtureId) + " (" +
                         paperwork::formatAddress(b.universe, b.address) + ".." +
                         std::to_string(b.endAddress) + ") overlap",
                     a.fixtureId, std::nullopt});
            }
        }
    }

    // Filter + sort.
    for (auto& row : all)
        if (options.filter.accepts(row)) sheet.rows.push_back(std::move(row));
    std::sort(sheet.rows.begin(), sheet.rows.end(),
              [&](const PatchRow& a, const PatchRow& b) {
                  switch (options.sort) {
                      case paperwork::PatchSort::FixtureId:
                          return a.fixtureId < b.fixtureId;
                      case paperwork::PatchSort::Position:
                          if (a.position != b.position) {
                              if (a.position.empty()) return false;
                              if (b.position.empty()) return true;
                              return a.position < b.position;
                          }
                          if (unitKey(a.unit) != unitKey(b.unit))
                              return unitKey(a.unit) < unitKey(b.unit);
                          return a.fixtureId < b.fixtureId;
                      case paperwork::PatchSort::Address:
                          if (a.universe != b.universe) return a.universe < b.universe;
                          if (a.address != b.address) return a.address < b.address;
                          return a.fixtureId < b.fixtureId;
                  }
                  return a.fixtureId < b.fixtureId;
              });

    sheet.totalFixtures = static_cast<int>(sheet.rows.size());
    for (const auto& row : sheet.rows) {
        sheet.totalSlots += row.footprint;
        sheet.totalPowerW += row.powerW;
        sheet.totalWeightKg += row.weightKg;
    }

    // Groups with subtotals (first-seen order of the sorted rows).
    if (options.groupBy != PatchGroupBy::None) {
        std::map<std::string, std::size_t> index;
        for (std::size_t i = 0; i < sheet.rows.size(); ++i) {
            const PatchRow& row = sheet.rows[i];
            std::string title;
            switch (options.groupBy) {
                case PatchGroupBy::Universe:
                    title = "Universe " + std::to_string(row.universe);
                    break;
                case PatchGroupBy::Position:
                    title = row.position.empty() ? "(no position)" : row.position;
                    break;
                case PatchGroupBy::Type: title = row.type; break;
                case PatchGroupBy::None: break;
            }
            auto [it, inserted] = index.emplace(title, sheet.groups.size());
            if (inserted) sheet.groups.push_back(PatchGroup{title, {}, 0, 0, 0.0, 0.0});
            PatchGroup& g = sheet.groups[it->second];
            g.rowIndices.push_back(i);
            ++g.fixtureCount;
            g.totalSlots += row.footprint;
            g.powerW += row.powerW;
            g.weightKg += row.weightKg;
        }
    }

    // Universe occupancy/fragmentation over included rows.
    std::map<int, std::array<bool, 512>> used;
    std::map<int, int> count;
    for (const auto& row : sheet.rows) {
        ++count[row.universe];
        auto& slots = used[row.universe];
        for (int ch = std::max(1, row.address); ch <= std::min(512, row.endAddress); ++ch)
            slots[static_cast<std::size_t>(ch - 1)] = true;
    }
    for (const auto& [universe, slots] : used) {
        UniverseStat st;
        st.universe = universe;
        st.fixtureCount = count[universe];
        int run = 0;
        st.gapCount = 0;
        st.largestFreeGap = 0;
        st.firstFree = 0;
        for (int ch = 1; ch <= 512; ++ch) {
            if (slots[static_cast<std::size_t>(ch - 1)]) {
                ++st.usedSlots;
                st.lastUsed = ch;
                if (run > 0) { ++st.gapCount; st.largestFreeGap = std::max(st.largestFreeGap, run); }
                run = 0;
            } else {
                if (st.firstFree == 0) st.firstFree = ch;
                ++run;
            }
        }
        if (run > 0) { ++st.gapCount; st.largestFreeGap = std::max(st.largestFreeGap, run); }
        st.freeSlots = 512 - st.usedSlots;
        st.occupancyPct = st.usedSlots * 100.0 / 512.0;
        sheet.universes.push_back(st);
    }
    return sheet;
}

paperwork::Report PatchSheetModel::toReport() const {
    paperwork::Report r;
    r.title = "Patch Sheet";
    r.showName = header.showName;
    r.meta = header.titleBlock();
    r.meta.emplace_back("Fixtures", std::to_string(totalFixtures));
    r.meta.emplace_back("DMX slots", std::to_string(totalSlots));
    if (totalPowerW > 0) r.meta.emplace_back("Total power", formatNumber(totalPowerW, 0) + " W");
    if (totalWeightKg > 0)
        r.meta.emplace_back("Total weight", formatNumber(totalWeightKg, 1) + " kg");

    auto makeTable = [&](const std::string& title,
                         const std::vector<std::size_t>& indices) {
        paperwork::Table t;
        t.title = title;
        for (PatchColumn c : options.columns) {
            t.columns.push_back(columnTitle(c));
            t.columnWeights.push_back(columnWeight(c));
        }
        for (std::size_t i : indices) {
            std::vector<std::string> cells;
            for (PatchColumn c : options.columns) cells.push_back(rows[i].cell(c));
            t.rows.push_back(std::move(cells));
        }
        if (t.rows.empty()) t.footnote = "No fixtures match.";
        return t;
    };

    if (groups.empty()) {
        std::vector<std::size_t> all(rows.size());
        for (std::size_t i = 0; i < rows.size(); ++i) all[i] = i;
        r.tables.push_back(makeTable("Patch", all));
    } else {
        for (const auto& g : groups) {
            paperwork::Table t = makeTable(g.title, g.rowIndices);
            t.footnote = std::to_string(g.fixtureCount) + " fixture(s), " +
                         std::to_string(g.totalSlots) + " slot(s)" +
                         (g.powerW > 0 ? ", " + formatNumber(g.powerW, 0) + " W" : "") +
                         (g.weightKg > 0 ? ", " + formatNumber(g.weightKg, 1) + " kg" : "");
            r.tables.push_back(std::move(t));
        }
    }

    if (options.universeSummary && !universes.empty()) {
        paperwork::Table t;
        t.title = "Universe summary";
        t.columns = {"Universe", "Fixtures", "Used", "Free", "Occupancy",
                     "First free", "Largest gap", "Gaps", "Last used"};
        t.columnWeights = {1.1, 1.0, 0.8, 0.8, 1.1, 1.1, 1.2, 0.8, 1.1};
        for (const auto& u : universes)
            t.rows.push_back({std::to_string(u.universe), std::to_string(u.fixtureCount),
                              std::to_string(u.usedSlots), std::to_string(u.freeSlots),
                              formatNumber(u.occupancyPct, 1) + "%",
                              u.firstFree ? std::to_string(u.firstFree) : "—",
                              std::to_string(u.largestFreeGap), std::to_string(u.gapCount),
                              u.lastUsed ? std::to_string(u.lastUsed) : "—"});
        r.tables.push_back(std::move(t));
    }
    for (const auto& issue : issues) r.warnings.push_back(issue.toString());
    return r;
}

std::string PatchSheetModel::toJson() const {
    std::string s = "{\n  \"document\": \"patch-sheet\",\n  \"header\": {";
    bool first = true;
    for (const auto& [label, value] : header.titleBlock()) {
        s += first ? "\n" : ",\n";
        first = false;
        s += "    " + jsonEscape(label) + ": " + jsonEscape(value);
    }
    s += first ? "},\n" : "\n  },\n";
    s += "  \"totals\": {\"fixtures\": " + std::to_string(totalFixtures) +
         ", \"slots\": " + std::to_string(totalSlots) +
         ", \"powerW\": " + formatNumber(totalPowerW, 1) +
         ", \"weightKg\": " + formatNumber(totalWeightKg, 2) + "},\n";
    s += "  \"fixtures\": [";
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const PatchRow& row = rows[i];
        s += i ? ",\n" : "\n";
        s += "    {\"fixture\": " + std::to_string(row.fixtureId) +
             ", \"name\": " + jsonEscape(row.name) +
             ", \"type\": " + jsonEscape(row.type) +
             ", \"profile\": " + jsonEscape(row.profileId) +
             ", \"mode\": " + jsonEscape(row.mode) +
             ", \"universe\": " + std::to_string(row.universe) +
             ", \"address\": " + std::to_string(row.address) +
             ", \"endAddress\": " + std::to_string(row.endAddress) +
             ", \"footprint\": " + std::to_string(row.footprint) +
             ", \"position\": " + jsonEscape(row.position) +
             ", \"unit\": " + jsonEscape(row.unit) +
             ", \"circuit\": " + jsonEscape(row.circuit) +
             ", \"color\": " + jsonEscape(row.color) +
             ", \"purpose\": " + jsonEscape(row.purpose) +
             ", \"powerW\": " + formatNumber(row.powerW, 1) +
             ", \"weightKg\": " + formatNumber(row.weightKg, 2) + "}";
    }
    s += rows.empty() ? "],\n" : "\n  ],\n";
    s += "  \"universes\": [";
    for (std::size_t i = 0; i < universes.size(); ++i) {
        const UniverseStat& u = universes[i];
        s += i ? ", " : "";
        s += "{\"universe\": " + std::to_string(u.universe) +
             ", \"fixtures\": " + std::to_string(u.fixtureCount) +
             ", \"usedSlots\": " + std::to_string(u.usedSlots) +
             ", \"freeSlots\": " + std::to_string(u.freeSlots) +
             ", \"occupancyPct\": " + formatNumber(u.occupancyPct, 1) +
             ", \"largestFreeGap\": " + std::to_string(u.largestFreeGap) + "}";
    }
    s += "],\n  \"issues\": [";
    for (std::size_t i = 0; i < issues.size(); ++i) {
        const Issue& issue = issues[i];
        s += i ? ",\n" : "\n";
        s += "    {\"severity\": " + jsonEscape(toString(issue.severity)) +
             ", \"code\": " + jsonEscape(issue.code) +
             ", \"message\": " + jsonEscape(issue.message) +
             ", \"fixture\": " + std::to_string(issue.fixtureId) + "}";
    }
    s += issues.empty() ? "]\n}\n" : "\n  ]\n}\n";
    return s;
}

} // namespace lumen::paper2

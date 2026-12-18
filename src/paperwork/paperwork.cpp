// Paperwork report builders. See paperwork.hpp.
#include "lumen/paperwork/paperwork.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>

namespace lumen::paperwork {
namespace {

using core::FixtureInstance;
using core::PatchManager;

const FixtureMeta& metaOf(const FixtureMetaMap& meta, int fixtureId) {
    static const FixtureMeta kEmpty;
    const auto it = meta.find(fixtureId);
    return it == meta.end() ? kEmpty : it->second;
}

std::string typeName(const PatchManager& patch, const FixtureInstance& f) {
    const auto* profile = patch.profile(f.profileId);
    if (!profile) return f.profileId + " (?)";
    if (profile->manufacturer.empty()) return profile->name;
    return profile->manufacturer + " " + profile->name;
}

std::string num(double v, int decimals = 1) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*f", decimals, v);
    return buf;
}

std::string join(const std::vector<std::string>& parts, const char* sep) {
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i) out += sep;
        out += parts[i];
    }
    return out;
}

Report baseReport(std::string title, const ReportOptions& options) {
    Report r;
    r.title = std::move(title);
    r.showName = options.showName;
    if (!options.showName.empty()) r.meta.emplace_back("Show", options.showName);
    return r;
}

void addWarnings(Report& r, const PatchManager& patch, const ReportOptions& options) {
    if (options.includeWarnings)
        r.warnings = analyzePatch(patch.fixtures(), patch);
}

} // namespace

std::size_t Report::totalRows() const {
    std::size_t n = 0;
    for (const auto& t : tables) n += t.rows.size();
    return n;
}

std::string formatAddress(int universe, int address) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%d.%03d", universe, address);
    return buf;
}

std::string formatSeconds(double seconds, bool dashZero) {
    if (seconds == 0.0 && dashZero) return "-";
    if (seconds < 60.0) return num(seconds) + "s";
    const int minutes = static_cast<int>(seconds / 60.0);
    const double rest = seconds - minutes * 60.0;
    char buf[64];
    std::snprintf(buf, sizeof buf, "%dm %04.1fs", minutes, rest);
    return buf;
}

std::vector<std::string> analyzePatch(const std::vector<FixtureInstance>& fixtures,
                                      const PatchManager& profiles) {
    std::vector<std::string> warnings;
    std::set<int> seenIds;
    // universe -> list of (begin, end, fixtureId)
    std::map<int, std::vector<std::pair<std::pair<int, int>, int>>> ranges;

    for (const auto& f : fixtures) {
        const std::string label = "Fixture " + std::to_string(f.id) +
                                  (f.name.empty() ? "" : " (" + f.name + ")");
        if (!seenIds.insert(f.id).second)
            warnings.push_back(label + ": duplicate fixture id");
        if (f.universe < 1)
            warnings.push_back(label + ": invalid universe " + std::to_string(f.universe));
        if (f.address < 1 || f.address > 512)
            warnings.push_back(label + ": address " + std::to_string(f.address) +
                               " outside 1..512");
        const int footprint = profiles.footprintOf(f);
        if (footprint < 0) {
            warnings.push_back(label + ": unknown profile/mode '" + f.profileId +
                               "' / '" + f.modeName + "'");
            continue;
        }
        const int end = f.address + footprint - 1;
        if (end > 512)
            warnings.push_back(label + ": footprint " + std::to_string(footprint) +
                               " at " + formatAddress(f.universe, f.address) +
                               " spills past channel 512 (ends at " +
                               std::to_string(end) + ")");
        ranges[f.universe].push_back({{f.address, end}, f.id});
    }
    for (auto& [universe, list] : ranges) {
        std::sort(list.begin(), list.end());
        for (std::size_t i = 1; i < list.size(); ++i) {
            if (list[i].first.first <= list[i - 1].first.second)
                warnings.push_back(
                    "Universe " + std::to_string(universe) + ": fixture " +
                    std::to_string(list[i].second) + " overlaps fixture " +
                    std::to_string(list[i - 1].second) + " (channels " +
                    std::to_string(list[i].first.first) + ".." +
                    std::to_string(list[i - 1].first.second) + ")");
        }
    }
    return warnings;
}

// ---------------------------------------------------------------------------
// Patch sheet
// ---------------------------------------------------------------------------
Report patchSheet(const PatchManager& patch, const FixtureMetaMap& meta,
                  PatchSheetOptions options) {
    Report r = baseReport("Patch Sheet", options);
    auto fixtures = patch.fixtures();
    switch (options.sort) {
    case PatchSort::Address:
        std::sort(fixtures.begin(), fixtures.end(), [](const auto& a, const auto& b) {
            if (a.universe != b.universe) return a.universe < b.universe;
            if (a.address != b.address) return a.address < b.address;
            return a.id < b.id;
        });
        break;
    case PatchSort::FixtureId:
        std::sort(fixtures.begin(), fixtures.end(),
                  [](const auto& a, const auto& b) { return a.id < b.id; });
        break;
    case PatchSort::Position:
        std::sort(fixtures.begin(), fixtures.end(), [&](const auto& a, const auto& b) {
            const auto& ma = metaOf(meta, a.id);
            const auto& mb = metaOf(meta, b.id);
            if (ma.position != mb.position) return ma.position < mb.position;
            if (ma.unit != mb.unit) return ma.unit < mb.unit;
            return a.id < b.id;
        });
        break;
    }

    Table t;
    t.title = "Patch";
    t.columns = {"Fixture", "Name", "Type", "Mode", "Address", "End",
                 "Channels", "Position", "Unit", "Circuit", "Notes"};
    t.columnWeights = {1, 2.2, 2.4, 1.2, 1.1, 1.1, 1, 1.8, 0.8, 1, 2};
    std::set<int> universes;
    for (const auto& f : fixtures) {
        const auto& m = metaOf(meta, f.id);
        const int footprint = patch.footprintOf(f);
        universes.insert(f.universe);
        t.rows.push_back({
            std::to_string(f.id), f.name, typeName(patch, f), f.modeName,
            formatAddress(f.universe, f.address),
            footprint > 0 ? formatAddress(f.universe, f.address + footprint - 1) : "?",
            footprint > 0 ? std::to_string(footprint) : "?",
            m.position, m.unit, m.circuit, m.notes,
        });
    }
    if (fixtures.empty()) t.footnote = "No fixtures patched.";
    r.tables.push_back(std::move(t));

    if (options.universeSummary) {
        Table s;
        s.title = "Universe summary";
        s.columns = {"Universe", "Fixtures", "Channels used", "Channels free",
                     "Utilisation", "Highest channel"};
        s.columnWeights = {1.2, 1.2, 1.6, 1.6, 1.4, 1.6};
        for (int universe : universes) {
            const auto occ = patch.occupancy(universe);
            int used = 0, highest = 0, count = 0;
            for (int i = 0; i < 512; ++i)
                if (occ[static_cast<std::size_t>(i)] != 0) { ++used; highest = i + 1; }
            for (const auto& f : fixtures) if (f.universe == universe) ++count;
            s.rows.push_back({std::to_string(universe), std::to_string(count),
                              std::to_string(used), std::to_string(512 - used),
                              num(100.0 * used / 512.0) + "%",
                              highest ? std::to_string(highest) : "-"});
        }
        r.tables.push_back(std::move(s));
    }

    r.meta.emplace_back("Fixtures", std::to_string(fixtures.size()));
    r.meta.emplace_back("Universes", std::to_string(universes.size()));
    addWarnings(r, patch, options);
    return r;
}

// ---------------------------------------------------------------------------
// Channel hookup
// ---------------------------------------------------------------------------
Report channelHookup(const PatchManager& patch, const FixtureMetaMap& meta,
                     HookupOptions options) {
    Report r = baseReport("Channel Hookup", options);
    const auto fixtures = patch.fixtures();

    struct Slot { int universe, channel, fixtureId; std::string attribute; };
    std::vector<Slot> slots;
    std::set<int> universes;
    for (const auto& f : fixtures) {
        universes.insert(f.universe);
        const auto* profile = patch.profile(f.profileId);
        const auto* mode = profile ? profile->findMode(f.modeName) : nullptr;
        if (!mode) {
            slots.push_back({f.universe, f.address, f.id, "?"});
            continue;
        }
        int offset = 0;
        for (const auto& ch : mode->channels) {
            const int width = std::max(1, ch.byteWidth());
            static const char* kParts[] = {"coarse", "fine", "extra-fine", "ultra-fine"};
            for (int i = 0; i < width; ++i) {
                std::string attr = ch.attribute;
                if (width > 1) attr += " (" + std::string(kParts[std::min(i, 3)]) + ")";
                slots.push_back({f.universe, f.address + offset + i, f.id, attr});
            }
            offset += width;
        }
    }
    std::sort(slots.begin(), slots.end(), [](const Slot& a, const Slot& b) {
        if (a.universe != b.universe) return a.universe < b.universe;
        if (a.channel != b.channel) return a.channel < b.channel;
        return a.fixtureId < b.fixtureId;
    });

    Table t;
    t.title = "Hookup";
    t.columns = {"Address", "Fixture", "Name", "Attribute", "Circuit", "Position"};
    t.columnWeights = {1.1, 1, 2.2, 2.2, 1.1, 1.8};
    for (const auto& s : slots) {
        const auto* f = patch.fixture(s.fixtureId);
        const auto& m = metaOf(meta, s.fixtureId);
        t.rows.push_back({formatAddress(s.universe, s.channel),
                          std::to_string(s.fixtureId),
                          f ? f->name : "", s.attribute, m.circuit, m.position});
    }
    if (slots.empty()) t.footnote = "No fixtures patched.";
    r.tables.push_back(std::move(t));

    if (options.includeFreeRanges) {
        Table free_;
        free_.title = "Free channel ranges";
        free_.columns = {"Universe", "Free range", "Channels"};
        free_.columnWeights = {1.2, 2, 1.2};
        int maxUniverse = universes.empty() ? 0 : *universes.rbegin();
        for (int u = 1; u <= maxUniverse; ++u) {
            if (options.onlyPatchedUniverses && !universes.count(u)) continue;
            const auto occ = patch.occupancy(u);
            int start = -1;
            for (int i = 0; i <= 512; ++i) {
                const bool isFree = i < 512 && occ[static_cast<std::size_t>(i)] == 0;
                if (isFree && start < 0) start = i + 1;
                if (!isFree && start >= 0) {
                    const int end = i;  // last free channel (1-based)
                    free_.rows.push_back(
                        {std::to_string(u),
                         start == end ? std::to_string(start)
                                      : std::to_string(start) + "-" + std::to_string(end),
                         std::to_string(end - start + 1)});
                    start = -1;
                }
            }
        }
        r.tables.push_back(std::move(free_));
    }

    r.meta.emplace_back("Fixtures", std::to_string(fixtures.size()));
    r.meta.emplace_back("Channels used", std::to_string(slots.size()));
    addWarnings(r, patch, options);
    return r;
}

// ---------------------------------------------------------------------------
// Magic sheet
// ---------------------------------------------------------------------------
int MagicGroup::rows() const {
    if (cells.empty() || columns < 1) return 0;
    return static_cast<int>((cells.size() + static_cast<std::size_t>(columns) - 1) /
                            static_cast<std::size_t>(columns));
}

MagicSheet magicSheet(const PatchManager& patch, const FixtureMetaMap& meta,
                      int columnsPerGroup, std::string showName) {
    MagicSheet sheet;
    sheet.showName = std::move(showName);
    const int cols = std::max(1, columnsPerGroup);

    // Fixture -> first group name (fallback grouping when no position set).
    std::map<int, std::string> groupOf;
    for (const auto& g : patch.groups())
        for (int id : g.fixtureIds) groupOf.emplace(id, g.name);

    std::map<std::string, std::vector<MagicCell>> byTitle;  // sorted by title
    for (const auto& f : patch.fixtures()) {
        const auto& m = metaOf(meta, f.id);
        std::string title = m.position;
        if (title.empty()) {
            const auto it = groupOf.find(f.id);
            title = it != groupOf.end() ? it->second : "Unassigned";
        }
        MagicCell cell;
        cell.fixtureId = f.id;
        cell.name = f.name;
        cell.type = typeName(patch, f);
        cell.address = formatAddress(f.universe, f.address);
        cell.unit = m.unit;
        cell.color = m.color;
        cell.purpose = m.purpose;
        byTitle[title].push_back(std::move(cell));
        ++sheet.fixtureCount;
    }
    for (auto& [title, cells] : byTitle) {
        std::sort(cells.begin(), cells.end(), [](const MagicCell& a, const MagicCell& b) {
            if (a.unit != b.unit) return a.unit < b.unit;
            return a.fixtureId < b.fixtureId;
        });
        MagicGroup group;
        group.title = title;
        group.columns = cols;
        for (std::size_t i = 0; i < cells.size(); ++i) {
            cells[i].column = static_cast<int>(i % static_cast<std::size_t>(cols));
            cells[i].row = static_cast<int>(i / static_cast<std::size_t>(cols));
        }
        group.cells = std::move(cells);
        sheet.groups.push_back(std::move(group));
    }
    return sheet;
}

Table MagicSheet::toTable() const {
    Table t;
    t.title = title;
    t.columns = {"Group", "Fixture", "Name", "Type", "Address", "Unit",
                 "Colour", "Purpose"};
    t.columnWeights = {1.8, 1, 2.2, 2.4, 1.1, 0.8, 1, 2};
    for (const auto& g : groups)
        for (const auto& c : g.cells)
            t.rows.push_back({g.title, std::to_string(c.fixtureId), c.name, c.type,
                              c.address, c.unit, c.color, c.purpose});
    return t;
}

Report MagicSheet::toReport() const {
    Report r;
    r.title = title;
    r.showName = showName;
    if (!showName.empty()) r.meta.emplace_back("Show", showName);
    r.meta.emplace_back("Fixtures", std::to_string(fixtureCount));
    r.meta.emplace_back("Groups", std::to_string(groups.size()));
    r.tables.push_back(toTable());
    return r;
}

// ---------------------------------------------------------------------------
// Cue list report
// ---------------------------------------------------------------------------
namespace {

Table cueTable(const core::Sequence& sequence, double& runtimeOut) {
    Table t;
    t.title = "Sequence " + std::to_string(sequence.id) +
              (sequence.name.empty() ? "" : " — " + sequence.name) +
              (sequence.tracking ? " (tracking)" : " (cue-only)");
    t.columns = {"Cue", "Name", "Fade in", "Fade out", "Delay", "Follow",
                 "Fixtures", "Attributes", "Changed"};
    t.columnWeights = {0.8, 2.6, 1, 1, 1, 1.2, 1.1, 1.2, 1.1};

    core::AttributeValues tracked;
    runtimeOut = 0.0;
    for (const auto& cue : sequence.cues()) {
        std::size_t attributes = 0, changed = 0;
        if (!sequence.tracking) tracked.clear();
        for (const auto& [fixtureId, attrs] : cue.values) {
            for (const auto& [attr, value] : attrs) {
                ++attributes;
                const auto fit = tracked.find(fixtureId);
                const bool differs =
                    fit == tracked.end() || !fit->second.count(attr) ||
                    std::abs(fit->second.at(attr) - value) > 1e-9;
                if (differs) ++changed;
                tracked[fixtureId][attr] = value;
            }
        }
        runtimeOut += cue.delay + cue.fadeIn + (cue.follow ? cue.followTime : 0.0);
        t.rows.push_back({
            std::to_string(cue.number), cue.name,
            formatSeconds(cue.fadeIn, true), formatSeconds(cue.fadeOut, true),
            formatSeconds(cue.delay, true),
            cue.follow ? formatSeconds(cue.followTime) : "-",
            std::to_string(cue.values.size()), std::to_string(attributes),
            std::to_string(changed),
        });
    }
    if (sequence.cues().empty()) t.footnote = "No cues stored.";
    return t;
}

} // namespace

Report cueListReport(const core::Sequence& sequence, ReportOptions options) {
    Report r = baseReport("Cue List", options);
    double runtime = 0.0;
    r.tables.push_back(cueTable(sequence, runtime));
    r.meta.emplace_back("Cues", std::to_string(sequence.cues().size()));
    r.meta.emplace_back("Timed runtime (excl. manual GO)", formatSeconds(runtime));
    return r;
}

Report cueListReport(const core::Console& console, ReportOptions options) {
    Report r = baseReport("Cue List", options);
    std::size_t totalCues = 0;
    for (const auto& [id, sequence] : console.sequences) {
        double runtime = 0.0;
        r.tables.push_back(cueTable(sequence, runtime));
        totalCues += sequence.cues().size();
        r.notes.push_back("Sequence " + std::to_string(id) +
                          " timed runtime (excl. manual GO): " +
                          formatSeconds(runtime));
    }
    if (console.sequences.empty()) r.notes.push_back("No sequences in show.");
    r.meta.emplace_back("Sequences", std::to_string(console.sequences.size()));
    r.meta.emplace_back("Cues", std::to_string(totalCues));
    return r;
}

// ---------------------------------------------------------------------------
// Fixture schedule
// ---------------------------------------------------------------------------
Report fixtureSchedule(const PatchManager& patch, const FixtureMetaMap& meta,
                       ReportOptions options) {
    Report r = baseReport("Fixture Schedule", options);
    const auto fixtures = patch.fixtures();

    struct Agg {
        std::string type, mode;
        int count = 0, footprint = 0;
        double powerW = 0.0, weightKg = 0.0;
        std::set<std::string> positions;
    };
    std::map<std::pair<std::string, std::string>, Agg> byType;
    double totalPower = 0.0, totalWeight = 0.0;
    int totalChannels = 0;
    for (const auto& f : fixtures) {
        const auto& m = metaOf(meta, f.id);
        Agg& a = byType[{typeName(patch, f), f.modeName}];
        a.type = typeName(patch, f);
        a.mode = f.modeName;
        ++a.count;
        const int fp = patch.footprintOf(f);
        if (fp > 0) { a.footprint = fp; totalChannels += fp; }
        a.powerW += m.powerW;
        a.weightKg += m.weightKg;
        totalPower += m.powerW;
        totalWeight += m.weightKg;
        if (!m.position.empty()) a.positions.insert(m.position);
    }

    Table t;
    t.title = "By type";
    t.columns = {"Type", "Mode", "Qty", "Channels each", "Channels total",
                 "Power (W)", "Weight (kg)", "Positions"};
    t.columnWeights = {2.6, 1.2, 0.8, 1.4, 1.4, 1.2, 1.2, 2.4};
    for (const auto& [key, a] : byType) {
        t.rows.push_back({a.type, a.mode, std::to_string(a.count),
                          a.footprint ? std::to_string(a.footprint) : "?",
                          a.footprint ? std::to_string(a.footprint * a.count) : "?",
                          num(a.powerW, 0), num(a.weightKg), 
                          join(std::vector<std::string>(a.positions.begin(),
                                                        a.positions.end()), ", ")});
    }
    t.rows.push_back({"TOTAL", "", std::to_string(fixtures.size()), "",
                      std::to_string(totalChannels), num(totalPower, 0),
                      num(totalWeight), ""});
    r.tables.push_back(std::move(t));

    // Instrument schedule: position/unit order, the hang-and-focus sheet.
    auto sorted = fixtures;
    std::sort(sorted.begin(), sorted.end(), [&](const auto& a, const auto& b) {
        const auto& ma = metaOf(meta, a.id);
        const auto& mb = metaOf(meta, b.id);
        if (ma.position != mb.position) return ma.position < mb.position;
        if (ma.unit != mb.unit) return ma.unit < mb.unit;
        return a.id < b.id;
    });
    Table inst;
    inst.title = "Instrument schedule";
    inst.columns = {"Position", "Unit", "Fixture", "Type", "Mode", "Address",
                    "Circuit", "Colour", "Gobo", "Purpose", "Power (W)"};
    inst.columnWeights = {1.8, 0.8, 1, 2.4, 1.1, 1.1, 1, 1, 1, 2, 1.1};
    for (const auto& f : sorted) {
        const auto& m = metaOf(meta, f.id);
        inst.rows.push_back({m.position, m.unit, std::to_string(f.id),
                             typeName(patch, f), f.modeName,
                             formatAddress(f.universe, f.address), m.circuit,
                             m.color, m.gobo, m.purpose,
                             m.powerW > 0 ? num(m.powerW, 0) : ""});
    }
    if (fixtures.empty()) inst.footnote = "No fixtures patched.";
    r.tables.push_back(std::move(inst));

    r.meta.emplace_back("Fixtures", std::to_string(fixtures.size()));
    r.meta.emplace_back("Total power", num(totalPower, 0) + " W");
    r.meta.emplace_back("Total weight", num(totalWeight) + " kg");
    addWarnings(r, patch, options);
    return r;
}

} // namespace lumen::paperwork

// Patch spreadsheet model + multi-break patching over core::PatchManager.
// See include/lumen/patch2/spreadsheet.hpp for the representation contract.
#include "lumen/patch2/spreadsheet.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>

namespace lumen::patch2 {
namespace {

using core::FixtureInstance;
using core::PatchManager;
using core::PatchResult;

// Counts real manager undo steps; a failed step is returned, never hidden.
struct Applier {
    PatchManager& m;
    int steps = 0;
    PatchResult run(PatchResult r) {
        if (r.ok) ++steps;
        return r;
    }
};

bool parseIntStrict(const std::string& text, int& out) {
    std::size_t i = 0;
    while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i]))) ++i;
    std::size_t j = text.size();
    while (j > i && std::isspace(static_cast<unsigned char>(text[j - 1]))) --j;
    if (i == j) return false;
    bool neg = false;
    if (text[i] == '-' || text[i] == '+') { neg = text[i] == '-'; ++i; }
    if (i == j) return false;
    long long v = 0;
    for (; i < j; ++i) {
        if (!std::isdigit(static_cast<unsigned char>(text[i]))) return false;
        v = v * 10 + (text[i] - '0');
        if (v > 2000000000LL) return false;
    }
    out = static_cast<int>(neg ? -v : v);
    return true;
}

std::string trim(const std::string& s) {
    std::size_t i = 0, j = s.size();
    while (i < j && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    while (j > i && std::isspace(static_cast<unsigned char>(s[j - 1]))) --j;
    return s.substr(i, j - i);
}

// Slice-profile encoding: "<profile>#break<part>.<fixtureId>".
std::string sliceProfileId(const std::string& profile, int part, int fixtureId) {
    return profile + "#break" + std::to_string(part) + "." + std::to_string(fixtureId);
}
std::string sliceModeName(const std::string& mode, int part) {
    return mode + "#break" + std::to_string(part);
}
struct SliceRef { std::string profile; int part = 0; int fixtureId = 0; };
std::optional<SliceRef> parseSlice(const std::string& profileId) {
    const std::size_t hash = profileId.rfind("#break");
    if (hash == std::string::npos || hash == 0) return std::nullopt;
    const std::string rest = profileId.substr(hash + 6);
    const std::size_t dot = rest.find('.');
    if (dot == std::string::npos) return std::nullopt;
    int part = 0, fixtureId = 0;
    if (!parseIntStrict(rest.substr(0, dot), part) ||
        !parseIntStrict(rest.substr(dot + 1), fixtureId) || part < 1 || fixtureId < 1)
        return std::nullopt;
    return SliceRef{profileId.substr(0, hash), part, fixtureId};
}
std::string stripSliceMode(const std::string& modeName, int part) {
    const std::string suffix = "#break" + std::to_string(part);
    if (modeName.size() > suffix.size() &&
        modeName.compare(modeName.size() - suffix.size(), suffix.size(), suffix) == 0)
        return modeName.substr(0, modeName.size() - suffix.size());
    return modeName;
}
std::string breakName(const std::string& name, int part) {
    return part == 1 ? name : name + " [break " + std::to_string(part) + "]";
}
std::string stripBreakName(const std::string& name, int part) {
    const std::string suffix = " [break " + std::to_string(part) + "]";
    if (name.size() > suffix.size() &&
        name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0)
        return name.substr(0, name.size() - suffix.size());
    return name;
}

// Channel slices of a mode for the given break footprints; empty + error
// when a boundary would split a multi-byte attribute or sums mismatch.
std::vector<std::vector<core::ChannelDef>> sliceChannels(
    const core::FixtureMode& mode, const std::vector<int>& footprints, std::string& error) {
    std::vector<std::vector<core::ChannelDef>> out;
    std::size_t ch = 0;
    int offset = 0;
    for (int fp : footprints) {
        if (fp < 1) { error = "break footprint must be >= 1"; return {}; }
        std::vector<core::ChannelDef> slice;
        int got = 0;
        while (got < fp) {
            if (ch >= mode.channels.size()) {
                error = "break footprints exceed mode footprint " +
                        std::to_string(mode.footprint());
                return {};
            }
            const int w = mode.channels[ch].byteWidth();
            if (got + w > fp) {
                error = "break boundary at slot " + std::to_string(offset + fp) +
                        " splits attribute " + mode.channels[ch].attribute;
                return {};
            }
            slice.push_back(mode.channels[ch++]);
            got += w;
        }
        offset += fp;
        out.push_back(std::move(slice));
    }
    if (ch != mode.channels.size()) {
        error = "break footprints sum to " + std::to_string(offset) +
                ", mode footprint is " + std::to_string(mode.footprint());
        return {};
    }
    return out;
}

void addSliceProfiles(PatchManager& m, const core::FixtureProfile& orig,
                      const std::string& modeName, int fixtureId,
                      const std::vector<std::vector<core::ChannelDef>>& slices) {
    for (std::size_t i = 0; i < slices.size(); ++i) {
        const int part = static_cast<int>(i) + 1;
        core::FixtureProfile p;
        p.id = sliceProfileId(orig.id, part, fixtureId);
        p.manufacturer = orig.manufacturer;
        p.name = orig.name + " break " + std::to_string(part);
        p.modes.push_back(core::FixtureMode{sliceModeName(modeName, part), slices[i]});
        m.addProfile(std::move(p)); // library data; replaces any stale slice
    }
}

std::vector<int> groupsOf(const PatchManager& m, int fixtureId) {
    std::vector<int> out;
    for (const auto& g : m.groups())
        if (std::find(g.fixtureIds.begin(), g.fixtureIds.end(), fixtureId) != g.fixtureIds.end())
            out.push_back(g.id);
    return out;
}
PatchResult restoreGroups(Applier& a, int fixtureId, const std::vector<int>& groupIds) {
    for (int gid : groupIds) {
        const core::Group* g = a.m.group(gid);
        if (g && std::find(g->fixtureIds.begin(), g->fixtureIds.end(), fixtureId) ==
                     g->fixtureIds.end())
            if (auto r = a.run(a.m.addToGroup(gid, fixtureId)); !r.ok) return r;
    }
    return PatchResult::success();
}

int allocateCompanionId(const PatchManager& m, const std::set<int>& alsoTaken) {
    int id = kCompanionIdBase;
    while (m.fixture(id) || alsoTaken.count(id)) ++id;
    return id;
}

} // namespace

// ------------------------------------------------------------------ refresh
void PatchSpreadsheet::refresh() {
    rows_.clear();
    undoStack_.clear();
    redoStack_.clear();
    std::map<int, SheetRow> byFixture;
    for (const auto& f : manager_.fixtures()) {
        const int fp = manager_.footprintOf(f);
        if (auto slice = parseSlice(f.profileId)) {
            SheetRow& row = byFixture[slice->fixtureId];
            row.fixtureId = slice->fixtureId;
            row.profileId = slice->profile;
            row.modeName = stripSliceMode(f.modeName, slice->part);
            if (slice->part == 1 || row.name.empty())
                row.name = stripBreakName(f.name, slice->part);
            BreakPart b;
            b.part = slice->part;
            b.managerId = f.id;
            b.universe = f.universe;
            b.address = f.address;
            b.footprint = fp;
            row.breaks.push_back(b);
        } else {
            SheetRow& row = byFixture[f.id];
            row.fixtureId = f.id;
            row.name = f.name;
            row.profileId = f.profileId;
            row.modeName = f.modeName;
            row.breaks.push_back(BreakPart{1, f.id, f.universe, f.address, fp, 0});
        }
    }
    for (auto& [id, row] : byFixture) {
        std::sort(row.breaks.begin(), row.breaks.end(),
                  [](const BreakPart& a, const BreakPart& b) { return a.part < b.part; });
        int offset = 0;
        for (auto& b : row.breaks) {
            b.slotOffset = offset;
            offset += std::max(0, b.footprint);
        }
        const auto groups = groupsOf(manager_, id);
        if (!groups.empty()) row.group = manager_.group(groups.front())->name;
        rows_.push_back(std::move(row));
    }
}

const SheetRow* PatchSpreadsheet::row(int fixtureId) const {
    for (const auto& r : rows_)
        if (r.fixtureId == fixtureId) return &r;
    return nullptr;
}

std::string PatchSpreadsheet::fingerprint() const {
    std::string out;
    for (const auto& f : manager_.fixtures()) {
        out += std::to_string(f.id) + "|" + f.name + "|" + f.profileId + "|" + f.modeName +
               "|" + std::to_string(f.universe) + "|" + std::to_string(f.address) + ";";
    }
    return out;
}

template <typename Apply>
OpResult PatchSpreadsheet::transact(Apply&& apply) {
    PatchManager trial = manager_;
    OpResult preview = apply(trial);
    if (!preview.ok) return preview; // refused on the trial: real state untouched
    HistoryEntry entry;
    entry.rowsBefore = rows_;
    entry.fingerprintBefore = fingerprint();
    OpResult applied = apply(manager_);
    if (!applied.ok) { // should not happen after a clean trial; roll back
        for (int i = 0; i < applied.undoSteps; ++i) manager_.undo();
        refresh();
        return OpResult::fail("apply failed after validation, rolled back: " + applied.error);
    }
    entry.undoSteps = applied.undoSteps;
    entry.fingerprintAfter = fingerprint();
    const auto undo = undoStack_;
    const auto redo = redoStack_;
    refresh(); // rebuild rows (also clears history; restore + push below)
    entry.rowsAfter = rows_;
    undoStack_ = undo;
    redoStack_.clear();
    (void)redo;
    if (entry.undoSteps > 0) undoStack_.push_back(std::move(entry));
    return applied;
}

bool PatchSpreadsheet::undo() {
    if (undoStack_.empty()) { lastUndoError_ = "nothing to undo"; return false; }
    HistoryEntry entry = undoStack_.back();
    if (fingerprint() != entry.fingerprintAfter) {
        lastUndoError_ = "patch changed outside the spreadsheet; undo refused";
        return false;
    }
    for (int i = 0; i < entry.undoSteps; ++i)
        if (!manager_.undo()) {
            lastUndoError_ = "manager undo stack exhausted";
            return false;
        }
    undoStack_.pop_back();
    redoStack_.push_back(entry);
    const auto undo = undoStack_;
    const auto redo = redoStack_;
    refresh();
    undoStack_ = undo;
    redoStack_ = redo;
    lastUndoError_.clear();
    return true;
}

bool PatchSpreadsheet::redo() {
    if (redoStack_.empty()) { lastUndoError_ = "nothing to redo"; return false; }
    HistoryEntry entry = redoStack_.back();
    if (fingerprint() != entry.fingerprintBefore) {
        lastUndoError_ = "patch changed outside the spreadsheet; redo refused";
        return false;
    }
    for (int i = 0; i < entry.undoSteps; ++i)
        if (!manager_.redo()) {
            lastUndoError_ = "manager redo stack exhausted";
            return false;
        }
    redoStack_.pop_back();
    undoStack_.push_back(entry);
    const auto undo = undoStack_;
    const auto redo = redoStack_;
    refresh();
    undoStack_ = undo;
    redoStack_ = redo;
    lastUndoError_.clear();
    return true;
}

// ------------------------------------------------------- occupancy/conflicts
std::array<int, 512> PatchSpreadsheet::occupancy(int universe) const {
    std::array<int, 512> occ{};
    occ.fill(0);
    for (const auto& r : rows_)
        for (const auto& b : r.breaks) {
            if (b.universe != universe || b.footprint < 1) continue;
            for (int ch = std::max(1, b.address);
                 ch <= std::min(512, b.address + b.footprint - 1); ++ch)
                occ[static_cast<std::size_t>(ch - 1)] = r.fixtureId;
        }
    return occ;
}

ConflictReport PatchSpreadsheet::conflicts() const {
    std::vector<PatchedFixture> expanded;
    std::map<int, int> parentOf;
    for (const auto& r : rows_)
        for (const auto& b : r.breaks) {
            parentOf[b.managerId] = r.fixtureId;
            expanded.push_back(PatchedFixture{b.managerId, breakName(r.name, b.part),
                                              r.profileId, r.modeName, b.universe, b.address,
                                              b.footprint});
        }
    ConflictReport report = detectConflicts(expanded);
    for (auto& c : report.conflicts)
        for (int& id : c.fixtureIds)
            if (auto it = parentOf.find(id); it != parentOf.end()) id = it->second;
    return report;
}

// ---------------------------------------------------------------- cell edit
namespace {
OpResult applyCellEdit(PatchManager& m, const SheetRow& row, const CellEdit& edit) {
    Applier a{m};
    auto done = [&]() { return OpResult::success(a.steps); };
    switch (edit.column) {
    case SheetColumn::Name: {
        const std::string name = trim(edit.value);
        if (name.empty()) return OpResult::fail("name must not be empty");
        for (const auto& b : row.breaks)
            if (auto r = a.run(m.rename(b.managerId, breakName(name, b.part))); !r.ok)
                return OpResult::fail(r.error);
        return done();
    }
    case SheetColumn::Universe:
    case SheetColumn::Address: {
        int value = 0;
        if (!parseIntStrict(edit.value, value))
            return OpResult::fail("not an integer: '" + edit.value + "'");
        const BreakPart* part = nullptr;
        for (const auto& b : row.breaks)
            if (b.part == edit.part) part = &b;
        if (!part)
            return OpResult::fail("fixture " + std::to_string(edit.fixtureId) + " has no break " +
                                  std::to_string(edit.part));
        const int universe = edit.column == SheetColumn::Universe ? value : part->universe;
        const int address = edit.column == SheetColumn::Address ? value : part->address;
        if (auto r = a.run(m.move(part->managerId, universe, address)); !r.ok)
            return OpResult::fail(r.error);
        return done();
    }
    case SheetColumn::Profile:
    case SheetColumn::Mode: {
        if (row.multiBreak())
            return OpResult::fail("merge breaks before changing profile/mode of fixture " +
                                  std::to_string(row.fixtureId));
        const std::string profileId =
            edit.column == SheetColumn::Profile ? trim(edit.value) : row.profileId;
        std::string modeName =
            edit.column == SheetColumn::Mode ? trim(edit.value) : row.modeName;
        const core::FixtureProfile* profile = m.profile(profileId);
        if (!profile) return OpResult::fail("unknown profile: " + profileId);
        // Profile change keeps the mode when it exists there, else falls
        // back to the new profile's first mode (spreadsheet behaviour).
        if (edit.column == SheetColumn::Profile && !profile->findMode(modeName))
            modeName = profile->modes.front().name;
        if (!profile->findMode(modeName))
            return OpResult::fail("unknown mode " + modeName + " for profile " + profileId);
        const auto groups = groupsOf(m, row.fixtureId);
        if (auto r = a.run(m.unpatch(row.fixtureId)); !r.ok) return OpResult::fail(r.error);
        FixtureInstance next{row.fixtureId, row.name, profileId, modeName,
                             row.breaks[0].universe, row.breaks[0].address};
        if (auto r = a.run(m.patch(next)); !r.ok) return OpResult::fail(r.error);
        if (auto r = restoreGroups(a, row.fixtureId, groups); !r.ok)
            return OpResult::fail(r.error);
        return done();
    }
    }
    return OpResult::fail("unknown column");
}
} // namespace

std::string PatchSpreadsheet::validateCell(const CellEdit& edit) const {
    const SheetRow* r = row(edit.fixtureId);
    if (!r) return "no fixture " + std::to_string(edit.fixtureId);
    PatchManager trial = manager_;
    OpResult result = applyCellEdit(trial, *r, edit);
    return result.ok ? std::string() : result.error;
}

OpResult PatchSpreadsheet::editCell(const CellEdit& edit) {
    const SheetRow* r = row(edit.fixtureId);
    if (!r) return OpResult::fail("no fixture " + std::to_string(edit.fixtureId));
    const SheetRow snapshot = *r;
    return transact([&](PatchManager& m) { return applyCellEdit(m, snapshot, edit); });
}

OpResult PatchSpreadsheet::addFixture(FixtureInstance fixture) {
    if (fixture.id >= kCompanionIdBase)
        return OpResult::fail("fixture ids >= " + std::to_string(kCompanionIdBase) +
                              " are reserved for break companions");
    return transact([&](PatchManager& m) {
        Applier a{m};
        if (auto r = a.run(m.patch(fixture)); !r.ok) return OpResult::fail(r.error);
        return OpResult::success(a.steps);
    });
}

OpResult PatchSpreadsheet::removeFixture(int fixtureId) {
    const SheetRow* r = row(fixtureId);
    if (!r) return OpResult::fail("no fixture " + std::to_string(fixtureId));
    const SheetRow snapshot = *r;
    return transact([&](PatchManager& m) {
        Applier a{m};
        for (auto it = snapshot.breaks.rbegin(); it != snapshot.breaks.rend(); ++it)
            if (auto res = a.run(m.unpatch(it->managerId)); !res.ok)
                return OpResult::fail(res.error);
        return OpResult::success(a.steps);
    });
}

// --------------------------------------------------------------- multi-break
OpResult PatchSpreadsheet::splitBreaks(int fixtureId, std::vector<int> breakFootprints,
                                       std::vector<std::pair<int, int>> placements) {
    const SheetRow* r = row(fixtureId);
    if (!r) return OpResult::fail("no fixture " + std::to_string(fixtureId));
    if (r->multiBreak())
        return OpResult::fail("fixture " + std::to_string(fixtureId) +
                              " already has breaks; merge first");
    if (breakFootprints.size() < 2)
        return OpResult::fail("split needs at least 2 breaks");
    if (placements.size() != breakFootprints.size())
        return OpResult::fail("placements must match break count");
    const SheetRow snapshot = *r;
    return transact([&](PatchManager& m) {
        const core::FixtureProfile* profile = m.profile(snapshot.profileId);
        if (!profile) return OpResult::fail("unknown profile: " + snapshot.profileId);
        const core::FixtureMode* mode = profile->findMode(snapshot.modeName);
        if (!mode) return OpResult::fail("unknown mode: " + snapshot.modeName);
        std::string error;
        auto slices = sliceChannels(*mode, breakFootprints, error);
        if (slices.empty()) return OpResult::fail(error);
        addSliceProfiles(m, *profile, snapshot.modeName, fixtureId, slices);
        const auto groups = groupsOf(m, fixtureId);
        Applier a{m};
        if (auto res = a.run(m.unpatch(fixtureId)); !res.ok) return OpResult::fail(res.error);
        std::vector<FixtureInstance> parts;
        std::set<int> taken;
        for (std::size_t i = 0; i < breakFootprints.size(); ++i) {
            const int part = static_cast<int>(i) + 1;
            int managerId = fixtureId;
            if (part > 1) {
                managerId = allocateCompanionId(m, taken);
                taken.insert(managerId);
            }
            parts.push_back(FixtureInstance{managerId, breakName(snapshot.name, part),
                                            sliceProfileId(snapshot.profileId, part, fixtureId),
                                            sliceModeName(snapshot.modeName, part),
                                            placements[i].first, placements[i].second});
        }
        if (auto res = a.run(m.patchBatch(parts)); !res.ok) return OpResult::fail(res.error);
        if (auto res = restoreGroups(a, fixtureId, groups); !res.ok)
            return OpResult::fail(res.error);
        return OpResult::success(a.steps);
    });
}

OpResult PatchSpreadsheet::mergeBreaks(int fixtureId, int universe, int address) {
    const SheetRow* r = row(fixtureId);
    if (!r) return OpResult::fail("no fixture " + std::to_string(fixtureId));
    if (!r->multiBreak())
        return OpResult::fail("fixture " + std::to_string(fixtureId) + " has a single break");
    const SheetRow snapshot = *r;
    return transact([&](PatchManager& m) {
        const auto groups = groupsOf(m, fixtureId);
        Applier a{m};
        for (auto it = snapshot.breaks.rbegin(); it != snapshot.breaks.rend(); ++it)
            if (auto res = a.run(m.unpatch(it->managerId)); !res.ok)
                return OpResult::fail(res.error);
        FixtureInstance whole{fixtureId, snapshot.name, snapshot.profileId, snapshot.modeName,
                              universe, address};
        if (auto res = a.run(m.patch(whole)); !res.ok) return OpResult::fail(res.error);
        if (auto res = restoreGroups(a, fixtureId, groups); !res.ok)
            return OpResult::fail(res.error);
        return OpResult::success(a.steps);
    });
}

// ---------------------------------------------------------------- batch fill
OpResult PatchSpreadsheet::fillAddresses(const std::vector<int>& fixtureIds, int universe,
                                         int address, int gap, bool wrap) {
    if (fixtureIds.empty()) return OpResult::fail("no fixtures selected");
    if (gap < 0) return OpResult::fail("gap must be >= 0");
    std::vector<SheetRow> selected;
    std::set<int> seen;
    for (int id : fixtureIds) {
        const SheetRow* r = row(id);
        if (!r) return OpResult::fail("no fixture " + std::to_string(id));
        if (!seen.insert(id).second)
            return OpResult::fail("fixture " + std::to_string(id) + " listed twice");
        for (const auto& b : r->breaks)
            if (b.universe != r->breaks[0].universe)
                return OpResult::fail(
                    "fixture " + std::to_string(id) +
                    " has breaks in multiple universes; fill would re-home them, refused");
        selected.push_back(*r);
    }
    // Compute target break-1 placements sequentially.
    std::vector<Move> moves;
    int u = universe, addr = address;
    for (const auto& r : selected) {
        const int fp = r.breaks[0].footprint;
        if (fp < 1) return OpResult::fail("fixture " + std::to_string(r.fixtureId) +
                                          " has unknown footprint");
        if (addr + fp - 1 > 512) {
            if (!wrap)
                return OpResult::fail("fill runs past U" + std::to_string(u) + ".512 at fixture " +
                                      std::to_string(r.fixtureId));
            ++u;
            addr = 1;
            if (addr + fp - 1 > 512)
                return OpResult::fail("fixture " + std::to_string(r.fixtureId) +
                                      " footprint exceeds one universe");
        }
        const int delta = addr - r.breaks[0].address;
        for (const auto& b : r.breaks)
            moves.push_back(Move{b.managerId, b.universe, b.address, u, b.address + delta});
        addr += fp + gap;
    }
    return transact([&](PatchManager& m) { return applyMoves(m, moves); });
}

OpResult PatchSpreadsheet::fillNames(const std::vector<int>& fixtureIds,
                                     const std::string& pattern) {
    if (fixtureIds.empty()) return OpResult::fail("no fixtures selected");
    if (trim(pattern).empty()) return OpResult::fail("name pattern must not be empty");
    std::vector<SheetRow> selected;
    for (int id : fixtureIds) {
        const SheetRow* r = row(id);
        if (!r) return OpResult::fail("no fixture " + std::to_string(id));
        selected.push_back(*r);
    }
    return transact([&](PatchManager& m) {
        Applier a{m};
        for (std::size_t i = 0; i < selected.size(); ++i) {
            std::string name = pattern;
            for (std::size_t pos = 0; (pos = name.find("{n}", pos)) != std::string::npos;)
                name.replace(pos, 3, std::to_string(i + 1));
            for (std::size_t pos = 0; (pos = name.find("{id}", pos)) != std::string::npos;)
                name.replace(pos, 4, std::to_string(selected[i].fixtureId));
            for (const auto& b : selected[i].breaks)
                if (auto r = a.run(m.rename(b.managerId, breakName(name, b.part))); !r.ok)
                    return OpResult::fail(r.error);
        }
        return OpResult::success(a.steps);
    });
}

// ---------------------------------------------------------------------- CSV
namespace {
std::string csvField(const std::string& s) {
    if (s.find_first_of(",\"\n\r") == std::string::npos) return s;
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out += "\"\"";
        else out += c;
    }
    return out + "\"";
}
// RFC4180-lite: quoted fields, "" escape, CRLF/LF rows.
bool parseCsv(const std::string& text, std::vector<std::vector<std::string>>& rows,
              std::string& error) {
    std::vector<std::string> row;
    std::string field;
    bool inQuotes = false, fieldStarted = false;
    auto endField = [&]() { row.push_back(field); field.clear(); fieldStarted = false; };
    auto endRow = [&]() {
        endField();
        if (!(row.size() == 1 && trim(row[0]).empty())) rows.push_back(row);
        row.clear();
    };
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (inQuotes) {
            if (c == '"') {
                if (i + 1 < text.size() && text[i + 1] == '"') { field += '"'; ++i; }
                else inQuotes = false;
            } else field += c;
        } else if (c == '"' && !fieldStarted) {
            inQuotes = true;
            fieldStarted = true;
        } else if (c == ',') endField();
        else if (c == '\n') endRow();
        else if (c == '\r') { /* handled by \n or EOF */ }
        else { field += c; fieldStarted = true; }
    }
    if (inQuotes) { error = "unterminated quoted field"; return false; }
    if (fieldStarted || !row.empty()) endRow();
    return true;
}
} // namespace

std::string PatchSpreadsheet::exportCsv() const {
    std::string out = "fixture_id,name,profile,mode,group,break,universe,address,footprint\n";
    for (const auto& r : rows_)
        for (const auto& b : r.breaks) {
            out += std::to_string(r.fixtureId) + "," + csvField(r.name) + "," +
                   csvField(r.profileId) + "," + csvField(r.modeName) + "," +
                   csvField(r.group) + "," + std::to_string(b.part) + "," +
                   std::to_string(b.universe) + "," + std::to_string(b.address) + "," +
                   std::to_string(b.footprint) + "\n";
        }
    return out;
}

OpResult PatchSpreadsheet::importCsv(const std::string& csv) {
    std::vector<std::vector<std::string>> table;
    std::string error;
    if (!parseCsv(csv, table, error)) return OpResult::fail("csv: " + error);
    if (table.empty()) return OpResult::fail("csv: empty");
    const std::vector<std::string> header = {"fixture_id", "name",   "profile",
                                             "mode",       "group",  "break",
                                             "universe",   "address", "footprint"};
    if (table[0].size() != header.size())
        return OpResult::fail("csv: header must be fixture_id,name,profile,mode,group,"
                              "break,universe,address,footprint");
    for (std::size_t i = 0; i < header.size(); ++i)
        if (trim(table[0][i]) != header[i])
            return OpResult::fail("csv: unexpected header column '" + table[0][i] + "'");

    struct ImportRow {
        int fixtureId; std::string name, profile, mode, group;
        std::map<int, BreakPart> breaks; // part -> placement/footprint
    };
    std::map<int, ImportRow> byId;
    for (std::size_t line = 1; line < table.size(); ++line) {
        const auto& cells = table[line];
        const std::string at = "csv line " + std::to_string(line + 1) + ": ";
        if (cells.size() != header.size())
            return OpResult::fail(at + "expected 9 columns");
        int fixtureId = 0, part = 0, universe = 0, address = 0, footprint = 0;
        if (!parseIntStrict(cells[0], fixtureId) || !parseIntStrict(cells[5], part) ||
            !parseIntStrict(cells[6], universe) || !parseIntStrict(cells[7], address) ||
            !parseIntStrict(cells[8], footprint))
            return OpResult::fail(at + "non-integer numeric field");
        if (fixtureId < 1 || fixtureId >= kCompanionIdBase)
            return OpResult::fail(at + "fixture_id out of range");
        if (part < 1 || footprint < 1)
            return OpResult::fail(at + "break/footprint must be >= 1");
        ImportRow& row = byId[fixtureId];
        if (row.breaks.empty()) {
            row.fixtureId = fixtureId;
            row.name = cells[1];
            row.profile = trim(cells[2]);
            row.mode = trim(cells[3]);
            row.group = cells[4];
        } else if (row.name != cells[1] || row.profile != trim(cells[2]) ||
                   row.mode != trim(cells[3]) || row.group != cells[4]) {
            return OpResult::fail(at + "inconsistent name/profile/mode/group for fixture " +
                                  std::to_string(fixtureId));
        }
        if (!row.breaks.emplace(part, BreakPart{part, 0, universe, address, footprint, 0}).second)
            return OpResult::fail(at + "duplicate break " + std::to_string(part) +
                                  " for fixture " + std::to_string(fixtureId));
    }
    for (const auto& [id, row] : byId) {
        for (std::size_t part = 1; part <= row.breaks.size(); ++part)
            if (!row.breaks.count(static_cast<int>(part)))
                return OpResult::fail("fixture " + std::to_string(id) + " breaks not contiguous");
        const core::FixtureProfile* profile = manager_.profile(row.profile);
        if (!profile) return OpResult::fail("unknown profile: " + row.profile);
        const core::FixtureMode* mode = profile->findMode(row.mode);
        if (!mode) return OpResult::fail("unknown mode " + row.mode + " for " + row.profile);
        std::vector<int> footprints;
        for (const auto& [part, b] : row.breaks) footprints.push_back(b.footprint);
        std::string sliceError;
        if (sliceChannels(*mode, footprints, sliceError).empty())
            return OpResult::fail("fixture " + std::to_string(id) + ": " + sliceError);
    }

    const std::vector<SheetRow> current = rows_;
    return transact([&](PatchManager& m) {
        Applier a{m};
        for (const auto& r : current)
            for (auto it = r.breaks.rbegin(); it != r.breaks.rend(); ++it)
                if (auto res = a.run(m.unpatch(it->managerId)); !res.ok)
                    return OpResult::fail(res.error);
        std::vector<FixtureInstance> instances;
        std::set<int> taken;
        for (const auto& [id, row] : byId) {
            const core::FixtureProfile* profile = m.profile(row.profile);
            const core::FixtureMode* mode = profile->findMode(row.mode);
            std::vector<int> footprints;
            for (const auto& [part, b] : row.breaks) footprints.push_back(b.footprint);
            const bool multi = row.breaks.size() > 1;
            if (multi) {
                std::string sliceError;
                addSliceProfiles(m, *profile, row.mode, id,
                                 sliceChannels(*mode, footprints, sliceError));
            }
            for (const auto& [part, b] : row.breaks) {
                int managerId = id;
                if (part > 1) {
                    managerId = allocateCompanionId(m, taken);
                    taken.insert(managerId);
                }
                instances.push_back(FixtureInstance{
                    managerId, breakName(row.name, part),
                    multi ? sliceProfileId(row.profile, part, id) : row.profile,
                    multi ? sliceModeName(row.mode, part) : row.mode, b.universe, b.address});
            }
        }
        if (!instances.empty())
            if (auto res = a.run(m.patchBatch(instances)); !res.ok)
                return OpResult::fail(res.error);
        // Groups: create missing by name (smallest free group id), add primary.
        for (const auto& [id, row] : byId) {
            if (trim(row.group).empty()) continue;
            int groupId = 0;
            for (const auto& g : m.groups())
                if (g.name == row.group) groupId = g.id;
            if (groupId == 0) {
                groupId = 1;
                while (m.group(groupId)) ++groupId;
                if (auto res = a.run(m.createGroup(groupId, row.group)); !res.ok)
                    return OpResult::fail(res.error);
            }
            if (auto res = restoreGroups(a, id, {groupId}); !res.ok)
                return OpResult::fail(res.error);
        }
        return OpResult::success(a.steps);
    });
}

// ------------------------------------------------------------- DMX footprint
std::optional<AttributeAddress> PatchSpreadsheet::attributeAddress(
    int fixtureId, const std::string& attribute) const {
    const SheetRow* r = row(fixtureId);
    if (!r) return std::nullopt;
    const core::FixtureProfile* profile = manager_.profile(r->profileId);
    if (!profile) return std::nullopt;
    const core::FixtureMode* mode = profile->findMode(r->modeName);
    if (!mode) return std::nullopt;
    const core::ChannelDef* channel = mode->findAttribute(attribute);
    const int offset = mode->attributeOffset(attribute);
    if (!channel || offset < 0) return std::nullopt;
    for (const auto& b : r->breaks)
        if (offset >= b.slotOffset && offset + channel->byteWidth() <= b.slotOffset + b.footprint)
            return AttributeAddress{b.universe, b.address + (offset - b.slotOffset),
                                    channel->bits, b.part};
    return std::nullopt; // attribute split across breaks (refused at split time)
}

bool PatchSpreadsheet::writeAttribute(core::DmxEngine& dmx, const std::string& layer,
                                      int fixtureId, const std::string& attribute,
                                      double value01) const {
    const auto target = attributeAddress(fixtureId, attribute);
    if (!target) return false;
    return dmx.setAttributeNormalized(layer, target->universe, target->channel, target->bits,
                                      value01, core::MergeMode::Ltp);
}

} // namespace lumen::patch2

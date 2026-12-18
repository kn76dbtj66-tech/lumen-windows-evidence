// LUMEN prog4 pool/sheet models (S11.01 preset pool, S08.04 fixture
// sheet). See pool_sheet.hpp. Virtual/demo only: DMX rendering writes
// into the in-memory core::DmxEngine, nothing transmits.
#include "lumen/prog4/pool_sheet.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>

namespace lumen::prog4 {
namespace {

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower((unsigned char)c));
    return s;
}
std::string trim(const std::string& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}
std::string normAttr(const std::string& s) { return lower(trim(s)); }
BatchReport fail(const std::string& m) { return {false, m, 0, 0, {}}; }
BatchReport ok(std::size_t n, const std::string& m = "") {
    return {true, m, n, 0, {}};
}
// Ranked match score for one text field (see PresetSearchHit).
int fieldScore(const std::string& text, const std::string& needle) {
    if (needle.empty()) return 10;
    const std::string t = lower(text);
    if (t == needle) return 100;
    if (t.rfind(needle, 0) == 0) return 80;
    for (std::size_t i = 1; i < t.size(); ++i)
        if ((t[i - 1] == ' ' || t[i - 1] == '-' || t[i - 1] == '_') &&
            t.compare(i, needle.size(), needle) == 0)
            return 60;
    if (t.find(needle) != std::string::npos) return 40;
    return 0;
}
bool passesFilter(const Preset& p, const PresetMeta& meta, bool referenced,
                  const PresetFilter& f) {
    if (!f.tag.empty() && lower(p.tag) != lower(trim(f.tag))) return false;
    if (f.scope && p.scope != *f.scope) return false;
    if (f.locked && p.locked != *f.locked) return false;
    if (f.pinnedOnly && !meta.pinned) return false;
    if (f.referencedOnly && !referenced) return false;
    if (p.valueCount() < f.minValues) return false;
    return true;
}

} // namespace

// ---------------------------------------------------------- DMX rendering
DmxRenderReport renderDeskToEngine(const Prog4Desk& desk,
                                   const core::PatchManager& patch,
                                   core::DmxEngine& engine,
                                   const std::string& layer,
                                   bool clearLayerFirst) {
    DmxRenderReport r;
    if (std::find(engine.layerNames().begin(), engine.layerNames().end(),
                  layer) == engine.layerNames().end())
        engine.addLayer(layer, 100);
    if (clearLayerFirst) engine.clearLayer(layer);
    std::set<FixtureId> writtenFixtures;
    for (const auto& [fid, attrs] : desk.outputValues()) {
        const core::FixtureInstance* inst = patch.fixture(fid);
        if (!inst) { ++r.unpatchedFixtures; continue; }
        const core::FixtureProfile* prof = patch.profile(inst->profileId);
        const core::FixtureMode* mode =
            prof ? prof->findMode(inst->modeName) : nullptr;
        if (!mode) { ++r.unpatchedFixtures; continue; }
        for (const auto& [attr, value] : attrs) {
            const std::string want = normAttr(attr);
            const core::ChannelDef* ch = nullptr;
            int offset = 0, at = 0;
            for (const auto& c : mode->channels) {
                if (normAttr(c.attribute) == want) { ch = &c; offset = at; break; }
                at += c.byteWidth();
            }
            if (!ch) { ++r.unmappedValues; continue; }
            if (engine.setAttributeNormalized(layer, inst->universe,
                                              inst->address + offset,
                                              ch->bits,
                                              std::clamp(value, 0.0, 1.0),
                                              core::MergeMode::Ltp)) {
                ++r.channelsWritten;
                writtenFixtures.insert(fid);
            } else ++r.unmappedValues;
        }
    }
    r.fixturesWritten = writtenFixtures.size();
    r.ok = true;
    r.message = "rendered " + std::to_string(r.channelsWritten) +
                " values (virtual DMX only)";
    return r;
}

// ------------------------------------------------------ preset pool model
void PresetPoolModel::setPool(std::string pool) {
    pool_ = trim(pool).empty() ? "All" : trim(pool);
    desk_.poolView(pool_);
}
std::vector<std::string> PresetPoolModel::pools() const {
    std::vector<std::string> out{"All"};
    for (const auto& g : desk_.prog3.groups.list())
        if (lower(g.name) != "all") out.push_back(g.name);
    for (const auto& name : desk_.prog3.presets.poolNames())
        if (std::none_of(out.begin(), out.end(), [&](const std::string& n) {
                return lower(n) == lower(name);
            }))
            out.push_back(name);
    return out;
}
void PresetPoolModel::setLayout(PoolLayout layout) {
    desk_.poolView(pool_).layout = layout.sanitised();
}
int PresetPoolModel::page() const {
    const auto* v = desk_.findPoolView(pool_);
    return v ? v->page() : 0;
}
int PresetPoolModel::pageCount() const {
    const auto* v = desk_.findPoolView(pool_);
    return v ? v->pageCount(desk_.prog3.presets) : 1;
}
bool PresetPoolModel::goToPage(int p) {
    return desk_.poolView(pool_).goToPage(desk_.prog3.presets, p);
}
bool PresetPoolModel::nextPage(bool wrap) {
    return desk_.poolView(pool_).nextPage(desk_.prog3.presets, wrap);
}
bool PresetPoolModel::previousPage(bool wrap) {
    return desk_.poolView(pool_).previousPage(desk_.prog3.presets, wrap);
}
int PresetPoolModel::cursorSlot() const {
    const auto* v = desk_.findPoolView(pool_);
    return v ? v->cursorSlot() : 1;
}
int PresetPoolModel::moveCursor(int dRow, int dCol) {
    return desk_.poolView(pool_).moveCursor(dRow, dCol);
}
bool PresetPoolModel::goToSlot(int slot) {
    return desk_.poolView(pool_).goToSlot(slot);
}
std::vector<PresetCell> PresetPoolModel::cells() const {
    const PresetPoolView* v = desk_.findPoolView(pool_);
    PresetPoolView fallback(pool_, PoolLayout{});
    return (v ? *v : fallback)
        .cells(desk_.prog3.presets, &desk_.presetMeta, &desk_.presetRefs);
}
std::optional<PresetCell> PresetPoolModel::cell(int slot) const {
    if (slot < 1) return std::nullopt;
    const PresetPoolView* v = desk_.findPoolView(pool_);
    PresetPoolView fallback(pool_, PoolLayout{});
    return (v ? *v : fallback)
        .cellForSlot(desk_.prog3.presets, slot, &desk_.presetMeta,
                     &desk_.presetRefs);
}
std::optional<int> PresetPoolModel::lastRecalled() const {
    const auto* v = desk_.findPoolView(pool_);
    return v ? v->lastRecalled() : std::nullopt;
}
PoolStats PresetPoolModel::stats() const {
    return poolStats(desk_.prog3.presets, pool_);
}

PresetPoolModel::Snapshot PresetPoolModel::snapshot() const {
    return {desk_.prog3.presets.pools(), desk_.presetMeta.entries(),
            desk_.presetRefs.list()};
}
void PresetPoolModel::restore(const Snapshot& snap) {
    desk_.prog3.presets.setPools(snap.pools);
    desk_.presetMeta.setEntries(snap.meta);
    desk_.presetRefs.setRefs(snap.refs);
}
bool PresetPoolModel::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(snapshot());
    restore(undo_.back());
    undo_.pop_back();
    return true;
}
bool PresetPoolModel::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(snapshot());
    restore(redo_.back());
    redo_.pop_back();
    return true;
}

BatchReport PresetPoolModel::store(int slot,
                                   const prog3::PresetStoreOptions& options) {
    return undoable([&] { return desk_.storePreset(pool_, slot, options); });
}
BatchReport PresetPoolModel::storeAtCursor(
    const prog3::PresetStoreOptions& options) {
    return store(cursorSlot(), options);
}
BatchReport PresetPoolModel::update(int slot) {
    return undoable([&] {
        return updatePresetFromDesk(desk_.prog3.presets, pool_, slot,
                                    desk_.prog3, desk_.prog3.groups);
    });
}
prog3::PresetRecallReport PresetPoolModel::recall(
    int slot, const prog3::PresetRecallOptions& options) {
    return desk_.recallPreset(pool_, slot, options);
}
BatchReport PresetPoolModel::remove(int slot, bool force) {
    return undoable([&] { return desk_.deletePreset(pool_, slot, force); });
}
BatchReport PresetPoolModel::rename(int slot, std::string name) {
    return undoable([&]() -> BatchReport {
        if (trim(name).empty()) return fail("name is empty");
        if (!desk_.prog3.presets.find(pool_, slot))
            return fail("preset not found");
        return desk_.prog3.presets.rename(pool_, slot, trim(name))
                   ? ok(1)
                   : fail("rename refused");
    });
}
BatchReport PresetPoolModel::setLocked(int slot, bool locked) {
    return undoable([&]() -> BatchReport {
        if (!desk_.prog3.presets.find(pool_, slot))
            return fail("preset not found");
        return desk_.prog3.presets.setLocked(pool_, slot, locked)
                   ? ok(1)
                   : fail("lock change refused");
    });
}
BatchReport PresetPoolModel::setPinned(int slot, bool pinned) {
    return undoable([&]() -> BatchReport {
        if (!desk_.prog3.presets.find(pool_, slot))
            return fail("preset not found");
        desk_.presetMeta.setPinned(pool_, slot, pinned);
        return ok(1);
    });
}
std::optional<int> PresetPoolModel::nextFreeSlot(int from) const {
    return desk_.prog3.presets.nextFreeSlot(pool_, std::max(1, from));
}
BatchReport PresetPoolModel::duplicate(int slot) {
    return undoable([&]() -> BatchReport {
        if (!desk_.prog3.presets.find(pool_, slot))
            return fail("preset not found");
        auto free = nextFreeSlot(1);
        if (!free) return fail("pool is full");
        BatchReport r = desk_.copyPreset(pool_, slot, pool_, *free);
        if (r.ok) r.message = "duplicated to slot " + std::to_string(*free);
        return r;
    });
}

std::vector<PresetSearchHit> PresetPoolModel::search(
    const std::string& needle, const PresetFilter& filter) const {
    const std::string n = lower(trim(needle));
    std::vector<PresetSearchHit> hits;
    for (const Preset& p : desk_.prog3.presets.list(pool_)) {
        const PresetMeta meta = desk_.presetMeta.get(pool_, p.id);
        const bool ref = desk_.presetRefs.isReferenced(pool_, p.id);
        if (!passesFilter(p, meta, ref, filter)) continue;
        int score = std::max(fieldScore(p.name, n), fieldScore(p.tag, n));
        if (score == 0 && (fieldScore(meta.notes, n) > 0 ||
                           fieldScore(std::to_string(p.id), n) == 100))
            score = 20;
        if (!n.empty() && score == 0) continue;
        if (meta.pinned) score += 5;
        hits.push_back({pool_, p.id, p.name, p.tag, p.scope, p.locked,
                        meta.pinned, ref, p.valueCount(),
                        p.fixtures().size(), score});
    }
    std::sort(hits.begin(), hits.end(), [](const auto& a, const auto& b) {
        if (a.score != b.score) return a.score > b.score;
        if (a.pinned != b.pinned) return a.pinned;
        return a.slot < b.slot;
    });
    return hits;
}
std::vector<PresetSearchHit> PresetPoolModel::searchAll(
    const std::string& needle, const PresetFilter& filter) const {
    std::vector<PresetSearchHit> all;
    std::set<std::string> seen;
    for (const std::string& name : pools()) {
        if (!seen.insert(lower(name)).second) continue;
        // search() reads pool_; temporarily view each pool in turn.
        PresetPoolModel& self = const_cast<PresetPoolModel&>(*this);
        const std::string saved = pool_;
        self.pool_ = name;
        auto hits = search(needle, filter);
        self.pool_ = saved;
        all.insert(all.end(), hits.begin(), hits.end());
    }
    std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) {
        if (a.score != b.score) return a.score > b.score;
        if (lower(a.pool) != lower(b.pool)) return lower(a.pool) < lower(b.pool);
        return a.slot < b.slot;
    });
    return all;
}
PresetSearchPage PresetPoolModel::searchPage(const std::string& needle,
                                             int page, int pageSize,
                                             bool allPools,
                                             const PresetFilter& filter) const {
    auto hits = allPools ? searchAll(needle, filter) : search(needle, filter);
    PresetSearchPage out;
    out.total = hits.size();
    pageSize = std::max(1, pageSize);
    out.pageCount = hits.empty()
                        ? 0
                        : static_cast<int>((hits.size() + pageSize - 1) / pageSize);
    out.page = out.pageCount ? std::clamp(page, 0, out.pageCount - 1) : 0;
    const std::size_t begin = static_cast<std::size_t>(out.page) * pageSize;
    const std::size_t end = std::min(hits.size(), begin + pageSize);
    out.hits.assign(hits.begin() + static_cast<long>(begin),
                    hits.begin() + static_cast<long>(end));
    return out;
}

PresetPoolModel::ApplyReport PresetPoolModel::applyToDmx(
    int slot, const core::PatchManager& patch, core::DmxEngine& engine,
    const prog3::PresetRecallOptions& options) {
    ApplyReport r;
    r.recall = recall(slot, options);
    if (r.recall.ok) r.render = renderDeskToEngine(desk_, patch, engine);
    else r.render.message = "recall failed: " + r.recall.message;
    return r;
}

// ai_hooks (preset pool)
std::string PresetPoolModel::aiRead() const {
    const PoolStats s = stats();
    std::string out = "pool=" + pool_ + " presets=" +
                      std::to_string(s.presets) + " page=" +
                      std::to_string(page() + 1) + "/" +
                      std::to_string(pageCount()) + " cursor=" +
                      std::to_string(cursorSlot());
    for (const auto& h : search(""))
        out += "\n" + std::to_string(h.slot) + " " + h.name +
               (h.locked ? " [locked]" : "") + (h.pinned ? " [pinned]" : "");
    return out;
}
AiPreview PresetPoolModel::aiPreview(const AiIntent& intent) const {
    AiPreview p;
    if (intent.confidence < 0.0 || intent.confidence > 1.0) {
        p.message = "confidence out of 0..1";
        return p;
    }
    const std::string pool = intent.pool.empty() ? pool_ : intent.pool;
    const Preset* preset = desk_.prog3.presets.find(pool, intent.slot);
    switch (intent.kind) {
    case AiIntent::Kind::SelectFixtures:
        p.message = "select fixtures is a fixture-sheet intent";
        return p;
    case AiIntent::Kind::Store:
        if (intent.slot < 1) { p.message = "invalid slot"; return p; }
        if (preset && preset->locked) {
            p.message = "slot is locked";
            p.warnings.push_back("locked preset would be overwritten");
            return p;
        }
        p.affectedValues =
            desk_.prog3.desk.activeProgrammer().activeValues().size();
        if (p.affectedValues == 0) {
            p.message = "programmer is empty, nothing to store";
            return p;
        }
        p.valid = true;
        p.message = "store programmer into " + pool + " " +
                    std::to_string(intent.slot);
        return p;
    case AiIntent::Kind::Recall:
    case AiIntent::Kind::Update:
    case AiIntent::Kind::Delete:
    case AiIntent::Kind::Rename:
        if (!preset) { p.message = "preset not found"; return p; }
        p.affectedValues = preset->valueCount();
        if (preset->locked && intent.kind != AiIntent::Kind::Recall) {
            p.message = "preset is locked";
            p.warnings.push_back("unlock before mutating");
            return p;
        }
        if (intent.kind == AiIntent::Kind::Delete &&
            desk_.presetRefs.isReferenced(pool, intent.slot)) {
            p.message = "preset is referenced";
            p.warnings.push_back("referenced presets refuse delete");
            return p;
        }
        if (intent.kind == AiIntent::Kind::Rename &&
            trim(intent.name).empty()) {
            p.message = "rename needs a name";
            return p;
        }
        p.valid = true;
        p.message = "would apply to " + pool + " " +
                    std::to_string(intent.slot) + " (" + preset->name + ")";
        return p;
    }
    return p;
}
BatchReport PresetPoolModel::aiApply(const AiIntent& intent) {
    const AiPreview preview = aiPreview(intent);
    BatchReport r;
    if (!preview.valid) {
        r = fail(preview.message);
    } else {
        const std::string saved = pool_;
        if (!intent.pool.empty()) setPool(intent.pool);
        switch (intent.kind) {
        case AiIntent::Kind::Store: {
            prog3::PresetStoreOptions o;
            o.name = intent.name;
            r = store(intent.slot, o);
            break;
        }
        case AiIntent::Kind::Recall: {
            auto rec = recall(intent.slot);
            r = rec.ok ? ok(rec.applied, rec.message) : fail(rec.message);
            break;
        }
        case AiIntent::Kind::Update: r = update(intent.slot); break;
        case AiIntent::Kind::Delete: r = remove(intent.slot); break;
        case AiIntent::Kind::Rename: r = rename(intent.slot, intent.name); break;
        case AiIntent::Kind::SelectFixtures: r = fail(preview.message); break;
        }
        setPool(saved);
    }
    aiLog_.push_back({"apply", intent.rationale.empty() ? preview.message
                                                        : intent.rationale,
                      intent.confidence, r.ok});
    return r;
}
void PresetPoolModel::aiTeach(const AiIntent& intent, bool accepted) {
    aiLog_.push_back({accepted ? "teach-accept" : "teach-reject",
                      intent.rationale, intent.confidence, false});
}

// --------------------------------------------------- fixture sheet model
std::string SheetCell::percentText() const {
    return std::to_string(static_cast<int>(std::lround(live * 100.0))) + "%";
}
const SheetCell* SheetRow::cell(const std::string& attr) const {
    const std::string want = normAttr(attr);
    for (const auto& c : cells)
        if (c.attribute == want) return &c;
    return nullptr;
}
double SheetRow::dimmer() const {
    const SheetCell* c = cell("dimmer");
    return c ? c->live : 0.0;
}

void FixtureSheetModel::rebuild() {
    std::vector<SheetRow> rows;
    for (const auto& inst : patch_.fixtures()) {
        SheetRow row;
        row.id = inst.id;
        row.name = inst.name;
        row.profileId = inst.profileId;
        row.modeName = inst.modeName;
        row.universe = inst.universe;
        row.address = inst.address;
        row.selected = isSelected(inst.id);
        const core::FixtureProfile* prof = patch_.profile(inst.profileId);
        row.profileName = prof ? prof->name : inst.profileId;
        const core::FixtureMode* mode =
            prof ? prof->findMode(inst.modeName) : nullptr;
        row.footprint = mode ? mode->footprint() : 0;
        if (mode)
            for (const auto& ch : mode->channels) {
                SheetCell c;
                c.attribute = normAttr(ch.attribute);
                c.bits = ch.bits;
                row.cells.push_back(c);
            }
        rows.push_back(std::move(row));
    }
    // Selection keeps only fixtures still patched.
    std::vector<FixtureId> kept;
    for (FixtureId id : selection_)
        if (patch_.fixture(id)) kept.push_back(id);
    selection_ = kept;
    rows_ = std::move(rows);
    hasRefreshed_ = false;
    changedCells_ = 0;
}
void FixtureSheetModel::refresh(const core::FrameSnapshot& snapshot) {
    if (rows_.empty() && patch_.fixtureCount() > 0) rebuild();
    const ResolvedMap resolved = desk_.resolve();
    changedCells_ = 0;
    frame_ = snapshot.frame;
    for (SheetRow& row : rows_) {
        row.selected = isSelected(row.id);
        row.parked = false;
        row.active = false;
        const core::FixtureInstance* inst = patch_.fixture(row.id);
        const core::FixtureProfile* prof =
            inst ? patch_.profile(inst->profileId) : nullptr;
        const core::FixtureMode* mode =
            prof ? prof->findMode(inst->modeName) : nullptr;
        int offset = 0;
        std::size_t cellIdx = 0;
        if (mode) {
            for (const auto& ch : mode->channels) {
                if (cellIdx >= row.cells.size()) break;
                SheetCell& c = row.cells[cellIdx++];
                std::uint8_t bytes[4] = {0, 0, 0, 0};
                const int width = ch.byteWidth();
                for (int i = 0; i < width && i < 4; ++i)
                    bytes[i] = snapshot.value(row.universe,
                                              row.address + offset + i);
                const std::uint32_t raw = core::DmxEngine::decode(bytes, ch.bits);
                const double live =
                    core::DmxEngine::decodeNormalized(bytes, ch.bits);
                c.changed = hasRefreshed_ && raw != c.liveRaw;
                if (c.changed) ++changedCells_;
                c.liveRaw = raw;
                c.live = live;
                c.bits = ch.bits;
                c.programmer.reset();
                c.source.clear();
                c.parked = desk_.prog3.desk.park.isParked(row.id, c.attribute);
                auto fit = resolved.find(row.id);
                if (fit != resolved.end()) {
                    auto ait = fit->second.find(c.attribute);
                    if (ait != fit->second.end()) {
                        c.programmer = ait->second.value;
                        c.source = ait->second.layerName.empty()
                                       ? prog2::valueLayerName(ait->second.source)
                                       : ait->second.layerName;
                    }
                }
                row.parked = row.parked || c.parked;
                row.active = row.active || live > 0.0;
                offset += width;
            }
        }
    }
    hasRefreshed_ = true;
}
void FixtureSheetModel::refreshFromEngine(core::DmxEngine& engine) {
    refresh(engine.snapshot());
}
SheetStats FixtureSheetModel::stats() const {
    SheetStats s;
    s.fixtures = rows_.size();
    s.selected = selection_.size();
    s.changedCells = changedCells_;
    s.frame = frame_;
    for (const auto& r : rows_) {
        if (r.active) ++s.active;
        if (r.parked) ++s.parked;
    }
    return s;
}
std::vector<std::string> FixtureSheetModel::columns() const {
    static const char* kOrder[] = {"dimmer", "pan", "tilt", "red", "green",
                                   "blue", "white", "amber", "zoom", "focus",
                                   "shutter", "strobe", "gobo", "prism", "iris"};
    std::set<std::string> present;
    for (const auto& r : rows_)
        for (const auto& c : r.cells) present.insert(c.attribute);
    std::vector<std::string> out;
    for (const char* a : kOrder)
        if (present.erase(a)) out.push_back(a);
    out.insert(out.end(), present.begin(), present.end());
    return out;
}
std::vector<SheetRow> FixtureSheetModel::rows(const SheetFilter& filter,
                                              SheetSort sort) const {
    const std::string n = lower(trim(filter.needle));
    std::vector<SheetRow> out;
    for (SheetRow r : rows_) {
        r.selected = isSelected(r.id);
        if (filter.selectedOnly && !r.selected) continue;
        if (filter.parkedOnly && !r.parked) continue;
        if (filter.activeOnly && !r.active) continue;
        if (filter.universe && r.universe != *filter.universe) continue;
        if (!n.empty()) {
            std::string hay = lower(std::to_string(r.id) + " " + r.name + " " +
                                    r.profileId + " " + r.profileName + " " +
                                    r.modeName + " " +
                                    std::to_string(r.universe) + "." +
                                    std::to_string(r.address));
            for (const auto& c : r.cells) hay += " " + c.attribute;
            if (hay.find(n) == std::string::npos) continue;
        }
        out.push_back(std::move(r));
    }
    switch (sort) {
    case SheetSort::Id:
        std::sort(out.begin(), out.end(),
                  [](const auto& a, const auto& b) { return a.id < b.id; });
        break;
    case SheetSort::Name:
        std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
            return lower(a.name) != lower(b.name) ? lower(a.name) < lower(b.name)
                                                  : a.id < b.id;
        });
        break;
    case SheetSort::Patch:
        std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
            if (a.universe != b.universe) return a.universe < b.universe;
            if (a.address != b.address) return a.address < b.address;
            return a.id < b.id;
        });
        break;
    case SheetSort::DimmerDesc:
        std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
            return a.dimmer() != b.dimmer() ? a.dimmer() > b.dimmer()
                                            : a.id < b.id;
        });
        break;
    }
    return out;
}
SheetPage FixtureSheetModel::page(const SheetFilter& filter, SheetSort sort,
                                  int page, int pageSize) const {
    auto all = rows(filter, sort);
    SheetPage out;
    out.total = all.size();
    pageSize = std::max(1, pageSize);
    out.pageCount = all.empty()
                        ? 0
                        : static_cast<int>((all.size() + pageSize - 1) / pageSize);
    out.page = out.pageCount ? std::clamp(page, 0, out.pageCount - 1) : 0;
    const std::size_t begin = static_cast<std::size_t>(out.page) * pageSize;
    const std::size_t end = std::min(all.size(), begin + pageSize);
    out.rows.assign(all.begin() + static_cast<long>(begin),
                    all.begin() + static_cast<long>(end));
    return out;
}
const SheetRow* FixtureSheetModel::row(FixtureId id) const {
    for (const auto& r : rows_)
        if (r.id == id) return &r;
    return nullptr;
}

void FixtureSheetModel::syncFromDesk() {
    selection_ = desk_.prog3.desk.activeProgrammer().selection().ids();
    for (auto& r : rows_) r.selected = isSelected(r.id);
}
void FixtureSheetModel::pushSelection() {
    for (auto& r : rows_) r.selected = isSelected(r.id);
    if (syncToDesk) applyToDesk();
}
void FixtureSheetModel::applyToDesk(RecallMode mode) {
    desk_.prog3.desk.activeProgrammer().select(selection_, mode);
    desk_.captureGridSelection();
}
std::vector<FixtureId> FixtureSheetModel::selection() const {
    return selection_;
}
bool FixtureSheetModel::isSelected(FixtureId id) const {
    return std::find(selection_.begin(), selection_.end(), id) !=
           selection_.end();
}
bool FixtureSheetModel::tapRow(FixtureId id, bool additive) {
    if (!patch_.fixture(id)) return false;
    if (!additive) selection_ = {id};
    else if (isSelected(id))
        selection_.erase(std::remove(selection_.begin(), selection_.end(), id),
                         selection_.end());
    else selection_.push_back(id);
    pushSelection();
    return true;
}
bool FixtureSheetModel::selectRange(FixtureId anchor, FixtureId id,
                                    const SheetFilter& filter,
                                    SheetSort sort) {
    auto ordered = rows(filter, sort);
    int a = -1, b = -1;
    for (int i = 0; i < static_cast<int>(ordered.size()); ++i) {
        if (ordered[i].id == anchor) a = i;
        if (ordered[i].id == id) b = i;
    }
    if (a < 0 || b < 0) return false;
    if (a > b) std::swap(a, b);
    selection_.clear();
    for (int i = a; i <= b; ++i) selection_.push_back(ordered[i].id);
    pushSelection();
    return true;
}
void FixtureSheetModel::selectAllFiltered(const SheetFilter& filter,
                                          SheetSort sort) {
    selection_.clear();
    for (const auto& r : rows(filter, sort)) selection_.push_back(r.id);
    pushSelection();
}
void FixtureSheetModel::clearSelection() {
    selection_.clear();
    pushSelection();
}

// ai_hooks (fixture sheet)
std::string FixtureSheetModel::aiRead() const {
    const SheetStats s = stats();
    std::string out = "fixtures=" + std::to_string(s.fixtures) +
                      " selected=" + std::to_string(s.selected) +
                      " active=" + std::to_string(s.active) +
                      " frame=" + std::to_string(s.frame);
    for (const auto& r : rows_)
        out += "\n" + std::to_string(r.id) + " " + r.name + " dimmer=" +
               (r.cell("dimmer") ? r.cell("dimmer")->percentText()
                                 : std::string("-")) +
               (isSelected(r.id) ? " [selected]" : "");
    return out;
}
AiPreview FixtureSheetModel::aiPreview(const AiIntent& intent) const {
    AiPreview p;
    if (intent.kind != AiIntent::Kind::SelectFixtures) {
        p.message = "only SelectFixtures intents apply to the sheet";
        return p;
    }
    if (intent.confidence < 0.0 || intent.confidence > 1.0) {
        p.message = "confidence out of 0..1";
        return p;
    }
    SheetFilter f;
    f.needle = intent.needle;
    p.affectedValues = rows(f).size();
    if (p.affectedValues == 0) {
        p.message = "no fixture matches '" + intent.needle + "'";
        p.warnings.push_back("empty selection refused");
        return p;
    }
    p.valid = true;
    p.message = "select " + std::to_string(p.affectedValues) +
                " fixture(s) matching '" + intent.needle + "'";
    return p;
}
BatchReport FixtureSheetModel::aiApply(const AiIntent& intent) {
    const AiPreview preview = aiPreview(intent);
    BatchReport r;
    if (!preview.valid) r = fail(preview.message);
    else {
        SheetFilter f;
        f.needle = intent.needle;
        selectAllFiltered(f);
        r = ok(selection_.size(), preview.message);
    }
    aiLog_.push_back({"apply", intent.rationale.empty() ? preview.message
                                                        : intent.rationale,
                      intent.confidence, r.ok});
    return r;
}
void FixtureSheetModel::aiTeach(const AiIntent& intent, bool accepted) {
    aiLog_.push_back({accepted ? "teach-accept" : "teach-reject",
                      intent.rationale, intent.confidence, false});
}

} // namespace lumen::prog4

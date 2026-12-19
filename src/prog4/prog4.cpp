// LUMEN prog4 — see include/lumen/prog4/prog4.hpp. Demo/virtual only.
#include "lumen/prog4/prog4.hpp"

#include <iterator>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <numeric>
#include <random>
#include <utility>

namespace lumen::prog4 {
namespace {

std::string trim(const std::string& s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}
std::string lowerTrim(const std::string& s) {
    std::string out = trim(s);
    for (char& c : out)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
bool containsCi(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) return true;
    return lowerTrim(haystack).find(lowerTrim(needle)) != std::string::npos;
}
std::vector<FixtureId> dedupeValid(const std::vector<FixtureId>& in) {
    std::vector<FixtureId> out;
    std::set<FixtureId> seen;
    for (FixtureId id : in)
        if (prog2::validFixture(id) && seen.insert(id).second) out.push_back(id);
    return out;
}
BatchReport fail(std::string message) {
    BatchReport r;
    r.message = std::move(message);
    return r;
}
BatchReport okReport(std::size_t affected, std::size_t skipped = 0,
                     std::string message = "") {
    BatchReport r;
    r.ok = true;
    r.affected = affected;
    r.skipped = skipped;
    r.message = std::move(message);
    return r;
}
using PoolMap = std::map<std::string, std::map<int, Preset>>;
// Mutable copy of one pool's slot map (empty when the pool is unknown).
std::map<int, Preset> poolCopy(const prog3::PresetPools& pools,
                               const std::string& pool) {
    auto it = pools.pools().find(lowerTrim(pool));
    return it == pools.pools().end() ? std::map<int, Preset>{} : it->second;
}
void commitPool(prog3::PresetPools& pools, const std::string& pool,
                std::map<int, Preset> slots) {
    PoolMap all = pools.pools();
    if (slots.empty())
        all.erase(lowerTrim(pool));
    else
        all[lowerTrim(pool)] = std::move(slots);
    pools.setPools(std::move(all));
}

} // namespace

// ============================================================ preset pools
int PoolLayout::slotsPerPage() const {
    PoolLayout s = sanitised();
    return s.columns * s.rowsPerPage;
}
PoolLayout PoolLayout::sanitised() const {
    PoolLayout s = *this;
    s.columns = std::max(1, s.columns);
    s.rowsPerPage = std::max(1, s.rowsPerPage);
    return s;
}
std::optional<PoolPosition> poolPosition(const PoolLayout& layout, int slot) {
    if (slot < 1) return std::nullopt;
    PoolLayout l = layout.sanitised();
    int idx = slot - 1;
    PoolPosition p;
    p.slot = slot;
    p.page = idx / l.slotsPerPage();
    int inPage = idx % l.slotsPerPage();
    p.row = inPage / l.columns;
    p.col = inPage % l.columns;
    return p;
}
std::optional<int> slotAtPosition(const PoolLayout& layout, int page,
                                  int row, int col) {
    PoolLayout l = layout.sanitised();
    if (page < 0 || row < 0 || row >= l.rowsPerPage || col < 0 ||
        col >= l.columns)
        return std::nullopt;
    return page * l.slotsPerPage() + row * l.columns + col + 1;
}

// ---------------------------------------------------------- pool view
int PresetPoolView::pageCount(const prog3::PresetPools& pools) const {
    auto list = pools.list(pool);
    if (list.empty()) return 1;
    int last = list.back().id;
    auto pos = poolPosition(layout, last);
    return pos ? pos->page + 1 : 1;
}
PresetCell PresetPoolView::cellForSlot(const prog3::PresetPools& pools, int slot,
                                       const PresetMetaStore* meta,
                                       const PresetReferences* refs) const {
    PresetCell cell;
    cell.slot = slot;
    if (auto pos = poolPosition(layout, slot)) {
        cell.page = pos->page;
        cell.row = pos->row;
        cell.col = pos->col;
    }
    cell.isCursor = slot == cursor_;
    cell.isLastRecalled = last_.has_value() && *last_ == slot;
    if (const Preset* p = pools.find(pool, slot)) {
        cell.occupied = true;
        cell.locked = p->locked;
        cell.scope = p->scope;
        cell.name = p->name;
        cell.tag = p->tag;
        cell.valueCount = p->valueCount();
        cell.fixtureCount = p->fixtures().size();
    }
    if (meta) {
        if (const PresetMeta* m = meta->find(pool, slot)) {
            cell.pinned = m->pinned;
            cell.color = m->color;
        }
    }
    if (refs) {
        cell.referenceCount = static_cast<int>(refs->countFor(pool, slot));
        cell.referenced = cell.referenceCount > 0;
    }
    return cell;
}
std::vector<PresetCell> PresetPoolView::cells(
    const prog3::PresetPools& pools, const PresetMetaStore* meta,
    const PresetReferences* refs) const {
    std::vector<PresetCell> out;
    PoolLayout l = layout.sanitised();
    for (int row = 0; row < l.rowsPerPage; ++row)
        for (int col = 0; col < l.columns; ++col) {
            auto slot = slotAtPosition(l, page_, row, col);
            if (slot) out.push_back(cellForSlot(pools, *slot, meta, refs));
        }
    return out;
}
bool PresetPoolView::goToSlot(int slot) {
    auto pos = poolPosition(layout, slot);
    if (!pos) return false;
    cursor_ = slot;
    page_ = pos->page;
    return true;
}
bool PresetPoolView::goToPage(const prog3::PresetPools& pools, int page) {
    if (page < 0 || page >= pageCount(pools)) return false;
    page_ = page;
    // Keep the cursor on the visible page.
    auto pos = poolPosition(layout, cursor_);
    if (!pos || pos->page != page_)
        if (auto slot = slotAtPosition(layout, page_, 0, 0)) cursor_ = *slot;
    return true;
}
bool PresetPoolView::nextPage(const prog3::PresetPools& pools, bool wrap) {
    int count = pageCount(pools);
    int next = page_ + 1;
    if (next >= count) {
        if (!wrap) return false;
        next = 0;
    }
    return goToPage(pools, next);
}
bool PresetPoolView::previousPage(const prog3::PresetPools& pools, bool wrap) {
    int count = pageCount(pools);
    int prev = page_ - 1;
    if (prev < 0) {
        if (!wrap) return false;
        prev = count - 1;
    }
    return goToPage(pools, prev);
}
int PresetPoolView::moveCursor(int dRow, int dCol) {
    PoolLayout l = layout.sanitised();
    auto pos = poolPosition(l, cursor_);
    if (!pos) pos = PoolPosition{1, 0, 0, 0};
    int row = pos->row + dRow;
    int col = pos->col + dCol;
    int page = pos->page;
    if (l.wrapCursor) {
        // Column wrap stays in the row; row wrap crosses pages.
        col = ((col % l.columns) + l.columns) % l.columns;
        int totalRows = row + page * l.rowsPerPage;
        if (totalRows < 0) totalRows = 0;
        page = totalRows / l.rowsPerPage;
        row = totalRows % l.rowsPerPage;
    } else {
        col = std::min(l.columns - 1, std::max(0, col));
        int totalRows = std::max(0, row + page * l.rowsPerPage);
        page = totalRows / l.rowsPerPage;
        row = totalRows % l.rowsPerPage;
    }
    if (auto slot = slotAtPosition(l, page, row, col)) {
        cursor_ = *slot;
        page_ = page;
    }
    return cursor_;
}
std::optional<int> PresetPoolView::nextOccupied(
    const prog3::PresetPools& pools, bool forward) {
    auto list = pools.list(pool);
    if (list.empty()) return std::nullopt;
    std::optional<int> best;
    for (const Preset& p : list) {
        if (forward && p.id > cursor_ && (!best || p.id < *best)) best = p.id;
        if (!forward && p.id < cursor_ && (!best || p.id > *best)) best = p.id;
    }
    if (!best) best = forward ? list.front().id : list.back().id;  // wrap
    goToSlot(*best);
    return best;
}
std::optional<int> PresetPoolView::nextEmpty(const prog3::PresetPools& pools,
                                             bool forward) {
    auto next = pools.nextFreeSlot(pool, forward ? cursor_ + 1 : 1);
    if (!forward) {
        // Largest empty slot below the cursor, wrapping to the top gap.
        std::set<int> taken;
        for (const Preset& p : pools.list(pool)) taken.insert(p.id);
        std::optional<int> best;
        for (int s = cursor_ - 1; s >= 1; --s)
            if (!taken.count(s)) { best = s; break; }
        if (!best) {
            int top = taken.empty() ? 1 : *taken.rbegin() + 1;
            if (top != cursor_) best = top;
        }
        next = best;
    } else if (!next) {
        next = pools.nextFreeSlot(pool, 1);  // wrap to first gap
    }
    if (next) goToSlot(*next);
    return next;
}

// ------------------------------------------------------- preset metadata
namespace {
std::pair<std::string, int> metaKey(const std::string& pool, int slot) {
    return {lowerTrim(pool), slot};
}
} // namespace
const PresetMeta* PresetMetaStore::find(const std::string& pool, int slot) const {
    auto it = meta_.find(metaKey(pool, slot));
    return it == meta_.end() ? nullptr : &it->second;
}
PresetMeta PresetMetaStore::get(const std::string& pool, int slot) const {
    const PresetMeta* m = find(pool, slot);
    return m ? *m : PresetMeta{};
}
void PresetMetaStore::set(const std::string& pool, int slot, PresetMeta meta) {
    if (slot > 0 && !trim(pool).empty()) meta_[metaKey(pool, slot)] = std::move(meta);
}
void PresetMetaStore::setColor(const std::string& pool, int slot, std::string color) {
    PresetMeta m = get(pool, slot);
    m.color = std::move(color);
    set(pool, slot, std::move(m));
}
void PresetMetaStore::setPinned(const std::string& pool, int slot, bool pinned) {
    PresetMeta m = get(pool, slot);
    m.pinned = pinned;
    set(pool, slot, std::move(m));
}
void PresetMetaStore::setNotes(const std::string& pool, int slot, std::string notes) {
    PresetMeta m = get(pool, slot);
    m.notes = std::move(notes);
    set(pool, slot, std::move(m));
}
void PresetMetaStore::recordUse(const std::string& pool, int slot,
                                std::uint64_t tick) {
    PresetMeta m = get(pool, slot);
    ++m.useCount;
    m.lastUsedTick = tick;
    set(pool, slot, std::move(m));
}
bool PresetMetaStore::erase(const std::string& pool, int slot) {
    return meta_.erase(metaKey(pool, slot)) > 0;
}
void PresetMetaStore::clearPool(const std::string& pool) {
    std::string key = lowerTrim(pool);
    for (auto it = meta_.begin(); it != meta_.end();)
        it = it->first.first == key ? meta_.erase(it) : std::next(it);
}
std::vector<int> PresetMetaStore::mru(const std::string& pool,
                                      std::size_t limit) const {
    std::string key = lowerTrim(pool);
    std::vector<std::pair<std::uint64_t, int>> used;
    for (const auto& [k, m] : meta_)
        if (k.first == key && m.useCount > 0)
            used.push_back({m.lastUsedTick, k.second});
    std::sort(used.begin(), used.end(),
              [](const auto& a, const auto& b) { return a > b; });
    std::vector<int> out;
    for (const auto& [tick, slot] : used) {
        (void)tick;
        out.push_back(slot);
        if (limit && out.size() >= limit) break;
    }
    return out;
}
std::vector<int> PresetMetaStore::pinned(const std::string& pool) const {
    std::string key = lowerTrim(pool);
    std::vector<int> out;
    for (const auto& [k, m] : meta_)
        if (k.first == key && m.pinned) out.push_back(k.second);
    return out;  // map order = slot order
}
void PresetMetaStore::onMoved(const std::string& fromPool, int fromSlot,
                              const std::string& toPool, int toSlot) {
    auto it = meta_.find(metaKey(fromPool, fromSlot));
    if (it == meta_.end()) { erase(toPool, toSlot); return; }
    PresetMeta m = it->second;
    meta_.erase(it);
    set(toPool, toSlot, std::move(m));
}
void PresetMetaStore::onCopied(const std::string& fromPool, int fromSlot,
                               const std::string& toPool, int toSlot) {
    if (const PresetMeta* m = find(fromPool, fromSlot)) {
        PresetMeta copy = *m;
        copy.useCount = 0;          // usage history belongs to the source
        copy.lastUsedTick = 0;
        set(toPool, toSlot, std::move(copy));
    } else {
        erase(toPool, toSlot);
    }
}
void PresetMetaStore::applyRemap(const std::string& pool,
                                 const std::map<int, int>& remap) {
    std::string key = lowerTrim(pool);
    std::map<std::pair<std::string, int>, PresetMeta> next;
    for (const auto& [k, m] : meta_) {
        if (k.first != key) { next[k] = m; continue; }
        auto it = remap.find(k.second);
        if (it != remap.end()) next[{key, it->second}] = m;
        // Unmapped entries of this pool pointed at deleted presets: drop.
    }
    meta_ = std::move(next);
}
std::size_t PresetMetaStore::prune(const prog3::PresetPools& pools) {
    std::size_t removed = 0;
    for (auto it = meta_.begin(); it != meta_.end();) {
        if (!pools.find(it->first.first, it->first.second)) {
            it = meta_.erase(it);
            ++removed;
        } else {
            ++it;
        }
    }
    return removed;
}

// ------------------------------------------------------ preset references
bool PresetReferences::add(PresetRef ref) {
    if (ref.slot <= 0 || trim(ref.pool).empty() || trim(ref.ownerId).empty())
        return false;
    for (const PresetRef& r : refs_)
        if (r.ownerKind == ref.ownerKind && r.ownerId == ref.ownerId &&
            lowerTrim(r.pool) == lowerTrim(ref.pool) && r.slot == ref.slot)
            return false;
    refs_.push_back(std::move(ref));
    return true;
}
bool PresetReferences::remove(const std::string& ownerKind,
                              const std::string& ownerId,
                              const std::string& pool, int slot) {
    for (auto it = refs_.begin(); it != refs_.end(); ++it)
        if (it->ownerKind == ownerKind && it->ownerId == ownerId &&
            lowerTrim(it->pool) == lowerTrim(pool) && it->slot == slot) {
            refs_.erase(it);
            return true;
        }
    return false;
}
std::size_t PresetReferences::removeOwner(const std::string& ownerKind,
                                          const std::string& ownerId) {
    std::size_t before = refs_.size();
    std::erase_if(refs_, [&](const PresetRef& r) {
        return r.ownerKind == ownerKind && r.ownerId == ownerId;
    });
    return before - refs_.size();
}
std::size_t PresetReferences::removeForPreset(const std::string& pool, int slot) {
    std::size_t before = refs_.size();
    std::erase_if(refs_, [&](const PresetRef& r) {
        return lowerTrim(r.pool) == lowerTrim(pool) && r.slot == slot;
    });
    return before - refs_.size();
}
std::vector<PresetRef> PresetReferences::forPreset(const std::string& pool,
                                                   int slot) const {
    std::vector<PresetRef> out;
    for (const PresetRef& r : refs_)
        if (lowerTrim(r.pool) == lowerTrim(pool) && r.slot == slot)
            out.push_back(r);
    return out;
}
std::vector<PresetRef> PresetReferences::forOwner(
    const std::string& ownerKind, const std::string& ownerId) const {
    std::vector<PresetRef> out;
    for (const PresetRef& r : refs_)
        if (r.ownerKind == ownerKind && r.ownerId == ownerId) out.push_back(r);
    return out;
}
std::size_t PresetReferences::countFor(const std::string& pool, int slot) const {
    return forPreset(pool, slot).size();
}
std::vector<PresetRef> PresetReferences::dangling(
    const prog3::PresetPools& pools) const {
    std::vector<PresetRef> out;
    for (const PresetRef& r : refs_)
        if (!pools.find(r.pool, r.slot)) out.push_back(r);
    return out;
}
void PresetReferences::onMoved(const std::string& fromPool, int fromSlot,
                               const std::string& toPool, int toSlot) {
    for (PresetRef& r : refs_)
        if (lowerTrim(r.pool) == lowerTrim(fromPool) && r.slot == fromSlot) {
            r.pool = toPool;
            r.slot = toSlot;
        }
}
void PresetReferences::applyRemap(const std::string& pool,
                                  const std::map<int, int>& remap) {
    for (PresetRef& r : refs_)
        if (lowerTrim(r.pool) == lowerTrim(pool)) {
            auto it = remap.find(r.slot);
            if (it != remap.end()) r.slot = it->second;
        }
}

// ------------------------------------------------- preset query / inspect
std::vector<Preset> filterPresets(const prog3::PresetPools& pools,
                                  const std::string& pool,
                                  const PresetFilter& filter,
                                  const PresetMetaStore* meta,
                                  const PresetReferences* refs) {
    std::vector<Preset> pinned, rest;
    for (const Preset& p : pools.list(pool)) {
        const PresetMeta* m = meta ? meta->find(pool, p.id) : nullptr;
        if (!filter.needle.empty() && !containsCi(p.name, filter.needle) &&
            !containsCi(p.tag, filter.needle) &&
            !(m && containsCi(m->notes, filter.needle)))
            continue;
        if (!filter.tag.empty() && lowerTrim(p.tag) != lowerTrim(filter.tag))
            continue;
        if (filter.scope && p.scope != *filter.scope) continue;
        if (filter.locked && p.locked != *filter.locked) continue;
        if (filter.pinnedOnly && !(m && m->pinned)) continue;
        if (filter.referencedOnly &&
            !(refs && refs->isReferenced(pool, p.id)))
            continue;
        if (p.valueCount() < filter.minValues) continue;
        (m && m->pinned ? pinned : rest).push_back(p);
    }
    pinned.insert(pinned.end(), rest.begin(), rest.end());
    return pinned;
}

PresetStats presetStats(const Preset& preset) {
    PresetStats s;
    s.values = preset.valueCount();
    s.fixtures = preset.fixtures().size();
    std::set<std::string> attrs;
    double sum = 0.0;
    bool first = true;
    std::optional<std::map<std::string, double>> reference;
    for (const auto& [fid, values] : preset.values) {
        (void)fid;
        if (!reference) reference = values;
        else if (*reference != values) s.uniform = false;
        for (const auto& [attr, v] : values) {
            attrs.insert(attr);
            sum += v;
            if (first) { s.minValue = s.maxValue = v; first = false; }
            s.minValue = std::min(s.minValue, v);
            s.maxValue = std::max(s.maxValue, v);
        }
    }
    s.attributes = attrs.size();
    s.attributeNames.assign(attrs.begin(), attrs.end());
    s.meanValue = s.values ? sum / static_cast<double>(s.values) : 0.0;
    if (preset.values.size() <= 1) s.uniform = true;
    return s;
}
PoolStats poolStats(const prog3::PresetPools& pools, const std::string& pool) {
    PoolStats s;
    auto list = pools.list(pool);
    s.presets = list.size();
    for (const Preset& p : list) {
        if (p.locked) ++s.locked;
        if (p.scope == PresetScope::Global) ++s.global; else ++s.selective;
        s.values += p.valueCount();
    }
    if (!list.empty()) {
        s.firstSlot = list.front().id;
        s.lastSlot = list.back().id;
        s.gaps = static_cast<std::size_t>(*s.lastSlot - *s.firstSlot + 1) -
                 s.presets;
    }
    return s;
}

std::size_t PresetDiff::onlyA() const {
    return static_cast<std::size_t>(std::count_if(
        entries.begin(), entries.end(),
        [](const PresetDiffEntry& e) { return e.kind == PresetDiffEntry::Kind::OnlyA; }));
}
std::size_t PresetDiff::onlyB() const {
    return static_cast<std::size_t>(std::count_if(
        entries.begin(), entries.end(),
        [](const PresetDiffEntry& e) { return e.kind == PresetDiffEntry::Kind::OnlyB; }));
}
std::size_t PresetDiff::changed() const {
    return static_cast<std::size_t>(std::count_if(
        entries.begin(), entries.end(),
        [](const PresetDiffEntry& e) { return e.kind == PresetDiffEntry::Kind::Changed; }));
}
PresetDiff diffPresets(const Preset& a, const Preset& b) {
    PresetDiff diff;
    std::set<FixtureId> fixtures;
    for (const auto& [fid, v] : a.values) { (void)v; fixtures.insert(fid); }
    for (const auto& [fid, v] : b.values) { (void)v; fixtures.insert(fid); }
    for (FixtureId fid : fixtures) {
        std::set<std::string> attrs;
        auto collect = [&](const ValueMap& m) {
            auto it = m.find(fid);
            if (it != m.end())
                for (const auto& [attr, v] : it->second) { (void)v; attrs.insert(attr); }
        };
        collect(a.values);
        collect(b.values);
        auto lookup = [&](const ValueMap& m, const std::string& attr)
            -> std::optional<double> {
            auto fi = m.find(fid);
            if (fi == m.end()) return std::nullopt;
            auto ai = fi->second.find(attr);
            return ai == fi->second.end() ? std::nullopt
                                          : std::optional<double>(ai->second);
        };
        for (const std::string& attr : attrs) {
            auto va = lookup(a.values, attr);
            auto vb = lookup(b.values, attr);
            if (va && vb && std::abs(*va - *vb) <= 1e-9) continue;
            PresetDiffEntry e;
            e.fixture = fid;
            e.attribute = attr;
            e.a = va;
            e.b = vb;
            e.kind = !va ? PresetDiffEntry::Kind::OnlyB
                         : !vb ? PresetDiffEntry::Kind::OnlyA
                               : PresetDiffEntry::Kind::Changed;
            diff.entries.push_back(std::move(e));
        }
    }
    return diff;
}

std::vector<std::string> validatePreset(
    const Preset& preset, const std::string& pool,
    const prog3::AttributeGroupRegistry& reg) {
    std::vector<std::string> problems;
    std::string where = pool + " " + std::to_string(preset.id) + ": ";
    if (preset.id <= 0) problems.push_back(where + "invalid slot");
    if (preset.values.empty() || preset.valueCount() == 0)
        problems.push_back(where + "no values");
    bool allPool = lowerTrim(pool) == "all";
    std::set<std::string> allowed;
    if (!allPool) {
        if (!reg.find(pool))
            problems.push_back(where + "unknown attribute group '" + pool + "'");
        else
            allowed = reg.attributesOf(pool);
    }
    for (const auto& [fid, values] : preset.values) {
        if (preset.scope == PresetScope::Selective && fid <= 0)
            problems.push_back(where + "selective preset has invalid fixture " +
                               std::to_string(fid));
        if (preset.scope == PresetScope::Global && fid != 0)
            problems.push_back(where + "global preset has fixture key " +
                               std::to_string(fid));
        for (const auto& [attr, v] : values) {
            if (!allPool && !allowed.empty() && !allowed.count(attr))
                problems.push_back(where + "attribute '" + attr +
                                   "' is not in group '" + pool + "'");
            if (!std::isfinite(v) || v < 0.0 || v > 1.0)
                problems.push_back(where + "value out of range for '" + attr + "'");
        }
    }
    if (preset.scope == PresetScope::Global && !preset.values.count(0))
        problems.push_back(where + "global preset missing its value set");
    if (!std::isfinite(preset.fade) || preset.fade < 0 || preset.fade > 3600)
        problems.push_back(where + "fade out of range");
    if (!std::isfinite(preset.delay) || preset.delay < 0 || preset.delay > 3600)
        problems.push_back(where + "delay out of range");
    return problems;
}
std::vector<std::string> validatePool(const prog3::PresetPools& pools,
                                      const std::string& pool,
                                      const prog3::AttributeGroupRegistry& reg) {
    std::vector<std::string> problems;
    for (const Preset& p : pools.list(pool)) {
        auto sub = validatePreset(p, pool, reg);
        problems.insert(problems.end(), sub.begin(), sub.end());
    }
    return problems;
}

// ------------------------------------------------- preset transformations
std::optional<Preset> makeGlobalPreset(const Preset& preset, bool average) {
    if (preset.scope == PresetScope::Global || preset.values.empty())
        return std::nullopt;
    Preset out = preset;
    out.scope = PresetScope::Global;
    std::map<std::string, double> collapsed;
    if (average) {
        std::map<std::string, std::pair<double, std::size_t>> acc;
        for (const auto& [fid, values] : preset.values) {
            (void)fid;
            for (const auto& [attr, v] : values) {
                acc[attr].first += v;
                ++acc[attr].second;
            }
        }
        for (const auto& [attr, sumCount] : acc)
            collapsed[attr] = prog2::clamp01(
                sumCount.first / static_cast<double>(sumCount.second));
    } else {
        collapsed = preset.values.begin()->second;
    }
    if (collapsed.empty()) return std::nullopt;
    out.values = {{0, std::move(collapsed)}};
    return out;
}
std::optional<Preset> makeSelectivePreset(
    const Preset& preset, const std::vector<FixtureId>& fixtures) {
    if (preset.scope == PresetScope::Selective) return std::nullopt;
    auto it = preset.values.find(0);
    if (it == preset.values.end() || it->second.empty()) return std::nullopt;
    std::vector<FixtureId> ids = dedupeValid(fixtures);
    if (ids.empty()) return std::nullopt;
    Preset out = preset;
    out.scope = PresetScope::Selective;
    out.values.clear();
    for (FixtureId id : ids) out.values[id] = it->second;
    return out;
}
std::optional<Preset> blendPresets(const Preset& a, const Preset& b, double t,
                                   int newId, std::string newName) {
    if (newId <= 0 || a.values.empty() || b.values.empty()) return std::nullopt;
    double k = std::isfinite(t) ? std::min(1.0, std::max(0.0, t)) : 0.0;
    // Normalise both sides to selective maps over a common fixture set,
    // or keep both global.
    ValueMap av = a.values, bv = b.values;
    PresetScope scope = a.scope;
    if (a.scope != b.scope) {
        const Preset& selective = a.scope == PresetScope::Selective ? a : b;
        std::vector<FixtureId> fixtures = selective.fixtures();
        auto expandedA = a.scope == PresetScope::Global
                             ? makeSelectivePreset(a, fixtures)
                             : std::optional<Preset>(a);
        auto expandedB = b.scope == PresetScope::Global
                             ? makeSelectivePreset(b, fixtures)
                             : std::optional<Preset>(b);
        if (!expandedA || !expandedB) return std::nullopt;
        av = expandedA->values;
        bv = expandedB->values;
        scope = PresetScope::Selective;
    }
    Preset out = a;
    out.id = newId;
    out.scope = scope;
    out.locked = false;
    if (!trim(newName).empty()) out.name = trim(newName);
    out.values = prog3::blendValues(av, bv, k);
    // blendValues keeps a-only keys at a's value; keys only in b fade in
    // from b (prog3 semantics) — prune empties either way.
    for (auto it = out.values.begin(); it != out.values.end();)
        it = it->second.empty() ? out.values.erase(it) : std::next(it);
    if (out.values.empty()) return std::nullopt;
    out.fade = prog2::clampTime(a.fade + (b.fade - a.fade) * k);
    out.delay = prog2::clampTime(a.delay + (b.delay - a.delay) * k);
    return out;
}
BatchReport storeTransformed(prog3::PresetPools& pools, const std::string& pool,
                             const Preset& preset,
                             const prog3::AttributeGroupRegistry& reg,
                             bool overwrite) {
    const Preset* existing = pools.find(pool, preset.id);
    if (existing && !overwrite) return fail("slot occupied");
    if (existing && existing->locked) return fail("preset is locked");
    auto report = pools.storeValues(pool, preset, reg, StoreMode::Overwrite);
    if (!report.ok) return fail(report.message);
    if (preset.locked) pools.setLocked(pool, preset.id, true);
    return okReport(1);
}
BatchReport updatePresetFromDesk(prog3::PresetPools& pools,
                                 const std::string& pool, int slot,
                                 const prog3::Prog3Desk& desk,
                                 const prog3::AttributeGroupRegistry& reg) {
    const Preset* existing = pools.find(pool, slot);
    if (!existing) return fail("preset not found");
    if (existing->locked) return fail("preset is locked");
    prog3::PresetStoreOptions options;
    options.mode = StoreMode::Overwrite;
    options.scope = existing->scope;
    options.name = existing->name;
    options.tag = existing->tag;
    auto report = pools.store(pool, slot, desk.desk, reg, options);
    if (!report.ok) return fail(report.message);
    return okReport(1);
}

// ------------------------------------------------------ preset batch ops
BatchReport deletePresetGuarded(prog3::PresetPools& pools,
                                const std::string& pool, int slot,
                                PresetReferences* refs,
                                PresetMetaStore* meta, bool force) {
    const Preset* existing = pools.find(pool, slot);
    if (!existing) return fail("preset not found");
    if (existing->locked && !force) return fail("preset is locked");
    if (refs && refs->isReferenced(pool, slot) && !force)
        return fail("preset is referenced by " +
                    std::to_string(refs->countFor(pool, slot)) + " owner(s)");
    auto slots = poolCopy(pools, pool);
    slots.erase(slot);
    commitPool(pools, pool, std::move(slots));
    if (refs && force) refs->removeForPreset(pool, slot);
    if (meta) meta->erase(pool, slot);
    return okReport(1);
}
namespace {
BatchReport moveOrCopy(prog3::PresetPools& pools, const std::string& fromPool,
                       int fromSlot, const std::string& toPool, int toSlot,
                       PresetReferences* refs, PresetMetaStore* meta,
                       bool overwrite, bool isMove) {
    if (fromSlot <= 0 || toSlot <= 0 || trim(fromPool).empty() ||
        trim(toPool).empty())
        return fail("invalid pool/slot");
    if (lowerTrim(fromPool) == lowerTrim(toPool) && fromSlot == toSlot)
        return fail("source and destination are the same");
    const Preset* source = pools.find(fromPool, fromSlot);
    if (!source) return fail("preset not found");
    const Preset* dest = pools.find(toPool, toSlot);
    if (dest && !overwrite) return fail("destination occupied");
    if (dest && dest->locked) return fail("destination is locked");
    if (dest && refs && refs->isReferenced(toPool, toSlot) && !isMove)
        return fail("destination is referenced");
    Preset preset = *source;
    preset.id = toSlot;
    preset.group = trim(toPool);
    auto fromSlots = poolCopy(pools, fromPool);
    auto toSlots = lowerTrim(fromPool) == lowerTrim(toPool)
                       ? fromSlots
                       : poolCopy(pools, toPool);
    if (isMove) fromSlots.erase(fromSlot);
    if (lowerTrim(fromPool) == lowerTrim(toPool)) toSlots = fromSlots;
    toSlots[toSlot] = preset;
    if (lowerTrim(fromPool) == lowerTrim(toPool)) {
        commitPool(pools, toPool, std::move(toSlots));
    } else {
        if (isMove) commitPool(pools, fromPool, std::move(fromSlots));
        commitPool(pools, toPool, std::move(toSlots));
    }
    if (isMove) {
        if (refs) refs->onMoved(fromPool, fromSlot, toPool, toSlot);
        if (meta) meta->onMoved(fromPool, fromSlot, toPool, toSlot);
    } else if (meta) {
        meta->onCopied(fromPool, fromSlot, toPool, toSlot);
    }
    return okReport(1);
}
} // namespace
BatchReport movePresetTracked(prog3::PresetPools& pools,
                              const std::string& fromPool, int fromSlot,
                              const std::string& toPool, int toSlot,
                              PresetReferences* refs, PresetMetaStore* meta,
                              bool overwrite) {
    return moveOrCopy(pools, fromPool, fromSlot, toPool, toSlot, refs, meta,
                      overwrite, true);
}
BatchReport copyPresetTracked(prog3::PresetPools& pools,
                              const std::string& fromPool, int fromSlot,
                              const std::string& toPool, int toSlot,
                              PresetMetaStore* meta, bool overwrite) {
    return moveOrCopy(pools, fromPool, fromSlot, toPool, toSlot, nullptr, meta,
                      overwrite, false);
}
BatchReport swapPresets(prog3::PresetPools& pools, const std::string& pool,
                        int slotA, int slotB, PresetReferences* refs,
                        PresetMetaStore* meta) {
    if (slotA <= 0 || slotB <= 0) return fail("invalid slot");
    if (slotA == slotB) return okReport(0);
    auto slots = poolCopy(pools, pool);
    auto a = slots.find(slotA);
    auto b = slots.find(slotB);
    if (a == slots.end() && b == slots.end()) return fail("both slots empty");
    // Swap via a temporary slot so references/metadata follow correctly.
    std::optional<Preset> pa = a == slots.end() ? std::nullopt
                                                : std::optional<Preset>(a->second);
    std::optional<Preset> pb = b == slots.end() ? std::nullopt
                                                : std::optional<Preset>(b->second);
    slots.erase(slotA);
    slots.erase(slotB);
    if (pb) { pb->id = slotA; slots[slotA] = *pb; }
    if (pa) { pa->id = slotB; slots[slotB] = *pa; }
    commitPool(pools, pool, std::move(slots));
    if (refs) {
        // Two-step remap through a scratch slot to avoid collisions.
        const int scratch = -1000000;
        refs->applyRemap(pool, {{slotA, scratch}});
        refs->applyRemap(pool, {{slotB, slotA}, {scratch, slotB}});
    }
    if (meta) {
        PresetMeta ma = meta->get(pool, slotA);
        PresetMeta mb = meta->get(pool, slotB);
        bool hasA = meta->find(pool, slotA) != nullptr;
        bool hasB = meta->find(pool, slotB) != nullptr;
        meta->erase(pool, slotA);
        meta->erase(pool, slotB);
        if (hasB) meta->set(pool, slotA, mb);
        if (hasA) meta->set(pool, slotB, ma);
    }
    return okReport((pa ? 1 : 0) + (pb ? 1 : 0));
}
namespace {
std::string expandPattern(const std::string& pattern, std::size_t index,
                          int slot, const std::string& oldName) {
    std::string out;
    for (std::size_t i = 0; i < pattern.size();) {
        if (pattern.compare(i, 3, "{n}") == 0) {
            out += std::to_string(index);
            i += 3;
        } else if (pattern.compare(i, 6, "{slot}") == 0) {
            out += std::to_string(slot);
            i += 6;
        } else if (pattern.compare(i, 6, "{name}") == 0) {
            out += oldName;
            i += 6;
        } else {
            out += pattern[i++];
        }
    }
    return trim(out);
}
} // namespace
BatchReport renameRange(prog3::PresetPools& pools, const std::string& pool,
                        SlotRange range, const std::string& pattern) {
    if (trim(pattern).empty()) return fail("empty name pattern");
    auto slots = poolCopy(pools, pool);
    std::size_t affected = 0, skipped = 0, index = 0;
    for (int slot = range.lo(); slot <= range.hi(); ++slot) {
        auto it = slots.find(slot);
        if (it == slots.end()) continue;
        ++index;
        if (it->second.locked) { ++skipped; continue; }
        std::string name = expandPattern(pattern, index, slot, it->second.name);
        if (name.empty()) { ++skipped; continue; }
        it->second.name = name;
        ++affected;
    }
    if (affected) commitPool(pools, pool, std::move(slots));
    BatchReport r = okReport(affected, skipped);
    r.ok = affected > 0;
    if (!r.ok) r.message = "nothing renamed";
    return r;
}
BatchReport setTagRange(prog3::PresetPools& pools, const std::string& pool,
                        SlotRange range, const std::string& tag) {
    auto slots = poolCopy(pools, pool);
    std::size_t affected = 0, skipped = 0;
    for (int slot = range.lo(); slot <= range.hi(); ++slot) {
        auto it = slots.find(slot);
        if (it == slots.end()) continue;
        if (it->second.locked) { ++skipped; continue; }
        it->second.tag = tag;
        ++affected;
    }
    if (affected) commitPool(pools, pool, std::move(slots));
    return okReport(affected, skipped);
}
BatchReport setLockedRange(prog3::PresetPools& pools, const std::string& pool,
                           SlotRange range, bool locked) {
    auto slots = poolCopy(pools, pool);
    std::size_t affected = 0;
    for (int slot = range.lo(); slot <= range.hi(); ++slot) {
        auto it = slots.find(slot);
        if (it == slots.end()) continue;
        it->second.locked = locked;
        ++affected;
    }
    if (affected) commitPool(pools, pool, std::move(slots));
    return okReport(affected);
}
BatchReport deleteRange(prog3::PresetPools& pools, const std::string& pool,
                        SlotRange range, PresetReferences* refs,
                        PresetMetaStore* meta, bool force) {
    auto slots = poolCopy(pools, pool);
    std::size_t affected = 0, skipped = 0;
    std::vector<int> deleted;
    for (int slot = range.lo(); slot <= range.hi(); ++slot) {
        auto it = slots.find(slot);
        if (it == slots.end()) continue;
        if (!force && (it->second.locked ||
                       (refs && refs->isReferenced(pool, slot)))) {
            ++skipped;
            continue;
        }
        slots.erase(it);
        deleted.push_back(slot);
        ++affected;
    }
    if (affected) {
        commitPool(pools, pool, std::move(slots));
        for (int slot : deleted) {
            if (refs && force) refs->removeForPreset(pool, slot);
            if (meta) meta->erase(pool, slot);
        }
    }
    return okReport(affected, skipped);
}
BatchReport duplicateRange(prog3::PresetPools& pools, const std::string& pool,
                           SlotRange range, int offset, PresetMetaStore* meta,
                           bool overwrite) {
    if (offset == 0) return fail("offset must not be zero");
    auto slots = poolCopy(pools, pool);
    // Snapshot sources first: overlapping ranges must not cascade.
    std::vector<Preset> sources;
    for (int slot = range.lo(); slot <= range.hi(); ++slot) {
        auto it = slots.find(slot);
        if (it != slots.end()) sources.push_back(it->second);
    }
    if (sources.empty()) return fail("nothing to duplicate");
    // Pre-validate every destination before mutating (atomicity).
    for (const Preset& src : sources) {
        int dest = src.id + offset;
        if (dest <= 0) return fail("destination slot out of range");
        auto it = slots.find(dest);
        if (it != slots.end() && !overwrite)
            return fail("destination slot " + std::to_string(dest) + " occupied");
        if (it != slots.end() && it->second.locked)
            return fail("destination slot " + std::to_string(dest) + " is locked");
    }
    // Snapshot metadata too, for the same overlapping-range reason.
    std::vector<std::optional<PresetMeta>> sourceMeta;
    for (const Preset& src : sources)
        sourceMeta.push_back(meta && meta->find(pool, src.id)
                                 ? std::optional<PresetMeta>(meta->get(pool, src.id))
                                 : std::nullopt);
    for (std::size_t i = 0; i < sources.size(); ++i) {
        Preset copy = sources[i];
        copy.id = sources[i].id + offset;
        copy.locked = false;
        slots[copy.id] = copy;
        if (meta) {
            if (sourceMeta[i]) {
                PresetMeta m = *sourceMeta[i];
                m.useCount = 0;
                m.lastUsedTick = 0;
                meta->set(pool, copy.id, std::move(m));
            } else {
                meta->erase(pool, copy.id);
            }
        }
    }
    commitPool(pools, pool, std::move(slots));
    return okReport(sources.size());
}
namespace {
BatchReport renumberPool(prog3::PresetPools& pools, const std::string& pool,
                         int startSlot, PresetReferences* refs,
                         PresetMetaStore* meta, bool byName) {
    if (startSlot <= 0) return fail("invalid start slot");
    auto slots = poolCopy(pools, pool);
    if (slots.empty()) return okReport(0);
    std::vector<Preset> ordered;
    for (const auto& [slot, preset] : slots) { (void)slot; ordered.push_back(preset); }
    if (byName)
        std::stable_sort(ordered.begin(), ordered.end(),
                         [](const Preset& a, const Preset& b) {
                             return lowerTrim(a.name) < lowerTrim(b.name);
                         });
    std::map<int, Preset> next;
    std::map<int, int> remap;
    int slot = startSlot;
    for (Preset preset : ordered) {
        remap[preset.id] = slot;
        preset.id = slot++;
        next[preset.id] = std::move(preset);
    }
    commitPool(pools, pool, std::move(next));
    if (refs) refs->applyRemap(pool, remap);
    if (meta) meta->applyRemap(pool, remap);
    BatchReport r = okReport(ordered.size());
    r.remap = std::move(remap);
    return r;
}
} // namespace
BatchReport compactPool(prog3::PresetPools& pools, const std::string& pool,
                        int startSlot, PresetReferences* refs,
                        PresetMetaStore* meta) {
    return renumberPool(pools, pool, startSlot, refs, meta, false);
}
BatchReport sortPoolByName(prog3::PresetPools& pools, const std::string& pool,
                           int startSlot, PresetReferences* refs,
                           PresetMetaStore* meta) {
    return renumberPool(pools, pool, startSlot, refs, meta, true);
}

// =========================================================== fixture groups
SmartRule SmartRule::all() { return SmartRule{}; }
SmartRule SmartRule::none() {
    SmartRule r; r.kind = Kind::None; return r;
}
SmartRule SmartRule::typeIs(std::string type) {
    SmartRule r; r.kind = Kind::TypeIs; r.text = std::move(type); return r;
}
SmartRule SmartRule::tagHas(std::string tag) {
    SmartRule r; r.kind = Kind::TagHas; r.text = std::move(tag); return r;
}
SmartRule SmartRule::nameContains(std::string needle) {
    SmartRule r; r.kind = Kind::NameContains; r.text = std::move(needle); return r;
}
SmartRule SmartRule::idRange(int lo, int hi) {
    SmartRule r; r.kind = Kind::IdRange; r.lo = lo; r.hi = hi; return r;
}
SmartRule SmartRule::universeIs(int universe) {
    SmartRule r; r.kind = Kind::UniverseIs; r.universe = universe; return r;
}
SmartRule SmartRule::addressRange(int lo, int hi) {
    SmartRule r; r.kind = Kind::AddressRange; r.lo = lo; r.hi = hi; return r;
}
SmartRule SmartRule::zone(double xMin, double xMax, double yMin, double yMax) {
    SmartRule r; r.kind = Kind::Zone;
    r.xMin = xMin; r.xMax = xMax; r.yMin = yMin; r.yMax = yMax;
    return r;
}
SmartRule SmartRule::allOf(std::vector<SmartRule> children) {
    SmartRule r; r.kind = Kind::And; r.children = std::move(children); return r;
}
SmartRule SmartRule::anyOf(std::vector<SmartRule> children) {
    SmartRule r; r.kind = Kind::Or; r.children = std::move(children); return r;
}
SmartRule SmartRule::negate(SmartRule child) {
    SmartRule r; r.kind = Kind::Not;
    r.children.push_back(std::move(child));
    return r;
}
bool smartMatches(const SmartRule& rule, const FixtureInfo& info) {
    using Kind = SmartRule::Kind;
    switch (rule.kind) {
        case Kind::All: return true;
        case Kind::None: return false;
        case Kind::TypeIs: return lowerTrim(info.type) == lowerTrim(rule.text);
        case Kind::TagHas:
            for (const std::string& tag : info.tags)
                if (lowerTrim(tag) == lowerTrim(rule.text)) return true;
            return false;
        case Kind::NameContains: return containsCi(info.name, rule.text);
        case Kind::IdRange:
            return info.id >= std::min(rule.lo, rule.hi) &&
                   info.id <= std::max(rule.lo, rule.hi);
        case Kind::UniverseIs: return info.universe == rule.universe;
        case Kind::AddressRange:
            return info.address >= std::min(rule.lo, rule.hi) &&
                   info.address <= std::max(rule.lo, rule.hi);
        case Kind::Zone:
            return info.x >= std::min(rule.xMin, rule.xMax) &&
                   info.x <= std::max(rule.xMin, rule.xMax) &&
                   info.y >= std::min(rule.yMin, rule.yMax) &&
                   info.y <= std::max(rule.yMin, rule.yMax);
        case Kind::And:
            return std::all_of(rule.children.begin(), rule.children.end(),
                               [&](const SmartRule& c) {
                                   return smartMatches(c, info);
                               });
        case Kind::Or:
            return std::any_of(rule.children.begin(), rule.children.end(),
                               [&](const SmartRule& c) {
                                   return smartMatches(c, info);
                               });
        case Kind::Not:
            return rule.children.empty() ||
                   !smartMatches(rule.children.front(), info);
    }
    return false;
}
std::vector<FixtureId> evaluateSmart(const SmartRule& rule,
                                     const std::vector<FixtureInfo>& catalog) {
    std::vector<FixtureId> out;
    std::set<FixtureId> seen;
    for (const FixtureInfo& info : catalog)
        if (prog2::validFixture(info.id) && smartMatches(rule, info) &&
            seen.insert(info.id).second)
            out.push_back(info.id);
    return out;
}

std::string masterModeName(MasterMode m) {
    switch (m) {
        case MasterMode::Scale: return "scale";
        case MasterMode::Inhibit: return "inhibit";
        case MasterMode::Additive: return "additive";
    }
    return "scale";
}
std::optional<MasterMode> masterModeFromName(const std::string& name) {
    std::string n = lowerTrim(name);
    if (n == "scale") return MasterMode::Scale;
    if (n == "inhibit") return MasterMode::Inhibit;
    if (n == "additive") return MasterMode::Additive;
    return std::nullopt;
}

// -------------------------------------------------------------- GroupBook
void GroupBook::setCatalog(std::vector<FixtureInfo> catalog) {
    catalog_.clear();
    std::set<FixtureId> seen;
    for (FixtureInfo info : catalog)
        if (prog2::validFixture(info.id) && seen.insert(info.id).second)
            catalog_.push_back(std::move(info));
}
const FixtureInfo* GroupBook::fixtureInfo(FixtureId id) const {
    for (const FixtureInfo& info : catalog_)
        if (info.id == id) return &info;
    return nullptr;
}
ExtGroup* GroupBook::findMut(int id) {
    auto it = groups_.find(id);
    return it == groups_.end() ? nullptr : &it->second;
}
const ExtGroup* GroupBook::find(int id) const {
    auto it = groups_.find(id);
    return it == groups_.end() ? nullptr : &it->second;
}
const ExtGroup* GroupBook::findByName(const std::string& name) const {
    for (const auto& [id, group] : groups_) {
        (void)id;
        if (lowerTrim(group.name) == lowerTrim(name)) return &group;
    }
    return nullptr;
}
bool GroupBook::add(ExtGroup group, bool replace, bool force) {
    if (group.id <= 0 || trim(group.name).empty()) return false;
    group.name = trim(group.name);
    group.fixtures = dedupeValid(group.fixtures);
    std::vector<int> children;
    for (int child : group.childGroups)
        if (child > 0 && std::find(children.begin(), children.end(), child) ==
                             children.end())
            children.push_back(child);
    group.childGroups = std::move(children);
    group.masterLevel = prog2::clamp01(group.masterLevel);
    auto existing = groups_.find(group.id);
    if (existing != groups_.end()) {
        if (!replace) return false;
        if (existing->second.frozen && !force) return false;
    }
    // Names are unique case-insensitively (expression lookup relies on it).
    for (const auto& [id, other] : groups_)
        if (id != group.id && lowerTrim(other.name) == lowerTrim(group.name))
            return false;
    groups_[group.id] = std::move(group);
    return true;
}
bool GroupBook::remove(int id, bool force) {
    auto it = groups_.find(id);
    if (it == groups_.end()) return false;
    if (it->second.frozen && !force) return false;
    groups_.erase(it);
    return true;
}
bool GroupBook::rename(int id, std::string name) {
    ExtGroup* group = findMut(id);
    if (!group || trim(name).empty()) return false;
    for (const auto& [otherId, other] : groups_)
        if (otherId != id && lowerTrim(other.name) == lowerTrim(name))
            return false;
    group->name = trim(name);
    return true;
}
bool GroupBook::setFrozen(int id, bool frozen) {
    ExtGroup* group = findMut(id);
    if (!group) return false;
    group->frozen = frozen;
    return true;
}
bool GroupBook::setHidden(int id, bool hidden) {
    ExtGroup* group = findMut(id);
    if (!group) return false;
    group->hidden = hidden;
    return true;
}
std::vector<ExtGroup> GroupBook::list(bool includeHidden) const {
    std::vector<ExtGroup> out;
    for (const auto& [id, group] : groups_) {
        (void)id;
        if (includeHidden || !group.hidden) out.push_back(group);
    }
    std::sort(out.begin(), out.end(), [](const ExtGroup& a, const ExtGroup& b) {
        return a.order != b.order ? a.order < b.order : a.id < b.id;
    });
    return out;
}
std::vector<ExtGroup> GroupBook::search(const std::string& needle) const {
    std::vector<ExtGroup> out;
    for (const ExtGroup& group : list())
        if (containsCi(group.name, needle) || containsCi(group.tag, needle) ||
            containsCi(group.notes, needle))
            out.push_back(group);
    return out;
}
std::optional<int> GroupBook::nextFreeId(int from) const {
    for (int id = std::max(1, from); id < std::numeric_limits<int>::max(); ++id)
        if (!groups_.count(id)) return id;
    return std::nullopt;
}
void GroupBook::flattenInto(int id, std::vector<FixtureId>& out,
                            std::set<FixtureId>& seen,
                            std::set<int>& visiting) const {
    const ExtGroup* group = find(id);
    if (!group || !visiting.insert(id).second) return;  // missing / cycle
    auto push = [&](FixtureId fid) {
        if (prog2::validFixture(fid) && seen.insert(fid).second)
            out.push_back(fid);
    };
    for (FixtureId fid : group->fixtures) push(fid);
    for (int child : group->childGroups) flattenInto(child, out, seen, visiting);
    if (group->smart)
        for (FixtureId fid : evaluateSmart(*group->smart, catalog_)) push(fid);
    visiting.erase(id);
}
std::vector<FixtureId> GroupBook::flatten(int id) const {
    std::vector<FixtureId> out;
    std::set<FixtureId> seen;
    std::set<int> visiting;
    flattenInto(id, out, seen, visiting);
    return out;
}
bool GroupBook::containsFixture(int id, FixtureId fixture) const {
    auto flat = flatten(id);
    return std::find(flat.begin(), flat.end(), fixture) != flat.end();
}
std::vector<int> GroupBook::groupsForFixture(FixtureId fixture) const {
    std::vector<int> out;
    for (const ExtGroup& group : list())
        if (containsFixture(group.id, fixture)) out.push_back(group.id);
    return out;
}
int GroupBook::depthOf(int id, std::set<int>& visiting) const {
    const ExtGroup* group = find(id);
    if (!group || group->childGroups.empty()) return 0;
    if (!visiting.insert(id).second) return 0;  // cycle edge adds nothing
    int deepest = 0;
    for (int child : group->childGroups)
        if (find(child)) deepest = std::max(deepest, depthOf(child, visiting) + 1);
    visiting.erase(id);
    return deepest;
}
int GroupBook::depthOf(int id) const {
    std::set<int> visiting;
    return depthOf(id, visiting);
}
std::vector<std::string> GroupBook::validate() const {
    std::vector<std::string> problems;
    std::map<std::string, int> names;
    for (const auto& [id, group] : groups_) {
        std::string where = "group " + std::to_string(id) + " (" + group.name + "): ";
        std::string key = lowerTrim(group.name);
        if (names.count(key))
            problems.push_back(where + "duplicate name also used by group " +
                               std::to_string(names[key]));
        else
            names[key] = id;
        for (int child : group.childGroups)
            if (!find(child))
                problems.push_back(where + "missing child group " +
                                   std::to_string(child));
        if (group.fixtures.empty() && group.childGroups.empty() && !group.smart)
            problems.push_back(where + "empty group");
        if (group.smart && catalog_.empty())
            problems.push_back(where + "smart group but catalogue is empty");
        // Cycle check: a group that (transitively) contains itself.
        std::set<int> stack{group.childGroups.begin(), group.childGroups.end()};
        std::set<int> visited;
        while (!stack.empty()) {
            int current = *stack.begin();
            stack.erase(stack.begin());
            if (current == id) {
                problems.push_back(where + "contains itself (cycle)");
                break;
            }
            if (!visited.insert(current).second) continue;
            if (const ExtGroup* child = find(current))
                stack.insert(child->childGroups.begin(), child->childGroups.end());
        }
    }
    return problems;
}
BatchReport GroupBook::derive(int newId, std::string name, int a, int b,
                              prog2::GroupOp op) {
    if (!find(a) || !find(b)) return fail("source group not found");
    std::vector<FixtureId> fa = flatten(a), fb = flatten(b), result;
    switch (op) {
        case prog2::GroupOp::Union: result = prog2::unionOrdered(fa, fb); break;
        case prog2::GroupOp::Intersect:
            result = prog2::intersectOrdered(fa, fb);
            break;
        case prog2::GroupOp::Difference:
            result = prog2::differenceOrdered(fa, fb);
            break;
    }
    ExtGroup group;
    group.id = newId;
    group.name = std::move(name);
    group.fixtures = std::move(result);
    if (!add(group, true)) return fail("cannot store derived group");
    return okReport(group.fixtures.size());
}
BatchReport GroupBook::split(int id, SplitMode mode, int baseId,
                             const std::string& namePrefix,
                             std::size_t blockSize) {
    if (!find(id)) return fail("group not found");
    std::vector<FixtureId> flat = flatten(id);
    if (flat.empty()) return fail("group is empty");
    std::vector<std::vector<FixtureId>> parts;
    switch (mode) {
        case SplitMode::OddEven: {
            parts = {{}, {}};
            for (std::size_t i = 0; i < flat.size(); ++i)
                parts[i % 2].push_back(flat[i]);
            break;
        }
        case SplitMode::Halves: {
            std::size_t half = (flat.size() + 1) / 2;
            parts.push_back({flat.begin(), flat.begin() + static_cast<long>(half)});
            parts.push_back({flat.begin() + static_cast<long>(half), flat.end()});
            break;
        }
        case SplitMode::Blocks: {
            std::size_t size = std::max<std::size_t>(1, blockSize);
            for (std::size_t i = 0; i < flat.size(); i += size) {
                std::size_t end = std::min(flat.size(), i + size);
                parts.push_back({flat.begin() + static_cast<long>(i),
                                 flat.begin() + static_cast<long>(end)});
            }
            break;
        }
        case SplitMode::Wings: {
            // Left wing = first half in order, right wing = second half
            // reversed, so part index i of each wing is a symmetric pair.
            std::size_t half = (flat.size() + 1) / 2;
            std::vector<FixtureId> left(flat.begin(),
                                        flat.begin() + static_cast<long>(half));
            std::vector<FixtureId> right(flat.begin() + static_cast<long>(half),
                                         flat.end());
            std::reverse(right.begin(), right.end());
            parts = {left, right};
            break;
        }
    }
    std::erase_if(parts, [](const std::vector<FixtureId>& p) { return p.empty(); });
    // Pre-validate ids/names so a split never lands half-done.
    std::vector<int> ids;
    int candidate = std::max(1, baseId);
    for (std::size_t i = 0; i < parts.size(); ++i) {
        while (groups_.count(candidate) ||
               std::find(ids.begin(), ids.end(), candidate) != ids.end())
            ++candidate;
        ids.push_back(candidate++);
        std::string name = namePrefix + " " + std::to_string(i + 1);
        if (findByName(name)) return fail("name already used: " + name);
    }
    for (std::size_t i = 0; i < parts.size(); ++i) {
        ExtGroup group;
        group.id = ids[i];
        group.name = namePrefix + " " + std::to_string(i + 1);
        group.fixtures = parts[i];
        add(std::move(group));
    }
    BatchReport r = okReport(parts.size());
    for (std::size_t i = 0; i < ids.size(); ++i)
        r.remap[static_cast<int>(i) + 1] = ids[i];
    return r;
}
BatchReport GroupBook::merge(const std::vector<int>& ids, int newId,
                             std::string name) {
    std::vector<FixtureId> result;
    for (int id : ids) {
        if (!find(id)) return fail("group not found: " + std::to_string(id));
        result = prog2::unionOrdered(result, flatten(id));
    }
    ExtGroup group;
    group.id = newId;
    group.name = std::move(name);
    group.fixtures = result;
    if (!add(group, true)) return fail("cannot store merged group");
    return okReport(result.size());
}
bool GroupBook::reorderFixtures(int id, GroupReorder mode, std::uint32_t seed) {
    ExtGroup* group = findMut(id);
    if (!group || group->frozen) return false;
    auto& fixtures = group->fixtures;
    auto infoKey = [&](FixtureId fid, int which) {
        const FixtureInfo* info = fixtureInfo(fid);
        if (!info) return std::pair<int, double>(1, static_cast<double>(fid));
        double v = which == 0 ? info->address : which == 1 ? info->x : info->y;
        return std::pair<int, double>(0, v);
    };
    switch (mode) {
        case GroupReorder::IdAsc:
            std::sort(fixtures.begin(), fixtures.end());
            break;
        case GroupReorder::IdDesc:
            std::sort(fixtures.begin(), fixtures.end(), std::greater<>());
            break;
        case GroupReorder::Name:
            std::stable_sort(fixtures.begin(), fixtures.end(),
                             [&](FixtureId a, FixtureId b) {
                                 const FixtureInfo* ia = fixtureInfo(a);
                                 const FixtureInfo* ib = fixtureInfo(b);
                                 if (!ia || !ib) return ia != nullptr;
                                 return lowerTrim(ia->name) < lowerTrim(ib->name);
                             });
            break;
        case GroupReorder::Address:
        case GroupReorder::PositionX:
        case GroupReorder::PositionY: {
            int which = mode == GroupReorder::Address ? 0
                        : mode == GroupReorder::PositionX ? 1 : 2;
            std::stable_sort(fixtures.begin(), fixtures.end(),
                             [&](FixtureId a, FixtureId b) {
                                 return infoKey(a, which) < infoKey(b, which);
                             });
            break;
        }
        case GroupReorder::Reverse:
            std::reverse(fixtures.begin(), fixtures.end());
            break;
        case GroupReorder::Shuffle: {
            std::mt19937 rng(seed);
            std::shuffle(fixtures.begin(), fixtures.end(), rng);
            break;
        }
    }
    return true;
}
BatchReport GroupBook::interleave(int a, int b, int newId, std::string name) {
    if (!find(a) || !find(b)) return fail("source group not found");
    std::vector<FixtureId> fa = flatten(a), fb = flatten(b), result;
    std::set<FixtureId> seen;
    std::size_t n = std::max(fa.size(), fb.size());
    for (std::size_t i = 0; i < n; ++i) {
        if (i < fa.size() && seen.insert(fa[i]).second) result.push_back(fa[i]);
        if (i < fb.size() && seen.insert(fb[i]).second) result.push_back(fb[i]);
    }
    ExtGroup group;
    group.id = newId;
    group.name = std::move(name);
    group.fixtures = result;
    if (!add(group, true)) return fail("cannot store interleaved group");
    return okReport(result.size());
}
bool GroupBook::setMaster(int id, bool enabled, MasterMode mode, double level) {
    ExtGroup* group = findMut(id);
    if (!group) return false;
    group->masterEnabled = enabled;
    group->masterMode = mode;
    group->masterLevel = prog2::clamp01(level);
    return true;
}
bool GroupBook::setMasterLevel(int id, double level) {
    ExtGroup* group = findMut(id);
    if (!group) return false;
    group->masterLevel = prog2::clamp01(level);
    return true;
}
bool GroupBook::setFlash(int id, bool flash) {
    ExtGroup* group = findMut(id);
    if (!group) return false;
    group->flash = flash;
    return true;
}
void GroupBook::applyMasters(ResolvedMap& dst) const {
    for (const ExtGroup& group : list()) {
        if (!group.masterEnabled) continue;
        double level = group.effectiveMasterLevel();
        for (FixtureId fid : flatten(group.id)) {
            auto fit = dst.find(fid);
            bool hasDimmer = fit != dst.end() && fit->second.count("dimmer");
            if (!hasDimmer && group.masterMode != MasterMode::Additive) continue;
            double current = hasDimmer ? fit->second["dimmer"].value : 0.0;
            double next = current;
            switch (group.masterMode) {
                case MasterMode::Scale: next = current * level; break;
                case MasterMode::Inhibit: next = std::min(current, level); break;
                case MasterMode::Additive:
                    next = prog2::clamp01(current + level);
                    break;
            }
            auto& entry = dst[fid]["dimmer"];
            entry.value = prog2::clamp01(next);
            if (!hasDimmer) {
                entry.source = prog2::ValueLayer::Extra;
                entry.layerName = "group-master:" + group.name;
            }
        }
    }
}
bool GroupBook::recall(int id, Selection& selection, RecallMode mode) const {
    if (!find(id)) return false;
    std::vector<FixtureId> flat = flatten(id);
    switch (mode) {
        case RecallMode::Replace: selection.set(flat); break;
        case RecallMode::Add: selection.add(flat); break;
        case RecallMode::Remove: selection.remove(flat); break;
        case RecallMode::Intersect: selection.intersectWith(flat); break;
    }
    return true;
}
void GroupBook::importFrom(const prog2::GroupStore& store, bool replace) {
    for (const prog2::Group& g : store.list()) {
        ExtGroup group;
        group.id = g.id;
        group.name = g.name;
        group.fixtures = g.fixtures;
        group.tag = g.tag;
        group.frozen = g.frozen;
        add(std::move(group), replace, true);
    }
}
void GroupBook::exportTo(prog2::GroupStore& store) const {
    for (const ExtGroup& group : list()) {
        prog2::Group g;
        g.id = group.id;
        g.name = group.name;
        g.fixtures = flatten(group.id);
        g.tag = group.tag;
        g.frozen = group.frozen;
        store.store(std::move(g), StoreMode::Overwrite);
    }
}

// ------------------------------------------------------- group expressions
namespace {
struct ExprParser {
    const GroupBook& book;
    std::string text;
    std::size_t pos = 0;
    std::string error;

    void skipSpaces() {
        while (pos < text.size() &&
               std::isspace(static_cast<unsigned char>(text[pos])))
            ++pos;
    }
    bool consume(char c) {
        skipSpaces();
        if (pos < text.size() && text[pos] == c) { ++pos; return true; }
        return false;
    }
    std::optional<std::vector<FixtureId>> parseExpr() {
        auto left = parseTerm();
        if (!left) return std::nullopt;
        while (true) {
            if (consume('+')) {
                auto right = parseTerm();
                if (!right) return std::nullopt;
                *left = prog2::unionOrdered(*left, *right);
            } else if (consume('-')) {
                auto right = parseTerm();
                if (!right) return std::nullopt;
                *left = prog2::differenceOrdered(*left, *right);
            } else {
                return left;
            }
        }
    }
    std::optional<std::vector<FixtureId>> parseTerm() {
        auto left = parseFactor();
        if (!left) return std::nullopt;
        while (consume('&')) {
            auto right = parseFactor();
            if (!right) return std::nullopt;
            *left = prog2::intersectOrdered(*left, *right);
        }
        return left;
    }
    std::optional<std::vector<FixtureId>> parseFactor() {
        skipSpaces();
        if (pos >= text.size()) { error = "unexpected end of expression"; return std::nullopt; }
        char c = text[pos];
        if (c == '(') {
            ++pos;
            auto inner = parseExpr();
            if (!inner) return std::nullopt;
            if (!consume(')')) { error = "missing closing parenthesis"; return std::nullopt; }
            return inner;
        }
        if (c == '[') {
            std::size_t close = text.find(']', pos);
            if (close == std::string::npos) { error = "missing closing bracket"; return std::nullopt; }
            std::string name = trim(text.substr(pos + 1, close - pos - 1));
            pos = close + 1;
            const ExtGroup* group = book.findByName(name);
            if (!group) { error = "unknown group '" + name + "'"; return std::nullopt; }
            return book.flatten(group->id);
        }
        if (std::isdigit(static_cast<unsigned char>(c))) {
            std::size_t start = pos;
            while (pos < text.size() &&
                   std::isdigit(static_cast<unsigned char>(text[pos])))
                ++pos;
            int id = std::atoi(text.substr(start, pos - start).c_str());
            if (!book.find(id)) {
                error = "unknown group " + std::to_string(id);
                return std::nullopt;
            }
            return book.flatten(id);
        }
        error = std::string("unexpected character '") + c + "'";
        return std::nullopt;
    }
};
} // namespace
std::optional<std::vector<FixtureId>> evaluateGroupExpression(
    const GroupBook& book, const std::string& expression, std::string* error) {
    ExprParser parser{book, expression, 0, ""};
    auto result = parser.parseExpr();
    if (result) {
        parser.skipSpaces();
        if (parser.pos != parser.text.size()) {
            result.reset();
            parser.error = "trailing characters in expression";
        }
    }
    if (!result && error) *error = parser.error;
    return result;
}

// ============================================================ selection grid
std::string traversalName(Traversal t) {
    switch (t) {
        case Traversal::RowMajor: return "row-major";
        case Traversal::ColumnMajor: return "column-major";
        case Traversal::SerpentineRows: return "serpentine-rows";
        case Traversal::SerpentineColumns: return "serpentine-columns";
        case Traversal::ReverseRowMajor: return "reverse-row-major";
        case Traversal::Diagonal: return "diagonal";
        case Traversal::Spiral: return "spiral";
        case Traversal::RadialIn: return "radial-in";
        case Traversal::RadialOut: return "radial-out";
        case Traversal::AngleSweep: return "angle-sweep";
        case Traversal::Checkerboard: return "checkerboard";
    }
    return "row-major";
}
std::optional<Traversal> traversalFromName(const std::string& name) {
    for (Traversal t : {Traversal::RowMajor, Traversal::ColumnMajor,
                        Traversal::SerpentineRows, Traversal::SerpentineColumns,
                        Traversal::ReverseRowMajor, Traversal::Diagonal,
                        Traversal::Spiral, Traversal::RadialIn,
                        Traversal::RadialOut, Traversal::AngleSweep,
                        Traversal::Checkerboard})
        if (traversalName(t) == lowerTrim(name)) return t;
    return std::nullopt;
}

bool SelectionGrid::place(FixtureId id, GridCell cell, bool swap) {
    if (!prog2::validFixture(id)) return false;
    auto occupant = fixtureAt(cell);
    if (occupant && *occupant != id) {
        if (!swap) return false;
        auto mine = cellOf(id);
        if (!mine) return false;  // nothing to trade with
        cells_[*occupant] = *mine;
    }
    cells_[id] = cell;
    return true;
}
bool SelectionGrid::remove(FixtureId id) {
    bool erased = cells_.erase(id) > 0;
    if (erased && isSelected(id)) {
        std::vector<FixtureId> next = selection_;
        std::erase(next, id);
        setSelectionRaw(std::move(next));
    }
    return erased;
}
void SelectionGrid::clearPlacements() {
    cells_.clear();
    blocks_.clear();
    activeBlock_.reset();
}
std::optional<GridCell> SelectionGrid::cellOf(FixtureId id) const {
    auto it = cells_.find(id);
    return it == cells_.end() ? std::nullopt : std::optional<GridCell>(it->second);
}
std::optional<FixtureId> SelectionGrid::fixtureAt(GridCell cell) const {
    for (const auto& [id, c] : cells_)
        if (c == cell) return id;
    return std::nullopt;
}
std::vector<GridPlacement> SelectionGrid::placements() const {
    std::vector<GridPlacement> out;
    for (const auto& [id, cell] : cells_) out.push_back({id, cell});
    std::sort(out.begin(), out.end(),
              [](const GridPlacement& a, const GridPlacement& b) {
                  return a.cell != b.cell ? a.cell < b.cell : a.id < b.id;
              });
    return out;
}
namespace {
struct Bounds { int minRow, maxRow, minCol, maxCol; bool empty; };
Bounds boundsOf(const std::map<FixtureId, GridCell>& cells) {
    Bounds b{0, -1, 0, -1, cells.empty()};
    bool first = true;
    for (const auto& [id, cell] : cells) {
        (void)id;
        if (first) {
            b.minRow = b.maxRow = cell.row;
            b.minCol = b.maxCol = cell.col;
            first = false;
        } else {
            b.minRow = std::min(b.minRow, cell.row);
            b.maxRow = std::max(b.maxRow, cell.row);
            b.minCol = std::min(b.minCol, cell.col);
            b.maxCol = std::max(b.maxCol, cell.col);
        }
    }
    return b;
}
} // namespace
int SelectionGrid::rows() const {
    Bounds b = boundsOf(cells_);
    return b.empty ? 0 : b.maxRow - b.minRow + 1;
}
int SelectionGrid::columns() const {
    Bounds b = boundsOf(cells_);
    return b.empty ? 0 : b.maxCol - b.minCol + 1;
}
void SelectionGrid::autoLayout(const std::vector<FixtureId>& ids, int columns,
                               bool serpentine) {
    cells_.clear();
    int cols = std::max(1, columns);
    std::vector<FixtureId> clean = dedupeValid(ids);
    for (std::size_t i = 0; i < clean.size(); ++i) {
        int row = static_cast<int>(i) / cols;
        int col = static_cast<int>(i) % cols;
        if (serpentine && row % 2 == 1) col = cols - 1 - col;
        cells_[clean[i]] = {row, col};
    }
    cursor_ = {0, 0};
    anchor_.reset();
}
void SelectionGrid::layoutFromPositions(const std::vector<FixtureInfo>& infos,
                                        double epsilon) {
    cells_.clear();
    double eps = std::isfinite(epsilon) ? std::abs(epsilon) : 0.05;
    std::vector<FixtureInfo> clean;
    std::set<FixtureId> seen;
    for (const FixtureInfo& info : infos)
        if (prog2::validFixture(info.id) && seen.insert(info.id).second)
            clean.push_back(info);
    auto clusterIndex = [&](double value, const std::vector<double>& reps) {
        for (std::size_t i = 0; i < reps.size(); ++i)
            if (std::abs(value - reps[i]) <= eps) return static_cast<int>(i);
        return -1;
    };
    std::vector<double> xReps, yReps;
    std::vector<FixtureInfo> byX = clean, byY = clean;
    std::sort(byX.begin(), byX.end(),
              [](const FixtureInfo& a, const FixtureInfo& b) { return a.x < b.x; });
    std::sort(byY.begin(), byY.end(),
              [](const FixtureInfo& a, const FixtureInfo& b) { return a.y > b.y; });
    for (const FixtureInfo& info : byX)
        if (clusterIndex(info.x, xReps) < 0) xReps.push_back(info.x);
    for (const FixtureInfo& info : byY)
        if (clusterIndex(info.y, yReps) < 0) yReps.push_back(info.y);
    std::set<GridCell> taken;
    for (const FixtureInfo& info : clean) {
        GridCell cell{clusterIndex(info.y, yReps), clusterIndex(info.x, xReps)};
        // Colliding fixtures (same snapped cell) shift right to a free cell.
        while (taken.count(cell)) ++cell.col;
        taken.insert(cell);
        cells_[info.id] = cell;
    }
    cursor_ = {0, 0};
    anchor_.reset();
}
bool SelectionGrid::moveFixture(FixtureId id, int dRow, int dCol, bool swap,
                                bool wrap) {
    auto cell = cellOf(id);
    if (!cell) return false;
    GridCell target{cell->row + dRow, cell->col + dCol};
    if (wrap && !cells_.empty()) {
        Bounds b = boundsOf(cells_);
        int h = b.maxRow - b.minRow + 1, w = b.maxCol - b.minCol + 1;
        target.row = b.minRow + ((target.row - b.minRow) % h + h) % h;
        target.col = b.minCol + ((target.col - b.minCol) % w + w) % w;
    }
    if (target.row < 0 || target.col < 0) return false;
    return place(id, target, swap);
}
void SelectionGrid::flipHorizontal() {
    Bounds b = boundsOf(cells_);
    if (b.empty) return;
    for (auto& [id, cell] : cells_) {
        (void)id;
        cell.col = b.minCol + b.maxCol - cell.col;
    }
}
void SelectionGrid::flipVertical() {
    Bounds b = boundsOf(cells_);
    if (b.empty) return;
    for (auto& [id, cell] : cells_) {
        (void)id;
        cell.row = b.minRow + b.maxRow - cell.row;
    }
}
void SelectionGrid::rotate90(bool clockwise) {
    Bounds b = boundsOf(cells_);
    if (b.empty) return;
    int h = b.maxRow - b.minRow + 1;
    int w = b.maxCol - b.minCol + 1;
    for (auto& [id, cell] : cells_) {
        (void)id;
        int r = cell.row - b.minRow, c = cell.col - b.minCol;
        cell = clockwise ? GridCell{c, h - 1 - r} : GridCell{w - 1 - c, r};
    }
}
void SelectionGrid::transpose() {
    Bounds b = boundsOf(cells_);
    if (b.empty) return;
    for (auto& [id, cell] : cells_) {
        (void)id;
        cell = {cell.col - b.minCol, cell.row - b.minRow};
    }
}
void SelectionGrid::shift(int dRow, int dCol, bool wrap) {
    Bounds b = boundsOf(cells_);
    if (b.empty) return;
    int h = b.maxRow - b.minRow + 1, w = b.maxCol - b.minCol + 1;
    for (auto& [id, cell] : cells_) {
        (void)id;
        cell.row += dRow;
        cell.col += dCol;
        if (wrap) {
            cell.row = b.minRow + ((cell.row - b.minRow) % h + h) % h;
            cell.col = b.minCol + ((cell.col - b.minCol) % w + w) % w;
        }
    }
}

std::vector<FixtureId> SelectionGrid::order(Traversal mode) const {
    std::vector<GridPlacement> placed = placements();
    if (placed.empty()) return {};
    Bounds b = boundsOf(cells_);
    double centreRow = (b.minRow + b.maxRow) / 2.0;
    double centreCol = (b.minCol + b.maxCol) / 2.0;
    auto byCell = [](const GridPlacement& a, const GridPlacement& c) {
        return a.cell != c.cell ? a.cell < c.cell : a.id < c.id;
    };
    switch (mode) {
        case Traversal::RowMajor:
            break;  // placements() is already row-major
        case Traversal::ReverseRowMajor:
            std::reverse(placed.begin(), placed.end());
            break;
        case Traversal::ColumnMajor:
            std::sort(placed.begin(), placed.end(),
                      [](const GridPlacement& a, const GridPlacement& c) {
                          if (a.cell.col != c.cell.col) return a.cell.col < c.cell.col;
                          if (a.cell.row != c.cell.row) return a.cell.row < c.cell.row;
                          return a.id < c.id;
                      });
            break;
        case Traversal::SerpentineRows:
            std::sort(placed.begin(), placed.end(),
                      [&](const GridPlacement& a, const GridPlacement& c) {
                          if (a.cell.row != c.cell.row) return a.cell.row < c.cell.row;
                          bool odd = ((a.cell.row - b.minRow) % 2 + 2) % 2 == 1;
                          if (a.cell.col != c.cell.col)
                              return odd ? a.cell.col > c.cell.col
                                         : a.cell.col < c.cell.col;
                          return a.id < c.id;
                      });
            break;
        case Traversal::SerpentineColumns:
            std::sort(placed.begin(), placed.end(),
                      [&](const GridPlacement& a, const GridPlacement& c) {
                          if (a.cell.col != c.cell.col) return a.cell.col < c.cell.col;
                          bool odd = ((a.cell.col - b.minCol) % 2 + 2) % 2 == 1;
                          if (a.cell.row != c.cell.row)
                              return odd ? a.cell.row > c.cell.row
                                         : a.cell.row < c.cell.row;
                          return a.id < c.id;
                      });
            break;
        case Traversal::Diagonal:
            std::sort(placed.begin(), placed.end(),
                      [&](const GridPlacement& a, const GridPlacement& c) {
                          int da = a.cell.row + a.cell.col;
                          int dc = c.cell.row + c.cell.col;
                          if (da != dc) return da < dc;
                          return byCell(a, c);
                      });
            break;
        case Traversal::Checkerboard:
            std::sort(placed.begin(), placed.end(),
                      [&](const GridPlacement& a, const GridPlacement& c) {
                          int pa = ((a.cell.row + a.cell.col) % 2 + 2) % 2;
                          int pc = ((c.cell.row + c.cell.col) % 2 + 2) % 2;
                          if (pa != pc) return pa < pc;
                          return byCell(a, c);
                      });
            break;
        case Traversal::RadialIn:
        case Traversal::RadialOut: {
            auto dist2 = [&](const GridPlacement& p) {
                double dr = p.cell.row - centreRow;
                double dc = p.cell.col - centreCol;
                return dr * dr + dc * dc;
            };
            std::sort(placed.begin(), placed.end(),
                      [&](const GridPlacement& a, const GridPlacement& c) {
                          double da = dist2(a), dc = dist2(c);
                          if (std::abs(da - dc) > 1e-9)
                              return mode == Traversal::RadialIn ? da < dc : da > dc;
                          return byCell(a, c);
                      });
            break;
        }
        case Traversal::AngleSweep: {
            const double pi = std::acos(-1.0);
            auto angle = [&](const GridPlacement& p) {
                double dr = centreRow - p.cell.row;
                double dc = p.cell.col - centreCol;
                if (dr == 0.0 && dc == 0.0) return 2 * pi;  // centre: last
                double a = std::atan2(dr, dc);
                return a < 0 ? a + 2 * pi : a;
            };
            std::sort(placed.begin(), placed.end(),
                      [&](const GridPlacement& a, const GridPlacement& c) {
                          double aa = angle(a), ac = angle(c);
                          if (std::abs(aa - ac) > 1e-9) return aa < ac;
                          double da = std::hypot(a.cell.row - centreRow,
                                                 a.cell.col - centreCol);
                          double dc = std::hypot(c.cell.row - centreRow,
                                                 c.cell.col - centreCol);
                          if (std::abs(da - dc) > 1e-9) return da < dc;
                          return byCell(a, c);
                      });
            break;
        }
        case Traversal::Spiral: {
            // Walk the bounding box clockwise from its top-left corner.
            std::map<GridCell, std::vector<FixtureId>> byPos;
            for (const GridPlacement& p : placed) byPos[p.cell].push_back(p.id);
            std::vector<FixtureId> out;
            int top = b.minRow, bottom = b.maxRow;
            int left = b.minCol, right = b.maxCol;
            auto emit = [&](int row, int col) {
                auto it = byPos.find({row, col});
                if (it != byPos.end())
                    out.insert(out.end(), it->second.begin(), it->second.end());
            };
            while (top <= bottom && left <= right) {
                for (int col = left; col <= right; ++col) emit(top, col);
                for (int row = top + 1; row <= bottom; ++row) emit(row, right);
                if (top < bottom)
                    for (int col = right - 1; col >= left; --col) emit(bottom, col);
                if (left < right)
                    for (int row = bottom - 1; row > top; --row) emit(row, left);
                ++top; --bottom; ++left; --right;
            }
            return out;
        }
    }
    std::vector<FixtureId> out;
    for (const GridPlacement& p : placed) out.push_back(p.id);
    return out;
}
namespace {
std::vector<FixtureId> filterOrder(const std::vector<FixtureId>& ordered,
                                   const std::set<FixtureId>& keep) {
    std::vector<FixtureId> out;
    for (FixtureId id : ordered)
        if (keep.count(id)) out.push_back(id);
    return out;
}
} // namespace
std::vector<FixtureId> SelectionGrid::rectangle(GridCell a, GridCell b,
                                                Traversal mode) const {
    int r1 = std::min(a.row, b.row), r2 = std::max(a.row, b.row);
    int c1 = std::min(a.col, b.col), c2 = std::max(a.col, b.col);
    std::set<FixtureId> keep;
    for (const auto& [id, cell] : cells_)
        if (cell.row >= r1 && cell.row <= r2 && cell.col >= c1 && cell.col <= c2)
            keep.insert(id);
    return filterOrder(order(mode), keep);
}
std::vector<FixtureId> SelectionGrid::rowFixtures(int row) const {
    std::set<FixtureId> keep;
    for (const auto& [id, cell] : cells_)
        if (cell.row == row) keep.insert(id);
    return filterOrder(order(Traversal::RowMajor), keep);
}
std::vector<FixtureId> SelectionGrid::columnFixtures(int col) const {
    std::set<FixtureId> keep;
    for (const auto& [id, cell] : cells_)
        if (cell.col == col) keep.insert(id);
    return filterOrder(order(Traversal::ColumnMajor), keep);
}
std::vector<FixtureId> SelectionGrid::diagonalFixtures(bool antiDiagonal) const {
    Bounds b = boundsOf(cells_);
    std::set<FixtureId> keep;
    for (const auto& [id, cell] : cells_) {
        int r = cell.row - b.minRow, c = cell.col - b.minCol;
        bool on = antiDiagonal ? (r + c == std::min(rows(), columns()) - 1 ||
                                  r + c == rows() - 1)
                               : (r == c);
        // Anti-diagonal of the bounding box: r + c == width-1 (square
        // grids make the two formulations agree; width wins).
        if (antiDiagonal) on = (r + c == columns() - 1);
        if (on) keep.insert(id);
    }
    return filterOrder(order(Traversal::RowMajor), keep);
}
std::vector<FixtureId> SelectionGrid::ring(GridCell centre, int radius) const {
    std::set<FixtureId> keep;
    for (const auto& [id, cell] : cells_)
        if (std::max(std::abs(cell.row - centre.row),
                     std::abs(cell.col - centre.col)) == radius)
            keep.insert(id);
    return filterOrder(order(Traversal::RowMajor), keep);
}
std::vector<FixtureId> SelectionGrid::neighbours(FixtureId id,
                                                 bool diagonals) const {
    auto cell = cellOf(id);
    if (!cell) return {};
    std::set<FixtureId> keep;
    for (const auto& [other, c] : cells_) {
        if (other == id) continue;
        int dr = std::abs(c.row - cell->row), dc = std::abs(c.col - cell->col);
        bool near = diagonals ? (dr <= 1 && dc <= 1) : (dr + dc == 1);
        if (near) keep.insert(other);
    }
    return filterOrder(order(Traversal::RowMajor), keep);
}
std::vector<FixtureId> SelectionGrid::checkerboard(int parity) const {
    std::set<FixtureId> keep;
    for (const auto& [id, cell] : cells_)
        if (((cell.row + cell.col) % 2 + 2) % 2 == ((parity % 2) + 2) % 2)
            keep.insert(id);
    return filterOrder(order(Traversal::RowMajor), keep);
}

// ---- selection state
void SelectionGrid::recordHistory() {
    undo_.push_back(selection_);
    if (historyLimit_ && undo_.size() > historyLimit_)
        undo_.erase(undo_.begin(),
                    undo_.begin() + static_cast<long>(undo_.size() - historyLimit_));
    redo_.clear();
}
void SelectionGrid::setSelectionRaw(std::vector<FixtureId> ids) {
    std::vector<FixtureId> clean = dedupeValid(ids);
    if (clean == selection_) return;
    recordHistory();
    selection_ = std::move(clean);
}
bool SelectionGrid::isSelected(FixtureId id) const {
    return std::find(selection_.begin(), selection_.end(), id) != selection_.end();
}
void SelectionGrid::select(const std::vector<FixtureId>& ids, RecallMode mode) {
    std::vector<FixtureId> clean = dedupeValid(ids);
    switch (mode) {
        case RecallMode::Replace: setSelectionRaw(clean); break;
        case RecallMode::Add:
            setSelectionRaw(prog2::unionOrdered(selection_, clean));
            break;
        case RecallMode::Remove:
            setSelectionRaw(prog2::differenceOrdered(selection_, clean));
            break;
        case RecallMode::Intersect:
            setSelectionRaw(prog2::intersectOrdered(selection_, clean));
            break;
    }
}
void SelectionGrid::selectRectangle(GridCell a, GridCell b, RecallMode mode,
                                    Traversal traversal) {
    select(rectangle(a, b, traversal), mode);
}
void SelectionGrid::selectRow(int row, RecallMode mode) {
    select(rowFixtures(row), mode);
}
void SelectionGrid::selectColumn(int col, RecallMode mode) {
    select(columnFixtures(col), mode);
}
void SelectionGrid::selectAll(Traversal mode) { select(order(mode)); }
void SelectionGrid::clearSelection() { setSelectionRaw({}); }
void SelectionGrid::invertSelection() {
    std::vector<FixtureId> out;
    for (FixtureId id : order(Traversal::RowMajor))
        if (!isSelected(id)) out.push_back(id);
    setSelectionRaw(std::move(out));
}
void SelectionGrid::reorderSelection(Traversal mode) {
    std::set<FixtureId> selected(selection_.begin(), selection_.end());
    std::vector<FixtureId> out = filterOrder(order(mode), selected);
    // Selected but unplaced fixtures keep their relative order at the end.
    for (FixtureId id : selection_)
        if (!cells_.count(id)) out.push_back(id);
    setSelectionRaw(std::move(out));
}
bool SelectionGrid::undoSelection() {
    if (undo_.empty()) return false;
    redo_.push_back(selection_);
    selection_ = undo_.back();
    undo_.pop_back();
    return true;
}
bool SelectionGrid::redoSelection() {
    if (redo_.empty()) return false;
    undo_.push_back(selection_);
    selection_ = redo_.back();
    redo_.pop_back();
    return true;
}

// ---- cursor & anchor
void SelectionGrid::setCursor(GridCell cell, bool setAnchor) {
    cursor_ = cell;
    if (setAnchor) anchor_ = cell;
}
GridCell SelectionGrid::moveCursor(int dRow, int dCol, bool skipEmpty, bool wrap) {
    Bounds b = boundsOf(cells_);
    if (skipEmpty && !b.empty && (dRow != 0 || dCol != 0)) {
        int stepR = (dRow > 0) - (dRow < 0);
        int stepC = (dCol > 0) - (dCol < 0);
        GridCell probe = cursor_;
        int limit = rows() + columns() + 2;
        for (int i = 0; i < limit; ++i) {
            probe.row += stepR;
            probe.col += stepC;
            if (wrap) {
                int h = rows(), w = columns();
                probe.row = b.minRow + ((probe.row - b.minRow) % h + h) % h;
                probe.col = b.minCol + ((probe.col - b.minCol) % w + w) % w;
                if (probe == cursor_) break;
            } else if (probe.row < b.minRow || probe.row > b.maxRow ||
                       probe.col < b.minCol || probe.col > b.maxCol) {
                break;
            }
            if (fixtureAt(probe)) { cursor_ = probe; return cursor_; }
        }
        return cursor_;  // nothing occupied that way: stay put
    }
    GridCell target{cursor_.row + dRow, cursor_.col + dCol};
    if (b.empty) {
        target.row = std::max(0, target.row);
        target.col = std::max(0, target.col);
    } else if (wrap) {
        int h = rows(), w = columns();
        target.row = b.minRow + ((target.row - b.minRow) % h + h) % h;
        target.col = b.minCol + ((target.col - b.minCol) % w + w) % w;
    } else {
        target.row = std::min(b.maxRow, std::max(b.minRow, target.row));
        target.col = std::min(b.maxCol, std::max(b.minCol, target.col));
    }
    cursor_ = target;
    return cursor_;
}
void SelectionGrid::extendSelectionToCursor(RecallMode mode) {
    selectRectangle(anchor_.value_or(cursor_), cursor_, mode);
}
bool SelectionGrid::toggleCursorFixture() {
    auto id = fixtureAt(cursor_);
    if (!id) return false;
    if (isSelected(*id))
        select({*id}, RecallMode::Remove);
    else
        select({*id}, RecallMode::Add);
    return true;
}

// ---- subselection
void SelectionGrid::setPartition(Partition mode, std::size_t size) {
    blocks_.clear();
    activeBlock_.reset();
    const std::vector<FixtureId>& sel = selection_;
    if (sel.empty()) return;
    switch (mode) {
        case Partition::Blocks: {
            std::size_t chunk = std::max<std::size_t>(1, size);
            for (std::size_t i = 0; i < sel.size(); i += chunk) {
                std::size_t end = std::min(sel.size(), i + chunk);
                blocks_.push_back({sel.begin() + static_cast<long>(i),
                                   sel.begin() + static_cast<long>(end)});
            }
            break;
        }
        case Partition::Wings:
            for (std::size_t i = 0; i < (sel.size() + 1) / 2; ++i) {
                std::vector<FixtureId> pair{sel[i]};
                std::size_t mirror = sel.size() - 1 - i;
                if (mirror != i) pair.push_back(sel[mirror]);
                blocks_.push_back(std::move(pair));
            }
            break;
        case Partition::OddEven: {
            blocks_ = {{}, {}};
            for (std::size_t i = 0; i < sel.size(); ++i)
                blocks_[i % 2].push_back(sel[i]);
            std::erase_if(blocks_,
                          [](const std::vector<FixtureId>& v) { return v.empty(); });
            break;
        }
        case Partition::Halves: {
            std::size_t half = (sel.size() + 1) / 2;
            blocks_.push_back({sel.begin(), sel.begin() + static_cast<long>(half)});
            if (half < sel.size())
                blocks_.push_back({sel.begin() + static_cast<long>(half), sel.end()});
            break;
        }
    }
    if (!blocks_.empty()) activeBlock_ = 0;
}
void SelectionGrid::clearPartition() {
    blocks_.clear();
    activeBlock_.reset();
}
std::vector<FixtureId> SelectionGrid::activeBlockIds() const {
    if (!activeBlock_ || *activeBlock_ >= blocks_.size()) return {};
    return blocks_[*activeBlock_];
}
std::vector<FixtureId> SelectionGrid::nextBlock(bool forward) {
    if (blocks_.empty()) return {};
    std::size_t current = activeBlock_.value_or(0);
    std::size_t next = forward
                           ? (current + 1) % blocks_.size()
                           : (current + blocks_.size() - 1) % blocks_.size();
    activeBlock_ = next;
    return blocks_[next];
}
bool SelectionGrid::setActiveBlock(std::size_t index) {
    if (index >= blocks_.size()) return false;
    activeBlock_ = index;
    return true;
}
bool SelectionGrid::commitActiveBlock() {
    std::vector<FixtureId> ids = activeBlockIds();
    if (ids.empty()) return false;
    select(ids, RecallMode::Replace);
    return true;
}

// ---- desk interop / state
void SelectionGrid::applyTo(Selection& selection) const {
    selection.set(selection_);
}
void SelectionGrid::applyToDesk(prog2::ProgrammerDesk& desk) const {
    prog2::Programmer& prog = desk.activeProgrammer();
    if (prog.selection().ids() == selection_) return;
    prog2::ProgrammerState state = prog.state();
    state.selection.set(selection_);
    prog.restore(std::move(state));  // one undo step
}
void SelectionGrid::captureFromDesk(const prog2::ProgrammerDesk& desk) {
    setSelectionRaw(desk.activeProgrammer().selection().ids());
}
void SelectionGrid::setState(std::map<FixtureId, GridCell> cells,
                             std::vector<FixtureId> selection, GridCell cursor) {
    cells_.clear();
    std::set<GridCell> taken;
    for (const auto& [id, cell] : cells)
        if (prog2::validFixture(id) && taken.insert(cell).second)
            cells_[id] = cell;
    selection_ = dedupeValid(selection);
    cursor_ = cursor;
    anchor_.reset();
    undo_.clear();
    redo_.clear();
    blocks_.clear();
    activeBlock_.reset();
}

// ------------------------------------------------------------------ facade
PresetPoolView& Prog4Desk::poolView(const std::string& pool) {
    std::string key = lowerTrim(pool);
    auto it = views_.find(key);
    if (it == views_.end())
        it = views_.emplace(key, PresetPoolView(trim(pool), PoolLayout{})).first;
    return it->second;
}
const PresetPoolView* Prog4Desk::findPoolView(const std::string& pool) const {
    auto it = views_.find(lowerTrim(pool));
    return it == views_.end() ? nullptr : &it->second;
}
BatchReport Prog4Desk::storePreset(const std::string& pool, int slot,
                                   const prog3::PresetStoreOptions& options) {
    auto report = prog3.storePreset(pool, slot, options);
    if (!report.ok) return fail(report.message);
    poolView(pool).goToSlot(slot);
    return okReport(1);
}
prog3::PresetRecallReport Prog4Desk::recallPreset(
    const std::string& pool, int slot,
    const prog3::PresetRecallOptions& options) {
    auto report = prog3.recallPreset(pool, slot, options);
    if (report.ok) {
        presetMeta.recordUse(pool, slot, ++tick_);
        PresetPoolView& view = poolView(pool);
        view.noteRecalled(slot);
        view.goToSlot(slot);
    }
    return report;
}
BatchReport Prog4Desk::deletePreset(const std::string& pool, int slot,
                                    bool force) {
    return deletePresetGuarded(prog3.presets, pool, slot, &presetRefs,
                               &presetMeta, force);
}
BatchReport Prog4Desk::movePreset(const std::string& fromPool, int fromSlot,
                                  const std::string& toPool, int toSlot,
                                  bool overwrite) {
    return movePresetTracked(prog3.presets, fromPool, fromSlot, toPool, toSlot,
                             &presetRefs, &presetMeta, overwrite);
}
BatchReport Prog4Desk::copyPreset(const std::string& fromPool, int fromSlot,
                                  const std::string& toPool, int toSlot,
                                  bool overwrite) {
    return copyPresetTracked(prog3.presets, fromPool, fromSlot, toPool, toSlot,
                             &presetMeta, overwrite);
}
BatchReport Prog4Desk::compactPool(const std::string& pool, int startSlot) {
    BatchReport r = prog4::compactPool(prog3.presets, pool, startSlot,
                                       &presetRefs, &presetMeta);
    if (r.ok)
        if (PresetPoolView* view = const_cast<PresetPoolView*>(findPoolView(pool))) {
            auto it = r.remap.find(view->cursorSlot());
            if (it != r.remap.end()) view->goToSlot(it->second);
            if (view->lastRecalled()) {
                auto lit = r.remap.find(*view->lastRecalled());
                if (lit != r.remap.end()) view->noteRecalled(lit->second);
                else view->clearLastRecalled();
            }
        }
    return r;
}
BatchReport Prog4Desk::sortPoolByName(const std::string& pool, int startSlot) {
    BatchReport r = prog4::sortPoolByName(prog3.presets, pool, startSlot,
                                          &presetRefs, &presetMeta);
    if (r.ok)
        if (PresetPoolView* view = const_cast<PresetPoolView*>(findPoolView(pool))) {
            auto it = r.remap.find(view->cursorSlot());
            if (it != r.remap.end()) view->goToSlot(it->second);
            if (view->lastRecalled()) {
                auto lit = r.remap.find(*view->lastRecalled());
                if (lit != r.remap.end()) view->noteRecalled(lit->second);
                else view->clearLastRecalled();
            }
        }
    return r;
}
namespace {
void applySelectionToDesk(prog2::ProgrammerDesk& desk,
                          const std::vector<FixtureId>& ids, RecallMode mode) {
    prog2::Programmer& prog = desk.activeProgrammer();
    std::vector<FixtureId> current = prog.selection().ids();
    std::vector<FixtureId> next;
    switch (mode) {
        case RecallMode::Replace: next = ids; break;
        case RecallMode::Add: next = prog2::unionOrdered(current, ids); break;
        case RecallMode::Remove:
            next = prog2::differenceOrdered(current, ids);
            break;
        case RecallMode::Intersect:
            next = prog2::intersectOrdered(current, ids);
            break;
    }
    if (next == current) return;
    prog2::ProgrammerState state = prog.state();
    state.selection.set(next);
    prog.restore(std::move(state));  // one undo step, blind-aware
}
} // namespace
bool Prog4Desk::recallGroup(int id, RecallMode mode) {
    if (!groups.find(id)) return false;
    applySelectionToDesk(prog3.desk, groups.flatten(id), mode);
    grid.captureFromDesk(prog3.desk);
    return true;
}
bool Prog4Desk::recallGroupExpression(const std::string& expression,
                                      RecallMode mode, std::string* error) {
    auto ids = evaluateGroupExpression(groups, expression, error);
    if (!ids) return false;
    applySelectionToDesk(prog3.desk, *ids, mode);
    grid.captureFromDesk(prog3.desk);
    return true;
}
void Prog4Desk::applyGridSelection() { grid.applyToDesk(prog3.desk); }
void Prog4Desk::captureGridSelection() { grid.captureFromDesk(prog3.desk); }
ResolvedMap Prog4Desk::resolve(const ValueMap& base, bool previewBlind) const {
    ResolvedMap resolved = prog3.resolve(base, previewBlind);
    groups.applyMasters(resolved);
    // Park always wins, including over group masters.
    prog2::overlay(resolved, prog3.desk.park.values(),
                   prog2::ValueLayer::Park, "park");
    return resolved;
}

// -------------------------------------------------------------- persistence
namespace {
struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string str;
    std::vector<Json> array;
    std::map<std::string, Json> object;
    static Json makeBool(bool b) { Json j; j.type = Type::Bool; j.boolean = b; return j; }
    static Json makeNumber(double n) { Json j; j.type = Type::Number; j.number = n; return j; }
    static Json makeString(std::string s) {
        Json j; j.type = Type::String; j.str = std::move(s); return j;
    }
    static Json makeArray(std::vector<Json> a = {}) {
        Json j; j.type = Type::Array; j.array = std::move(a); return j;
    }
    static Json makeObject(std::map<std::string, Json> o = {}) {
        Json j; j.type = Type::Object; j.object = std::move(o); return j;
    }
    [[nodiscard]] const Json* find(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        auto it = object.find(key);
        return it == object.end() ? nullptr : &it->second;
    }
    [[nodiscard]] double num(double fallback = 0.0) const {
        return type == Type::Number ? number : fallback;
    }
    [[nodiscard]] int integer(int fallback = 0) const {
        return type == Type::Number ? static_cast<int>(number) : fallback;
    }
    [[nodiscard]] bool flag(bool fallback = false) const {
        return type == Type::Bool ? boolean : fallback;
    }
    [[nodiscard]] std::string text(const std::string& fallback = "") const {
        return type == Type::String ? str : fallback;
    }
};
struct JsonParser {
    std::string_view s;
    std::size_t pos = 0;
    bool ok = true;
    void ws() {
        while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos])))
            ++pos;
    }
    bool consume(char c) {
        ws();
        if (pos < s.size() && s[pos] == c) { ++pos; return true; }
        return false;
    }
    Json parseValue() {
        ws();
        if (pos >= s.size()) { ok = false; return {}; }
        char c = s[pos];
        if (c == '{') {
            ++pos;
            Json out = Json::makeObject();
            if (consume('}')) return out;
            while (true) {
                Json key = parseValue();
                if (!ok || key.type != Json::Type::String || !consume(':')) {
                    ok = false;
                    return {};
                }
                out.object[key.str] = parseValue();
                if (!ok) return {};
                if (consume('}')) return out;
                if (!consume(',')) { ok = false; return {}; }
            }
        }
        if (c == '[') {
            ++pos;
            Json out = Json::makeArray();
            if (consume(']')) return out;
            while (true) {
                out.array.push_back(parseValue());
                if (!ok) return {};
                if (consume(']')) return out;
                if (!consume(',')) { ok = false; return {}; }
            }
        }
        if (c == '"') {
            ++pos;
            std::string out;
            while (pos < s.size() && s[pos] != '"') {
                if (s[pos] == '\\' && pos + 1 < s.size()) {
                    char e = s[++pos];
                    switch (e) {
                        case 'n': out += '\n'; break;
                        case 't': out += '\t'; break;
                        case 'r': out += '\r'; break;
                        case 'u': {
                            if (pos + 4 >= s.size()) { ok = false; return {}; }
                            unsigned code = 0;
                            for (int i = 0; i < 4; ++i) {
                                char h = s[++pos];
                                code *= 16;
                                if (h >= '0' && h <= '9') code += h - '0';
                                else if (h >= 'a' && h <= 'f') code += h - 'a' + 10;
                                else if (h >= 'A' && h <= 'F') code += h - 'A' + 10;
                                else { ok = false; return {}; }
                            }
                            if (code < 0x80) {
                                out += static_cast<char>(code);
                            } else if (code < 0x800) {
                                out += static_cast<char>(0xC0 | (code >> 6));
                                out += static_cast<char>(0x80 | (code & 0x3F));
                            } else {
                                out += static_cast<char>(0xE0 | (code >> 12));
                                out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                                out += static_cast<char>(0x80 | (code & 0x3F));
                            }
                            break;
                        }
                        default: out += e; break;
                    }
                    ++pos;
                } else {
                    out += s[pos++];
                }
            }
            if (pos >= s.size()) { ok = false; return {}; }
            ++pos;  // closing quote
            return Json::makeString(std::move(out));
        }
        if (s.substr(pos, 4) == "true") { pos += 4; return Json::makeBool(true); }
        if (s.substr(pos, 5) == "false") { pos += 5; return Json::makeBool(false); }
        if (s.substr(pos, 4) == "null") { pos += 4; return {}; }
        const char* begin = s.data() + pos;
        char* end = nullptr;
        double value = std::strtod(begin, &end);
        if (end == begin) { ok = false; return {}; }
        pos += static_cast<std::size_t>(end - begin);
        return Json::makeNumber(value);
    }
};
std::optional<Json> parseJson(const std::string& text) {
    JsonParser parser{text, 0, true};
    Json value = parser.parseValue();
    parser.ws();
    if (!parser.ok || parser.pos != text.size()) return std::nullopt;
    return value;
}
std::string escapeJson(const std::string& s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out + "\"";
}
std::string dumpJson(const Json& j) {
    switch (j.type) {
        case Json::Type::Null: return "null";
        case Json::Type::Bool: return j.boolean ? "true" : "false";
        case Json::Type::Number: {
            if (std::isfinite(j.number) &&
                j.number == std::floor(j.number) &&
                std::abs(j.number) < 9e15)
                return std::to_string(static_cast<long long>(j.number));
            char buf[40];
            std::snprintf(buf, sizeof(buf), "%.17g", j.number);
            return buf;
        }
        case Json::Type::String: return escapeJson(j.str);
        case Json::Type::Array: {
            std::string out = "[";
            for (std::size_t i = 0; i < j.array.size(); ++i) {
                if (i) out += ",";
                out += dumpJson(j.array[i]);
            }
            return out + "]";
        }
        case Json::Type::Object: {
            std::string out = "{";
            bool first = true;
            for (const auto& [key, value] : j.object) {
                if (!first) out += ",";
                first = false;
                out += escapeJson(key) + ":" + dumpJson(value);
            }
            return out + "}";
        }
    }
    return "null";
}
Json intsJson(const std::vector<int>& values) {
    Json out = Json::makeArray();
    for (int v : values) out.array.push_back(Json::makeNumber(v));
    return out;
}
std::vector<int> intsFrom(const Json* j) {
    std::vector<int> out;
    if (j && j->type == Json::Type::Array)
        for (const Json& v : j->array) out.push_back(v.integer());
    return out;
}
Json smartToJson(const SmartRule& rule) {
    Json children = Json::makeArray();
    for (const SmartRule& child : rule.children)
        children.array.push_back(smartToJson(child));
    return Json::makeObject({
        {"kind", Json::makeNumber(static_cast<int>(rule.kind))},
        {"text", Json::makeString(rule.text)},
        {"lo", Json::makeNumber(rule.lo)},
        {"hi", Json::makeNumber(rule.hi)},
        {"universe", Json::makeNumber(rule.universe)},
        {"xMin", Json::makeNumber(rule.xMin)},
        {"xMax", Json::makeNumber(rule.xMax)},
        {"yMin", Json::makeNumber(rule.yMin)},
        {"yMax", Json::makeNumber(rule.yMax)},
        {"children", std::move(children)},
    });
}
bool smartFromJson(const Json& j, SmartRule& rule, int depth = 0) {
    if (j.type != Json::Type::Object || depth > 32) return false;
    int kind = j.find("kind") ? j.find("kind")->integer(-1) : -1;
    if (kind < 0 || kind > static_cast<int>(SmartRule::Kind::Not)) return false;
    rule.kind = static_cast<SmartRule::Kind>(kind);
    rule.text = j.find("text") ? j.find("text")->text() : "";
    rule.lo = j.find("lo") ? j.find("lo")->integer() : 0;
    rule.hi = j.find("hi") ? j.find("hi")->integer() : 0;
    rule.universe = j.find("universe") ? j.find("universe")->integer(1) : 1;
    rule.xMin = j.find("xMin") ? j.find("xMin")->num() : 0;
    rule.xMax = j.find("xMax") ? j.find("xMax")->num() : 0;
    rule.yMin = j.find("yMin") ? j.find("yMin")->num() : 0;
    rule.yMax = j.find("yMax") ? j.find("yMax")->num() : 0;
    rule.children.clear();
    if (const Json* children = j.find("children")) {
        if (children->type != Json::Type::Array) return false;
        for (const Json& child : children->array) {
            SmartRule sub;
            if (!smartFromJson(child, sub, depth + 1)) return false;
            rule.children.push_back(std::move(sub));
        }
    }
    return true;
}
} // namespace

std::string Prog4Desk::toJson() const {
    Json root = Json::makeObject();
    root.object["version"] = Json::makeNumber(4);
    root.object["tick"] = Json::makeNumber(static_cast<double>(tick_));
    if (auto prog3Json = parseJson(prog3.toJson()))
        root.object["prog3"] = *prog3Json;

    Json catalog = Json::makeArray();
    for (const FixtureInfo& info : groups.catalog()) {
        Json tags = Json::makeArray();
        for (const std::string& tag : info.tags)
            tags.array.push_back(Json::makeString(tag));
        catalog.array.push_back(Json::makeObject({
            {"id", Json::makeNumber(info.id)},
            {"name", Json::makeString(info.name)},
            {"type", Json::makeString(info.type)},
            {"tags", std::move(tags)},
            {"universe", Json::makeNumber(info.universe)},
            {"address", Json::makeNumber(info.address)},
            {"x", Json::makeNumber(info.x)},
            {"y", Json::makeNumber(info.y)},
            {"z", Json::makeNumber(info.z)},
        }));
    }
    Json groupList = Json::makeArray();
    for (const auto& [id, group] : groups.groups()) {
        (void)id;
        Json entry = Json::makeObject({
            {"id", Json::makeNumber(group.id)},
            {"name", Json::makeString(group.name)},
            {"fixtures", intsJson(group.fixtures)},
            {"childGroups", intsJson(group.childGroups)},
            {"tag", Json::makeString(group.tag)},
            {"color", Json::makeString(group.color)},
            {"icon", Json::makeString(group.icon)},
            {"notes", Json::makeString(group.notes)},
            {"order", Json::makeNumber(group.order)},
            {"frozen", Json::makeBool(group.frozen)},
            {"hidden", Json::makeBool(group.hidden)},
            {"masterEnabled", Json::makeBool(group.masterEnabled)},
            {"masterMode", Json::makeString(masterModeName(group.masterMode))},
            {"masterLevel", Json::makeNumber(group.masterLevel)},
            {"flash", Json::makeBool(group.flash)},
        });
        if (group.smart) entry.object["smart"] = smartToJson(*group.smart);
        groupList.array.push_back(std::move(entry));
    }
    root.object["groups"] = Json::makeObject({
        {"catalog", std::move(catalog)},
        {"list", std::move(groupList)},
    });

    Json cells = Json::makeArray();
    for (const auto& [id, cell] : grid.cells())
        cells.array.push_back(Json::makeArray({Json::makeNumber(id),
                                               Json::makeNumber(cell.row),
                                               Json::makeNumber(cell.col)}));
    root.object["grid"] = Json::makeObject({
        {"cells", std::move(cells)},
        {"selection", intsJson(grid.selection())},
        {"cursor", Json::makeArray({Json::makeNumber(grid.cursor().row),
                                    Json::makeNumber(grid.cursor().col)})},
    });

    Json meta = Json::makeArray();
    for (const auto& [key, m] : presetMeta.entries())
        meta.array.push_back(Json::makeObject({
            {"pool", Json::makeString(key.first)},
            {"slot", Json::makeNumber(key.second)},
            {"color", Json::makeString(m.color)},
            {"notes", Json::makeString(m.notes)},
            {"pinned", Json::makeBool(m.pinned)},
            {"useCount", Json::makeNumber(static_cast<double>(m.useCount))},
            {"lastUsedTick",
             Json::makeNumber(static_cast<double>(m.lastUsedTick))},
        }));
    root.object["presetMeta"] = std::move(meta);

    Json refs = Json::makeArray();
    for (const PresetRef& ref : presetRefs.list())
        refs.array.push_back(Json::makeObject({
            {"ownerKind", Json::makeString(ref.ownerKind)},
            {"ownerId", Json::makeString(ref.ownerId)},
            {"pool", Json::makeString(ref.pool)},
            {"slot", Json::makeNumber(ref.slot)},
            {"label", Json::makeString(ref.label)},
        }));
    root.object["presetRefs"] = std::move(refs);

    Json views = Json::makeObject();
    for (const auto& [key, view] : views_)
        views.object[key] = Json::makeObject({
            {"pool", Json::makeString(view.pool)},
            {"columns", Json::makeNumber(view.layout.columns)},
            {"rowsPerPage", Json::makeNumber(view.layout.rowsPerPage)},
            {"wrapCursor", Json::makeBool(view.layout.wrapCursor)},
            {"cursor", Json::makeNumber(view.cursorSlot())},
            {"lastRecalled", view.lastRecalled()
                                 ? Json::makeNumber(*view.lastRecalled())
                                 : Json{}},
        });
    root.object["poolViews"] = std::move(views);
    return dumpJson(root);
}

bool Prog4Desk::fromJson(const std::string& json, std::string* error) {
    auto parsed = parseJson(json);
    auto failWith = [&](std::string message) {
        if (error) *error = std::move(message);
        return false;
    };
    if (!parsed || parsed->type != Json::Type::Object)
        return failWith("malformed JSON");
    const Json& root = *parsed;
    Prog4Desk next;
    const Json* prog3Json = root.find("prog3");
    if (!prog3Json) return failWith("missing prog3 state");
    std::string prog3Error;
    if (!next.prog3.fromJson(dumpJson(*prog3Json), &prog3Error))
        return failWith("prog3 state: " + prog3Error);
    next.tick_ = static_cast<std::uint64_t>(
        root.find("tick") ? std::max(0.0, root.find("tick")->num()) : 0.0);

    if (const Json* groupsJson = root.find("groups")) {
        if (groupsJson->type != Json::Type::Object)
            return failWith("groups must be an object");
        std::vector<FixtureInfo> catalog;
        if (const Json* catalogJson = groupsJson->find("catalog")) {
            if (catalogJson->type != Json::Type::Array)
                return failWith("catalog must be an array");
            for (const Json& entry : catalogJson->array) {
                FixtureInfo info;
                info.id = entry.find("id") ? entry.find("id")->integer() : 0;
                info.name = entry.find("name") ? entry.find("name")->text() : "";
                info.type = entry.find("type") ? entry.find("type")->text() : "";
                if (const Json* tags = entry.find("tags"))
                    if (tags->type == Json::Type::Array)
                        for (const Json& tag : tags->array)
                            info.tags.insert(tag.text());
                info.universe =
                    entry.find("universe") ? entry.find("universe")->integer(1) : 1;
                info.address =
                    entry.find("address") ? entry.find("address")->integer(1) : 1;
                info.x = entry.find("x") ? entry.find("x")->num() : 0;
                info.y = entry.find("y") ? entry.find("y")->num() : 0;
                info.z = entry.find("z") ? entry.find("z")->num() : 0;
                catalog.push_back(std::move(info));
            }
        }
        next.groups.setCatalog(std::move(catalog));
        if (const Json* list = groupsJson->find("list")) {
            if (list->type != Json::Type::Array)
                return failWith("group list must be an array");
            for (const Json& entry : list->array) {
                ExtGroup group;
                group.id = entry.find("id") ? entry.find("id")->integer() : 0;
                group.name = entry.find("name") ? entry.find("name")->text() : "";
                group.fixtures = intsFrom(entry.find("fixtures"));
                group.childGroups = intsFrom(entry.find("childGroups"));
                group.tag = entry.find("tag") ? entry.find("tag")->text() : "";
                group.color =
                    entry.find("color") ? entry.find("color")->text() : "";
                group.icon = entry.find("icon") ? entry.find("icon")->text() : "";
                group.notes =
                    entry.find("notes") ? entry.find("notes")->text() : "";
                group.order = entry.find("order") ? entry.find("order")->integer() : 0;
                group.frozen =
                    entry.find("frozen") ? entry.find("frozen")->flag() : false;
                group.hidden =
                    entry.find("hidden") ? entry.find("hidden")->flag() : false;
                group.masterEnabled = entry.find("masterEnabled")
                                          ? entry.find("masterEnabled")->flag()
                                          : false;
                group.masterMode =
                    masterModeFromName(entry.find("masterMode")
                                           ? entry.find("masterMode")->text()
                                           : "scale")
                        .value_or(MasterMode::Scale);
                group.masterLevel = entry.find("masterLevel")
                                        ? entry.find("masterLevel")->num(1.0)
                                        : 1.0;
                group.flash =
                    entry.find("flash") ? entry.find("flash")->flag() : false;
                if (const Json* smart = entry.find("smart")) {
                    SmartRule rule;
                    if (!smartFromJson(*smart, rule))
                        return failWith("malformed smart rule");
                    group.smart = std::move(rule);
                }
                if (!next.groups.add(std::move(group), true, true))
                    return failWith("invalid or duplicate group in JSON");
            }
        }
    }

    if (const Json* gridJson = root.find("grid")) {
        if (gridJson->type != Json::Type::Object)
            return failWith("grid must be an object");
        std::map<FixtureId, GridCell> cells;
        if (const Json* cellsJson = gridJson->find("cells")) {
            if (cellsJson->type != Json::Type::Array)
                return failWith("grid cells must be an array");
            for (const Json& entry : cellsJson->array) {
                if (entry.type != Json::Type::Array || entry.array.size() != 3)
                    return failWith("grid cell must be [id,row,col]");
                cells[entry.array[0].integer()] = {entry.array[1].integer(),
                                                   entry.array[2].integer()};
            }
        }
        GridCell cursor{0, 0};
        if (const Json* cursorJson = gridJson->find("cursor"))
            if (cursorJson->type == Json::Type::Array &&
                cursorJson->array.size() == 2)
                cursor = {cursorJson->array[0].integer(),
                          cursorJson->array[1].integer()};
        next.grid.setState(std::move(cells),
                           intsFrom(gridJson->find("selection")), cursor);
    }

    if (const Json* metaJson = root.find("presetMeta")) {
        if (metaJson->type != Json::Type::Array)
            return failWith("presetMeta must be an array");
        for (const Json& entry : metaJson->array) {
            PresetMeta meta;
            meta.color = entry.find("color") ? entry.find("color")->text() : "";
            meta.notes = entry.find("notes") ? entry.find("notes")->text() : "";
            meta.pinned = entry.find("pinned") ? entry.find("pinned")->flag() : false;
            meta.useCount = static_cast<std::uint64_t>(
                entry.find("useCount") ? std::max(0.0, entry.find("useCount")->num()) : 0.0);
            meta.lastUsedTick = static_cast<std::uint64_t>(
                entry.find("lastUsedTick")
                    ? std::max(0.0, entry.find("lastUsedTick")->num())
                    : 0.0);
            next.presetMeta.set(entry.find("pool") ? entry.find("pool")->text() : "",
                                entry.find("slot") ? entry.find("slot")->integer() : 0,
                                std::move(meta));
        }
    }
    if (const Json* refsJson = root.find("presetRefs")) {
        if (refsJson->type != Json::Type::Array)
            return failWith("presetRefs must be an array");
        for (const Json& entry : refsJson->array) {
            PresetRef ref;
            ref.ownerKind =
                entry.find("ownerKind") ? entry.find("ownerKind")->text() : "";
            ref.ownerId = entry.find("ownerId") ? entry.find("ownerId")->text() : "";
            ref.pool = entry.find("pool") ? entry.find("pool")->text() : "";
            ref.slot = entry.find("slot") ? entry.find("slot")->integer() : 0;
            ref.label = entry.find("label") ? entry.find("label")->text() : "";
            if (!next.presetRefs.add(std::move(ref)))
                return failWith("invalid preset reference in JSON");
        }
    }
    if (const Json* viewsJson = root.find("poolViews")) {
        if (viewsJson->type != Json::Type::Object)
            return failWith("poolViews must be an object");
        for (const auto& [key, entry] : viewsJson->object) {
            std::string pool = entry.find("pool") ? entry.find("pool")->text() : key;
            PoolLayout layout;
            layout.columns =
                entry.find("columns") ? entry.find("columns")->integer(10) : 10;
            layout.rowsPerPage = entry.find("rowsPerPage")
                                     ? entry.find("rowsPerPage")->integer(10)
                                     : 10;
            layout.wrapCursor = entry.find("wrapCursor")
                                    ? entry.find("wrapCursor")->flag(true)
                                    : true;
            PresetPoolView& view = next.poolView(pool);
            view.layout = layout.sanitised();
            view.goToSlot(entry.find("cursor") ? entry.find("cursor")->integer(1) : 1);
            if (const Json* last = entry.find("lastRecalled"))
                if (last->type == Json::Type::Number)
                    view.noteRecalled(last->integer());
        }
    }

    *this = std::move(next);
    return true;
}

} // namespace lumen::prog4

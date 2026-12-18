#include "lumen/core16/universe_packer.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <initializer_list>
#include <map>
#include <numeric>
#include <set>
#include <stdexcept>

namespace lumen::core16 {
namespace {
namespace json = core::json;

[[noreturn]] void fail(const std::string& msg) {
    throw std::invalid_argument("UniversePacker: " + msg);
}

void validateOptions(const PackOptions& o) {
    if (o.capacity < 16 || o.capacity > 4096)
        fail("capacity must be 16..4096");
    if (o.maxBins < 1 || o.maxBins > 1024) fail("maxBins must be 1..1024");
    int prevEnd = 0;
    for (const auto& [begin, end] : o.reserved) {
        if (begin < prevEnd || begin >= end || end > o.capacity)
            fail("reserved ranges must be sorted, non-overlapping, "
                 "non-empty and inside capacity");
        prevEnd = end;
    }
}
int usablePerBin(const PackOptions& o) {
    int reserved = 0;
    for (const auto& [begin, end] : o.reserved) reserved += end - begin;
    return o.capacity - reserved;
}
// Free intervals of a fresh bin: capacity minus reserved ranges.
std::vector<std::pair<int, int>> freshIntervals(const PackOptions& o) {
    std::vector<std::pair<int, int>> out;
    int cursor = 0;
    for (const auto& [begin, end] : o.reserved) {
        if (begin > cursor) out.emplace_back(cursor, begin);
        cursor = end;
    }
    if (cursor < o.capacity) out.emplace_back(cursor, o.capacity);
    return out;
}
int alignUp(int x, int alignment) {
    return (x + alignment - 1) / alignment * alignment;
}
bool fitsSomewhere(const PackItem& item, const PackOptions& o) {
    for (const auto& [begin, end] : freshIntervals(o))
        if (alignUp(begin, item.alignment) + item.footprint <= end)
            return true;
    return false;
}
void validateItems(const std::vector<PackItem>& items,
                   const PackOptions& o) {
    validateOptions(o);
    if (items.size() > UniversePacker::kMaxItems) fail("too many items");
    std::set<std::string> ids;
    for (const auto& item : items) {
        if (item.id.empty() ||
            item.id.size() > UniversePacker::kMaxIdBytes)
            fail("item id must be 1..256 bytes");
        if (!ids.insert(item.id).second)
            fail("duplicate item id '" + item.id + "'");
        if (item.footprint < 1 || item.footprint > o.capacity)
            fail("footprint of '" + item.id + "' must be 1..capacity");
        if (item.alignment < 1 || item.alignment > 512 ||
            (item.alignment & (item.alignment - 1)) != 0)
            fail("alignment of '" + item.id +
                 "' must be a power of two 1..512");
        if (!fitsSomewhere(item, o))
            fail("item '" + item.id +
                 "' fits in no free interval of an empty universe "
                 "(footprint/alignment/reserved)");
    }
}
int lowerBoundUnchecked(const std::vector<PackItem>& items,
                        const PackOptions& o) {
    if (items.empty()) return 0;
    std::int64_t total = 0;
    int big = 0;  // items that cannot share with another big item
    const int usable = usablePerBin(o);
    for (const auto& item : items) {
        total += item.footprint;
        if (item.footprint * 2 > usable) ++big;
    }
    const int byCapacity =
        static_cast<int>((total + usable - 1) / usable);
    return std::max({1, byCapacity, big});
}
PackResult finishResult(const std::vector<PackItem>& items,
                        const PackOptions& o,
                        std::vector<Placement> placements, bool optimal,
                        std::string method) {
    PackResult r;
    r.placements = std::move(placements);
    r.capacity = o.capacity;
    r.reserved = o.reserved;
    r.lowerBoundBins = lowerBoundUnchecked(items, o);
    r.method = std::move(method);
    int used = 0;
    for (const auto& p : r.placements) used = std::max(used, p.bin + 1);
    r.binsUsed = used;
    r.optimal = optimal || r.binsUsed == r.lowerBoundBins;
    std::int64_t footprints = 0;
    for (const auto& item : items) footprints += item.footprint;
    r.wasteChannels =
        static_cast<std::int64_t>(used) * usablePerBin(o) - footprints;
    return r;
}
// Order: footprint descending, alignment descending, id ascending
// (fully deterministic regardless of input order for equal items).
std::vector<std::size_t> sortedOrder(const std::vector<PackItem>& items) {
    std::vector<std::size_t> order(items.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        if (items[a].footprint != items[b].footprint)
            return items[a].footprint > items[b].footprint;
        if (items[a].alignment != items[b].alignment)
            return items[a].alignment > items[b].alignment;
        return items[a].id < items[b].id;
    });
    return order;
}

PackResult heuristicUnchecked(const std::vector<PackItem>& items,
                              const PackOptions& o) {
    std::vector<Placement> placements(items.size());
    // Per-bin free intervals, kept sorted by begin.
    std::vector<std::vector<std::pair<int, int>>> bins;
    std::vector<int> binLargest;  // largest free interval per bin
    for (const std::size_t idx : sortedOrder(items)) {
        const PackItem& item = items[idx];
        int bestBin = -1, bestOffset = -1;
        std::size_t bestInterval = 0;
        int bestLeftover = 0;
        for (std::size_t b = 0; b < bins.size(); ++b) {
            if (binLargest[b] < item.footprint) continue;
            for (std::size_t i = 0; i < bins[b].size(); ++i) {
                const auto [begin, end] = bins[b][i];
                const int offset = alignUp(begin, item.alignment);
                if (offset + item.footprint > end) continue;
                // Best fit: minimise total leftover of the interval
                // (prefix alignment gap + suffix), tie-break by
                // bin then offset for determinism.
                const int leftover = (end - begin) - item.footprint;
                if (bestBin < 0 || leftover < bestLeftover ||
                    (leftover == bestLeftover &&
                     (static_cast<int>(b) < bestBin ||
                      (static_cast<int>(b) == bestBin &&
                       offset < bestOffset)))) {
                    bestBin = static_cast<int>(b);
                    bestOffset = offset;
                    bestInterval = i;
                    bestLeftover = leftover;
                }
            }
        }
        if (bestBin < 0) {
            bins.push_back(freshIntervals(o));
            binLargest.push_back(0);
            for (const auto& [fb, fe] : bins.back())
                binLargest.back() = std::max(binLargest.back(), fe - fb);
            bestBin = static_cast<int>(bins.size()) - 1;
            // First interval that fits (validated to exist).
            for (std::size_t i = 0; i < bins.back().size(); ++i) {
                const auto [begin, end] = bins.back()[i];
                const int offset = alignUp(begin, item.alignment);
                if (offset + item.footprint <= end) {
                    bestOffset = offset;
                    bestInterval = i;
                    break;
                }
            }
        }
        auto& intervals = bins[static_cast<std::size_t>(bestBin)];
        const auto [begin, end] = intervals[bestInterval];
        intervals.erase(intervals.begin() +
                        static_cast<std::ptrdiff_t>(bestInterval));
        std::size_t insertAt = bestInterval;
        if (bestOffset > begin)
            intervals.insert(intervals.begin() +
                                 static_cast<std::ptrdiff_t>(insertAt++),
                             {begin, bestOffset});
        if (bestOffset + item.footprint < end)
            intervals.insert(intervals.begin() +
                                 static_cast<std::ptrdiff_t>(insertAt),
                             {bestOffset + item.footprint, end});
        int largest = 0;
        for (const auto& [fb, fe] : intervals)
            largest = std::max(largest, fe - fb);
        binLargest[static_cast<std::size_t>(bestBin)] = largest;
        placements[idx] = {item.id, bestBin, bestOffset};
    }
    return finishResult(items, o, std::move(placements), false,
                        "best-fit-decreasing");
}

// Exact placement of one bin's items: DFS over candidate aligned
// offsets. Returns offsets parallel to `binItems`, or nullopt.
std::optional<std::vector<int>> placeInBin(
    const std::vector<const PackItem*>& binItems, const PackOptions& o,
    std::uint64_t& nodes) {
    std::vector<int> offsets(binItems.size(), -1);
    std::vector<std::pair<int, int>> occupied = o.reserved;
    std::function<bool(std::size_t)> dfs = [&](std::size_t k) -> bool {
        if (k == binItems.size()) return true;
        if (++nodes > UniversePacker::kExactNodeBudget) return false;
        const PackItem& item = *binItems[k];
        for (int offset = 0; offset + item.footprint <= o.capacity;
             offset += item.alignment) {
            bool clash = false;
            for (const auto& [b, e] : occupied)
                if (offset < e && b < offset + item.footprint) {
                    clash = true;
                    break;
                }
            if (clash) continue;
            offsets[k] = offset;
            occupied.emplace_back(offset, offset + item.footprint);
            if (dfs(k + 1)) return true;
            occupied.pop_back();
            offsets[k] = -1;
            if (nodes > UniversePacker::kExactNodeBudget) return false;
        }
        return false;
    };
    if (dfs(0)) return offsets;
    return std::nullopt;
}

struct ExactSolver {
    const std::vector<PackItem>& items;
    const PackOptions& options;
    std::vector<std::size_t> order;
    std::uint64_t nodes = 0;
    bool budgetBlown = false;
    // Feasibility cache keyed by sorted (footprint,alignment) multiset.
    std::map<std::vector<std::pair<int, int>>, bool> binCache;

    bool binFeasible(const std::vector<std::size_t>& binItems) {
        std::vector<std::pair<int, int>> key;
        key.reserve(binItems.size());
        for (const std::size_t i : binItems)
            key.emplace_back(items[i].footprint, items[i].alignment);
        std::sort(key.begin(), key.end());
        const auto it = binCache.find(key);
        if (it != binCache.end()) return it->second;
        std::vector<const PackItem*> ptrs;
        for (const std::size_t i : binItems) ptrs.push_back(&items[i]);
        const bool ok = placeInBin(ptrs, options, nodes).has_value();
        if (nodes > UniversePacker::kExactNodeBudget) budgetBlown = true;
        binCache.emplace(std::move(key), ok);
        return ok;
    }

    // Can all items fit into `binCount` bins? Fills assignment
    // (item index -> bin) on success.
    bool feasible(int binCount, std::vector<int>& assignment) {
        std::vector<std::vector<std::size_t>> bins(
            static_cast<std::size_t>(binCount));
        std::vector<int> binLoad(static_cast<std::size_t>(binCount), 0);
        const int usable = usablePerBin(options);
        std::function<bool(std::size_t)> dfs = [&](std::size_t k) -> bool {
            if (k == order.size()) return true;
            if (++nodes > UniversePacker::kExactNodeBudget) {
                budgetBlown = true;
                return false;
            }
            const std::size_t idx = order[k];
            std::set<std::vector<std::pair<int, int>>> triedSignatures;
            for (int b = 0; b < binCount; ++b) {
                auto& bin = bins[static_cast<std::size_t>(b)];
                if (bin.empty() && b > 0 &&
                    bins[static_cast<std::size_t>(b - 1)].empty())
                    break;  // symmetry: only first empty bin
                if (binLoad[static_cast<std::size_t>(b)] +
                        items[idx].footprint >
                    usable)
                    continue;
                // Symmetry: bins with identical contents are one try.
                std::vector<std::pair<int, int>> sig;
                for (const std::size_t i : bin)
                    sig.emplace_back(items[i].footprint, items[i].alignment);
                std::sort(sig.begin(), sig.end());
                if (!triedSignatures.insert(sig).second) continue;
                bin.push_back(idx);
                binLoad[static_cast<std::size_t>(b)] += items[idx].footprint;
                if (binFeasible(bin)) {
                    assignment[idx] = b;
                    if (dfs(k + 1)) return true;
                    assignment[idx] = -1;
                }
                bin.pop_back();
                binLoad[static_cast<std::size_t>(b)] -= items[idx].footprint;
                if (budgetBlown) return false;
            }
            return false;
        };
        return dfs(0);
    }
};

PackResult exactUnchecked(const std::vector<PackItem>& items,
                          const PackOptions& o) {
    if (items.size() > UniversePacker::kExactMaxItems)
        fail("exact solver capped at 22 items; use pack()/packHeuristic()");
    const int lb = lowerBoundUnchecked(items, o);
    ExactSolver solver{items, o, sortedOrder(items), 0, false, {}};
    for (int binCount = lb; binCount <= o.maxBins; ++binCount) {
        std::vector<int> assignment(items.size(), -1);
        if (solver.feasible(binCount, assignment)) {
            std::vector<Placement> placements(items.size());
            std::uint64_t nodes = solver.nodes;
            for (int b = 0; b < binCount; ++b) {
                std::vector<std::size_t> inBin;
                for (std::size_t i = 0; i < items.size(); ++i)
                    if (assignment[i] == b) inBin.push_back(i);
                if (inBin.empty()) continue;
                std::vector<const PackItem*> ptrs;
                for (const std::size_t i : inBin) ptrs.push_back(&items[i]);
                const auto offsets = placeInBin(ptrs, o, nodes);
                if (!offsets) fail("internal: feasible bin unplaceable");
                for (std::size_t k = 0; k < inBin.size(); ++k)
                    placements[inBin[k]] = {items[inBin[k]].id, b,
                                            (*offsets)[k]};
            }
            // Compact away any empty bin index (cannot happen with
            // the symmetry rule, but keep binsUsed honest anyway).
            std::map<int, int> remap;
            for (auto& p : placements)
                if (!remap.count(p.bin))
                    remap[p.bin] = static_cast<int>(remap.size());
            for (auto& p : placements) p.bin = remap[p.bin];
            return finishResult(items, o, std::move(placements), true,
                                "exact branch-and-bound");
        }
        if (solver.budgetBlown)
            fail("exact solver node budget exceeded; optimality unproven");
    }
    fail("proven: items need more than maxBins=" +
         std::to_string(o.maxBins) + " universes");
}

void strictKeys(const json::Value& v, std::initializer_list<const char*> keys,
                const char* what) {
    if (!v.isObject())
        throw std::invalid_argument(std::string(what) + ": not an object");
    std::set<std::string> seen;
    for (const auto& [k, val] : v.asObject()) {
        (void)val;
        if (!seen.insert(k).second)
            throw std::invalid_argument(std::string(what) +
                                        ": duplicate key '" + k + "'");
        bool known = false;
        for (const char* kk : keys) known |= (k == kk);
        if (!known)
            throw std::invalid_argument(std::string(what) +
                                        ": unknown key '" + k + "'");
    }
}
std::int64_t intField(const json::Value& v, const char* key,
                      const char* what) {
    const auto* f = v.find(key);
    if (!f || !f->isNumber() || !std::isfinite(f->asNumber()) ||
        std::floor(f->asNumber()) != f->asNumber() ||
        std::abs(f->asNumber()) > 9007199254740992.0)
        throw std::invalid_argument(std::string(what) + ": bad " + key);
    return static_cast<std::int64_t>(f->asNumber());
}
std::string stringField(const json::Value& v, const char* key,
                        const char* what) {
    const auto* f = v.find(key);
    if (!f || !f->isString())
        throw std::invalid_argument(std::string(what) + ": bad " + key);
    return f->asString();
}
}  // namespace

int UniversePacker::lowerBound(const std::vector<PackItem>& items,
                               const PackOptions& options) {
    validateItems(items, options);
    return lowerBoundUnchecked(items, options);
}

PackResult UniversePacker::packHeuristic(const std::vector<PackItem>& items,
                                         const PackOptions& options) {
    validateItems(items, options);
    PackResult r = heuristicUnchecked(items, options);
    if (r.binsUsed > options.maxBins)
        fail("heuristic found " + std::to_string(r.binsUsed) +
             " universes > maxBins=" + std::to_string(options.maxBins) +
             " (not a proof that fewer is impossible)");
    return r;
}

PackResult UniversePacker::packExact(const std::vector<PackItem>& items,
                                     const PackOptions& options) {
    validateItems(items, options);
    return exactUnchecked(items, options);
}

PackResult UniversePacker::pack(const std::vector<PackItem>& items,
                                const PackOptions& options) {
    validateItems(items, options);
    if (items.size() <= kExactMaxItems) {
        try {
            return exactUnchecked(items, options);
        } catch (const std::invalid_argument& e) {
            const std::string msg = e.what();
            if (msg.find("node budget") == std::string::npos) throw;
            PackResult r = heuristicUnchecked(items, options);
            r.method = "best-fit-decreasing (exact node budget exceeded; "
                       "optimality unproven)";
            r.optimal = r.binsUsed == r.lowerBoundBins;
            if (r.binsUsed > options.maxBins)
                fail("heuristic found " + std::to_string(r.binsUsed) +
                     " universes > maxBins=" +
                     std::to_string(options.maxBins) +
                     " and exact proof exceeded its node budget");
            return r;
        }
    }
    return packHeuristic(items, options);
}

std::optional<std::string> UniversePacker::verify(
    const std::vector<PackItem>& items, const PackOptions& options,
    const std::vector<Placement>& placements) {
    try {
        validateItems(items, options);
    } catch (const std::invalid_argument& e) {
        return std::string(e.what());
    }
    if (placements.size() != items.size())
        return "placement count != item count";
    std::map<std::string, const PackItem*> byId;
    for (const auto& item : items) byId[item.id] = &item;
    std::set<std::string> placed;
    std::map<int, std::vector<std::pair<int, int>>> perBin;
    for (const auto& p : placements) {
        const auto it = byId.find(p.id);
        if (it == byId.end()) return "unknown item id '" + p.id + "'";
        if (!placed.insert(p.id).second)
            return "item '" + p.id + "' placed twice";
        const PackItem& item = *it->second;
        if (p.bin < 0 || p.bin >= options.maxBins)
            return "item '" + p.id + "' bin out of range";
        if (p.offset < 0 || p.offset + item.footprint > options.capacity)
            return "item '" + p.id + "' outside universe";
        if (p.offset % item.alignment != 0)
            return "item '" + p.id + "' offset not aligned";
        for (const auto& [b, e] : options.reserved)
            if (p.offset < e && b < p.offset + item.footprint)
                return "item '" + p.id + "' overlaps a reserved range";
        perBin[p.bin].emplace_back(p.offset, p.offset + item.footprint);
    }
    for (auto& [bin, ranges] : perBin) {
        std::sort(ranges.begin(), ranges.end());
        for (std::size_t i = 1; i < ranges.size(); ++i)
            if (ranges[i].first < ranges[i - 1].second)
                return "overlap in universe " + std::to_string(bin);
    }
    return std::nullopt;
}

std::string UniversePacker::explain(const PackResult& r) {
    return "Universe pack (" + r.method + "): " +
           std::to_string(r.placements.size()) + " fixtures in " +
           std::to_string(r.binsUsed) + " universes of " +
           std::to_string(r.capacity) + " channels, lower bound " +
           std::to_string(r.lowerBoundBins) + ", gap " +
           std::to_string(r.gap()) + ", waste " +
           std::to_string(r.wasteChannels) + " channels; " +
           (r.optimal ? "optimality proven."
                      : "optimality NOT proven.") +
           " Planning proposal only — nothing transmitted.";
}

core::json::Value UniversePacker::toJson(const std::vector<PackItem>& items,
                                         const PackResult& result) {
    json::Value::Array itemArr;
    for (const auto& item : items) {
        itemArr.push_back(json::Value(json::Value::Object{
            {"id", json::Value(item.id)},
            {"footprint", json::Value(item.footprint)},
            {"alignment", json::Value(item.alignment)},
        }));
    }
    json::Value::Array reservedArr;
    for (const auto& [b, e] : result.reserved) {
        reservedArr.push_back(json::Value(json::Value::Object{
            {"begin", json::Value(b)},
            {"end", json::Value(e)},
        }));
    }
    json::Value::Array placementArr;
    for (const auto& p : result.placements) {
        placementArr.push_back(json::Value(json::Value::Object{
            {"id", json::Value(p.id)},
            {"bin", json::Value(p.bin)},
            {"offset", json::Value(p.offset)},
        }));
    }
    return json::Value(json::Value::Object{
        {"format", json::Value("lumen-core16-pack/1")},
        {"capacity", json::Value(result.capacity)},
        {"reserved", json::Value(std::move(reservedArr))},
        {"items", json::Value(std::move(itemArr))},
        {"placements", json::Value(std::move(placementArr))},
        {"binsUsed", json::Value(result.binsUsed)},
        {"lowerBoundBins", json::Value(result.lowerBoundBins)},
        {"wasteChannels",
         json::Value(static_cast<long long>(result.wasteChannels))},
        {"optimal", json::Value(result.optimal)},
        {"method", json::Value(result.method)},
    });
}

std::pair<std::vector<PackItem>, PackResult> UniversePacker::fromJson(
    const core::json::Value& v) {
    strictKeys(v,
               {"format", "capacity", "reserved", "items", "placements",
                "binsUsed", "lowerBoundBins", "wasteChannels", "optimal",
                "method"},
               "pack");
    if (stringField(v, "format", "pack") != "lumen-core16-pack/1")
        throw std::invalid_argument("pack: bad format");
    PackOptions options;
    options.capacity = static_cast<int>(intField(v, "capacity", "pack"));
    options.maxBins = 1024;
    const auto* reserved = v.find("reserved");
    if (!reserved || !reserved->isArray())
        throw std::invalid_argument("pack: bad reserved");
    for (const auto& rv : reserved->asArray()) {
        strictKeys(rv, {"begin", "end"}, "pack.reserved");
        options.reserved.emplace_back(
            static_cast<int>(intField(rv, "begin", "pack.reserved")),
            static_cast<int>(intField(rv, "end", "pack.reserved")));
    }
    const auto* itemArr = v.find("items");
    if (!itemArr || !itemArr->isArray() ||
        itemArr->asArray().size() > kMaxItems)
        throw std::invalid_argument("pack: bad items");
    std::vector<PackItem> items;
    for (const auto& iv : itemArr->asArray()) {
        strictKeys(iv, {"id", "footprint", "alignment"}, "pack.item");
        items.push_back({stringField(iv, "id", "pack.item"),
                         static_cast<int>(intField(iv, "footprint", "pack.item")),
                         static_cast<int>(intField(iv, "alignment", "pack.item"))});
    }
    validateItems(items, options);  // throws with packer wording
    const auto* placementArr = v.find("placements");
    if (!placementArr || !placementArr->isArray())
        throw std::invalid_argument("pack: bad placements");
    std::vector<Placement> placements;
    for (const auto& pv : placementArr->asArray()) {
        strictKeys(pv, {"id", "bin", "offset"}, "pack.placement");
        placements.push_back(
            {stringField(pv, "id", "pack.placement"),
             static_cast<int>(intField(pv, "bin", "pack.placement")),
             static_cast<int>(intField(pv, "offset", "pack.placement"))});
    }
    if (const auto err = verify(items, options, placements))
        throw std::invalid_argument("pack: placements invalid: " + *err);
    PackResult r = finishResult(items, options, placements, false,
                                stringField(v, "method", "pack"));
    if (r.method.empty() || r.method.size() > 256)
        throw std::invalid_argument("pack: bad method");
    if (intField(v, "binsUsed", "pack") != r.binsUsed ||
        intField(v, "lowerBoundBins", "pack") != r.lowerBoundBins ||
        intField(v, "wasteChannels", "pack") != r.wasteChannels)
        throw std::invalid_argument("pack: stored figures inconsistent");
    const auto* optimal = v.find("optimal");
    if (!optimal || !optimal->isBool())
        throw std::invalid_argument("pack: bad optimal");
    // Optimality cannot be re-proven from JSON: keep it only when
    // the placement meets the lower bound (self-evident proof).
    r.optimal = optimal->asBool() && r.binsUsed == r.lowerBoundBins;
    return {items, r};
}

}  // namespace lumen::core16

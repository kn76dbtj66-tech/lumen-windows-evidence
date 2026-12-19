#include "lumen/core18/roaring_bitmap.hpp"

#include <iterator>
#include <algorithm>
#include <bit>
#include <cmath>
#include <initializer_list>
#include <set>
#include <stdexcept>

namespace lumen::core18 {
namespace {
namespace json = core::json;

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
std::uint64_t countField(const json::Value& v, const char* key,
                         const char* what) {
    const auto* f = v.find(key);
    if (!f || !f->isNumber() || !std::isfinite(f->asNumber()))
        throw std::invalid_argument(std::string(what) + ": bad " + key);
    const double d = f->asNumber();
    if (d < 0 || std::floor(d) != d || d > 9007199254740992.0)
        throw std::invalid_argument(std::string(what) + ": bad " + key);
    return static_cast<std::uint64_t>(d);
}
json::Value num(std::uint64_t x) { return json::Value(static_cast<double>(x)); }
}  // namespace

[[noreturn]] void RoaringBitmap::reject(const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument("roaring: " + msg);
}

RoaringBitmap::Container RoaringBitmap::makeContainer(
    std::vector<std::uint16_t> sortedUnique) {
    Container c;
    c.card = sortedUnique.size();
    if (sortedUnique.size() <= kArrayMax) {
        c.bitmap = false;
        c.array = std::move(sortedUnique);
    } else {
        c.bitmap = true;
        c.words.assign(1024, 0);
        for (std::uint16_t v : sortedUnique)
            c.words[v >> 6] |= (1ULL << (v & 63));
    }
    return c;
}

std::vector<std::uint16_t> RoaringBitmap::containerValues(
    const Container& c) {
    if (!c.bitmap) return c.array;
    std::vector<std::uint16_t> out;
    out.reserve(c.card);
    for (std::size_t w = 0; w < c.words.size(); ++w) {
        std::uint64_t word = c.words[w];
        while (word) {
            const int b = std::countr_zero(word);
            out.push_back(static_cast<std::uint16_t>(w * 64 + b));
            word &= word - 1;
        }
    }
    return out;
}

bool RoaringBitmap::containerContains(const Container& c, std::uint16_t v) {
    if (c.bitmap) return (c.words[v >> 6] >> (v & 63)) & 1ULL;
    return std::binary_search(c.array.begin(), c.array.end(), v);
}

void RoaringBitmap::rebuildCardinality() {
    cardinality_ = 0;
    for (const auto& [hi, c] : containers_) {
        (void)hi;
        cardinality_ += c.card;
    }
}
void RoaringBitmap::finishAlgebraResult() {
    rebuildCardinality();
    stats_ = BitmapStats{};
    stats_.adds = cardinality_;
}

bool RoaringBitmap::add(std::uint32_t value) {
    ++stats_.lookups;
    if (contains(value)) return false;
    if (cardinality_ >= kMaxCardinality) reject("cardinality cap");
    const auto hi = static_cast<std::uint16_t>(value >> 16);
    const auto lo = static_cast<std::uint16_t>(value & 0xFFFF);
    auto it = containers_.find(hi);
    if (it == containers_.end()) {
        containers_.emplace(hi, makeContainer({lo}));
    } else {
        auto vals = containerValues(it->second);
        vals.insert(std::lower_bound(vals.begin(), vals.end(), lo), lo);
        it->second = makeContainer(std::move(vals));
    }
    ++cardinality_;
    ++stats_.adds;
    return true;
}

bool RoaringBitmap::remove(std::uint32_t value) {
    ++stats_.lookups;
    const auto hi = static_cast<std::uint16_t>(value >> 16);
    const auto lo = static_cast<std::uint16_t>(value & 0xFFFF);
    auto it = containers_.find(hi);
    if (it == containers_.end() || !containerContains(it->second, lo))
        return false;
    auto vals = containerValues(it->second);
    vals.erase(std::lower_bound(vals.begin(), vals.end(), lo));
    if (vals.empty())
        containers_.erase(it);
    else
        it->second = makeContainer(std::move(vals));
    --cardinality_;
    ++stats_.removes;
    return true;
}

std::size_t RoaringBitmap::addRange(std::uint32_t lo, std::uint32_t hi) {
    if (lo > hi) reject("inverted range");
    // Count genuinely new values first: cap refusal is atomic.
    const std::uint64_t span = static_cast<std::uint64_t>(hi) - lo + 1;
    const std::size_t already = countInRange(lo, hi);
    const std::uint64_t fresh = span - already;
    if (cardinality_ + fresh > kMaxCardinality)
        reject("cardinality cap (range)");
    // Apply chunk by chunk.
    std::uint32_t cur = lo;
    while (true) {
        const auto chunkHi = static_cast<std::uint16_t>(cur >> 16);
        const std::uint32_t chunkEnd =
            std::min<std::uint64_t>(hi, (static_cast<std::uint64_t>(chunkHi)
                                          << 16) |
                                             0xFFFF);
        auto it = containers_.find(chunkHi);
        std::vector<std::uint16_t> vals =
            it == containers_.end() ? std::vector<std::uint16_t>{}
                                   : containerValues(it->second);
        const auto a = static_cast<std::uint16_t>(cur & 0xFFFF);
        const auto b = static_cast<std::uint16_t>(chunkEnd & 0xFFFF);
        std::vector<std::uint16_t> merged;
        merged.reserve(vals.size() + (b - a + 1));
        std::size_t i = 0;
        for (std::uint32_t v = a; v <= b; ++v) {
            while (i < vals.size() && vals[i] < v) merged.push_back(vals[i++]);
            if (i < vals.size() && vals[i] == v) ++i;
            merged.push_back(static_cast<std::uint16_t>(v));
        }
        while (i < vals.size()) merged.push_back(vals[i++]);
        containers_[chunkHi] = makeContainer(std::move(merged));
        if (chunkEnd == hi) break;
        cur = chunkEnd + 1;
    }
    cardinality_ += static_cast<std::size_t>(fresh);
    stats_.adds += fresh;
    return static_cast<std::size_t>(fresh);
}

std::size_t RoaringBitmap::removeRange(std::uint32_t lo, std::uint32_t hi) {
    if (lo > hi) reject("inverted range");
    const std::size_t present = countInRange(lo, hi);
    std::uint32_t cur = lo;
    while (true) {
        const auto chunkHi = static_cast<std::uint16_t>(cur >> 16);
        const std::uint32_t chunkEnd =
            std::min<std::uint64_t>(hi, (static_cast<std::uint64_t>(chunkHi)
                                          << 16) |
                                             0xFFFF);
        auto it = containers_.find(chunkHi);
        if (it != containers_.end()) {
            const auto a = static_cast<std::uint16_t>(cur & 0xFFFF);
            const auto b = static_cast<std::uint16_t>(chunkEnd & 0xFFFF);
            auto vals = containerValues(it->second);
            vals.erase(std::remove_if(vals.begin(), vals.end(),
                                      [&](std::uint16_t v) {
                                          return v >= a && v <= b;
                                      }),
                       vals.end());
            if (vals.empty())
                containers_.erase(it);
            else
                it->second = makeContainer(std::move(vals));
        }
        if (chunkEnd == hi) break;
        cur = chunkEnd + 1;
    }
    cardinality_ -= present;
    stats_.removes += present;
    return present;
}

void RoaringBitmap::clear() {
    stats_.cleared += cardinality_;
    containers_.clear();
    cardinality_ = 0;
}

bool RoaringBitmap::contains(std::uint32_t value) const {
    ++stats_.lookups;
    auto it = containers_.find(static_cast<std::uint16_t>(value >> 16));
    return it != containers_.end() &&
           containerContains(it->second,
                             static_cast<std::uint16_t>(value & 0xFFFF));
}

std::optional<std::uint32_t> RoaringBitmap::min() const {
    if (containers_.empty()) return std::nullopt;
    const auto& [hi, c] = *containers_.begin();
    return (static_cast<std::uint32_t>(hi) << 16) | containerValues(c).front();
}
std::optional<std::uint32_t> RoaringBitmap::max() const {
    if (containers_.empty()) return std::nullopt;
    const auto& [hi, c] = *containers_.rbegin();
    return (static_cast<std::uint32_t>(hi) << 16) | containerValues(c).back();
}

std::size_t RoaringBitmap::rankLessThan(std::uint32_t value) const {
    ++stats_.lookups;
    const auto hi = static_cast<std::uint16_t>(value >> 16);
    const auto lo = static_cast<std::uint16_t>(value & 0xFFFF);
    std::size_t n = 0;
    for (const auto& [h, c] : containers_) {
        if (h < hi) {
            n += c.card;
        } else if (h == hi) {
            if (c.bitmap) {
                const std::size_t w = lo >> 6;
                for (std::size_t i = 0; i < w; ++i)
                    n += static_cast<std::size_t>(std::popcount(c.words[i]));
                const std::uint64_t mask =
                    (lo & 63) == 0 ? 0ULL : ((1ULL << (lo & 63)) - 1);
                n += static_cast<std::size_t>(std::popcount(c.words[w] & mask));
            } else {
                n += static_cast<std::size_t>(
                    std::lower_bound(c.array.begin(), c.array.end(), lo) -
                    c.array.begin());
            }
            break;
        } else {
            break;
        }
    }
    return n;
}
std::size_t RoaringBitmap::rankAtMost(std::uint32_t value) const {
    return rankLessThan(value) + (contains(value) ? 1 : 0);
}

std::optional<std::uint32_t> RoaringBitmap::select(std::size_t k) const {
    ++stats_.lookups;
    if (k >= cardinality_) return std::nullopt;
    for (const auto& [hi, c] : containers_) {
        if (k < c.card)
            return (static_cast<std::uint32_t>(hi) << 16) |
                   containerValues(c)[k];
        k -= c.card;
    }
    return std::nullopt;  // unreachable when cardinality_ is honest
}

std::size_t RoaringBitmap::countInRange(std::uint32_t lo,
                                        std::uint32_t hi) const {
    if (lo > hi) reject("inverted range");
    return rankAtMost(hi) - rankLessThan(lo);
}

std::vector<std::uint32_t> RoaringBitmap::valuesInRange(
    std::uint32_t lo, std::uint32_t hi, std::size_t limit) const {
    if (lo > hi) reject("inverted range");
    if (limit == 0) reject("zero limit");
    std::vector<std::uint32_t> out;
    for (const auto& [h, c] : containers_) {
        const std::uint32_t base = static_cast<std::uint32_t>(h) << 16;
        if (base + 0xFFFF < lo) continue;
        if (base > hi) break;
        for (std::uint16_t v : containerValues(c)) {
            const std::uint32_t value = base | v;
            if (value < lo) continue;
            if (value > hi) break;
            out.push_back(value);
            if (out.size() >= limit) return out;
        }
    }
    return out;
}

std::vector<std::uint32_t> RoaringBitmap::values() const {
    if (cardinality_ > kMaxMaterialise)
        reject("too many values to materialise; page with ranges");
    std::vector<std::uint32_t> out;
    out.reserve(cardinality_);
    for (const auto& [h, c] : containers_)
        for (std::uint16_t v : containerValues(c))
            out.push_back((static_cast<std::uint32_t>(h) << 16) | v);
    return out;
}

namespace {
enum class Op { Union, Intersect, Difference, Xor };
}  // namespace

RoaringBitmap RoaringBitmap::unite(const RoaringBitmap& o) const {
    RoaringBitmap r;
    auto a = containers_.begin(), b = o.containers_.begin();
    while (a != containers_.end() || b != o.containers_.end()) {
        if (b == o.containers_.end() ||
            (a != containers_.end() && a->first < b->first)) {
            r.containers_.emplace(a->first, a->second);
            ++a;
        } else if (a == containers_.end() || b->first < a->first) {
            r.containers_.emplace(b->first, b->second);
            ++b;
        } else {
            auto va = containerValues(a->second);
            auto vb = containerValues(b->second);
            std::vector<std::uint16_t> m;
            std::set_union(va.begin(), va.end(), vb.begin(), vb.end(),
                           std::back_inserter(m));
            r.containers_.emplace(a->first, makeContainer(std::move(m)));
            ++a;
            ++b;
        }
    }
    r.finishAlgebraResult();
    if (r.cardinality_ > kMaxCardinality) reject("union over cardinality cap");
    return r;
}

RoaringBitmap RoaringBitmap::intersect(const RoaringBitmap& o) const {
    RoaringBitmap r;
    for (const auto& [h, c] : containers_) {
        auto it = o.containers_.find(h);
        if (it == o.containers_.end()) continue;
        auto va = containerValues(c);
        auto vb = containerValues(it->second);
        std::vector<std::uint16_t> m;
        std::set_intersection(va.begin(), va.end(), vb.begin(), vb.end(),
                              std::back_inserter(m));
        if (!m.empty())
            r.containers_.emplace(h, makeContainer(std::move(m)));
    }
    r.finishAlgebraResult();
    return r;
}

RoaringBitmap RoaringBitmap::difference(const RoaringBitmap& o) const {
    RoaringBitmap r;
    for (const auto& [h, c] : containers_) {
        auto it = o.containers_.find(h);
        if (it == o.containers_.end()) {
            r.containers_.emplace(h, c);
            continue;
        }
        auto va = containerValues(c);
        auto vb = containerValues(it->second);
        std::vector<std::uint16_t> m;
        std::set_difference(va.begin(), va.end(), vb.begin(), vb.end(),
                            std::back_inserter(m));
        if (!m.empty())
            r.containers_.emplace(h, makeContainer(std::move(m)));
    }
    r.finishAlgebraResult();
    return r;
}

RoaringBitmap RoaringBitmap::symmetricDifference(
    const RoaringBitmap& o) const {
    RoaringBitmap r;
    auto a = containers_.begin(), b = o.containers_.begin();
    while (a != containers_.end() || b != o.containers_.end()) {
        if (b == o.containers_.end() ||
            (a != containers_.end() && a->first < b->first)) {
            r.containers_.emplace(a->first, a->second);
            ++a;
        } else if (a == containers_.end() || b->first < a->first) {
            r.containers_.emplace(b->first, b->second);
            ++b;
        } else {
            auto va = containerValues(a->second);
            auto vb = containerValues(b->second);
            std::vector<std::uint16_t> m;
            std::set_symmetric_difference(va.begin(), va.end(), vb.begin(),
                                          vb.end(), std::back_inserter(m));
            if (!m.empty())
                r.containers_.emplace(a->first, makeContainer(std::move(m)));
            ++a;
            ++b;
        }
    }
    r.finishAlgebraResult();
    if (r.cardinality_ > kMaxCardinality) reject("xor over cardinality cap");
    return r;
}

bool RoaringBitmap::isSubsetOf(const RoaringBitmap& o) const {
    if (cardinality_ > o.cardinality_) return false;
    for (const auto& [h, c] : containers_) {
        auto it = o.containers_.find(h);
        if (it == o.containers_.end()) return false;
        auto va = containerValues(c);
        auto vb = containerValues(it->second);
        if (!std::includes(vb.begin(), vb.end(), va.begin(), va.end()))
            return false;
    }
    return true;
}

bool RoaringBitmap::equals(const RoaringBitmap& o) const {
    if (cardinality_ != o.cardinality_ ||
        containers_.size() != o.containers_.size())
        return false;
    for (const auto& [h, c] : containers_) {
        auto it = o.containers_.find(h);
        if (it == o.containers_.end() || it->second.card != c.card ||
            containerValues(c) != containerValues(it->second))
            return false;
    }
    return true;
}

std::optional<RoaringBitmap::Jaccard> RoaringBitmap::jaccard(
    const RoaringBitmap& o) const {
    if (empty() && o.empty()) return std::nullopt;
    Jaccard j;
    j.intersection = intersect(o).cardinality_;
    j.unionSize = cardinality_ + o.cardinality_ - j.intersection;
    return j;
}

std::size_t RoaringBitmap::arrayContainerCount() const {
    std::size_t n = 0;
    for (const auto& [h, c] : containers_) n += c.bitmap ? 0 : 1;
    return n;
}
std::size_t RoaringBitmap::bitmapContainerCount() const {
    return containers_.size() - arrayContainerCount();
}
std::size_t RoaringBitmap::byteSize() const {
    std::size_t n = 0;
    for (const auto& [h, c] : containers_)
        n += 4 + (c.bitmap ? 8192 : c.card * 2);  // header + payload
    return n;
}

bool RoaringBitmap::verify() const {
    std::size_t total = 0;
    for (const auto& [h, c] : containers_) {
        (void)h;
        if (c.card == 0) return false;
        if (c.bitmap != (c.card > kArrayMax)) return false;
        if (c.bitmap) {
            if (c.words.size() != 1024) return false;
            std::size_t n = 0;
            for (auto w : c.words)
                n += static_cast<std::size_t>(std::popcount(w));
            if (n != c.card) return false;
        } else {
            if (c.array.size() != c.card) return false;
            if (!std::is_sorted(c.array.begin(), c.array.end())) return false;
            if (std::adjacent_find(c.array.begin(), c.array.end()) !=
                c.array.end())
                return false;
        }
        total += c.card;
    }
    if (total != cardinality_ || total > kMaxCardinality) return false;
    return stats_.adds >= stats_.removes + stats_.cleared &&
           stats_.adds - stats_.removes - stats_.cleared == cardinality_;
}

std::string RoaringBitmap::explain() const {
    return "Exact compressed bitmap (Roaring-style array/bitmap "
           "containers): cardinality " +
           std::to_string(cardinality_) + " in " +
           std::to_string(containers_.size()) + " containers (" +
           std::to_string(arrayContainerCount()) + " array, " +
           std::to_string(bitmapContainerCount()) + " bitmap), " +
           std::to_string(byteSize()) +
           " encoded bytes. Set algebra, rank and select are exact, "
           "never sampled. Compression is not magic: scattered ids "
           "cost a full 8 KiB bitmap per 64k chunk. Planning/"
           "selection data only; nothing is transmitted.";
}

core::json::Value RoaringBitmap::toJson() const {
    json::Value::Array cs;
    for (const auto& [h, c] : containers_) {
        json::Value::Object o;
        o.emplace_back("high", num(h));
        if (c.bitmap) {
            o.emplace_back("kind", json::Value("bitmap"));
            json::Value::Array words;
            for (std::uint64_t w : c.words) {
                json::Value::Array halves;
                halves.push_back(num(static_cast<std::uint32_t>(w)));
                halves.push_back(num(static_cast<std::uint32_t>(w >> 32)));
                words.emplace_back(json::Value(std::move(halves)));
            }
            o.emplace_back("words", json::Value(std::move(words)));
        } else {
            o.emplace_back("kind", json::Value("array"));
            json::Value::Array vals;
            for (std::uint16_t v : c.array) vals.push_back(num(v));
            o.emplace_back("values", json::Value(std::move(vals)));
        }
        cs.emplace_back(json::Value(std::move(o)));
    }
    json::Value::Object st;
    st.emplace_back("adds", num(stats_.adds));
    st.emplace_back("removes", num(stats_.removes));
    st.emplace_back("cleared", num(stats_.cleared));
    st.emplace_back("lookups", num(stats_.lookups));
    st.emplace_back("rejected", num(stats_.rejected));
    json::Value::Object root;
    root.emplace_back("format", json::Value("lumen-core18-roaring/1"));
    root.emplace_back("containers", json::Value(std::move(cs)));
    root.emplace_back("stats", json::Value(std::move(st)));
    return json::Value(std::move(root));
}

RoaringBitmap RoaringBitmap::fromJson(const core::json::Value& v) {
    strictKeys(v, {"format", "containers", "stats"}, "roaring");
    const auto* fmt = v.find("format");
    if (!fmt || !fmt->isString() || fmt->asString() != "lumen-core18-roaring/1")
        throw std::invalid_argument("roaring: bad format");
    const auto* cs = v.find("containers");
    if (!cs || !cs->isArray())
        throw std::invalid_argument("roaring: bad containers");
    RoaringBitmap r;
    long long prevHigh = -1;
    for (const auto& cv : cs->asArray()) {
        const auto* kindF = cv.find("kind");
        if (!kindF || !kindF->isString())
            throw std::invalid_argument("roaring: bad container kind");
        const std::string kind = kindF->asString();
        std::uint64_t high = 0;
        Container c;
        if (kind == "array") {
            strictKeys(cv, {"high", "kind", "values"}, "roaring.container");
            high = countField(cv, "high", "roaring.container");
            const auto* vals = cv.find("values");
            if (!vals || !vals->isArray() || vals->asArray().empty() ||
                vals->asArray().size() > kArrayMax)
                throw std::invalid_argument("roaring: bad array container");
            long long prev = -1;
            for (const auto& x : vals->asArray()) {
                if (!x.isNumber() || std::floor(x.asNumber()) != x.asNumber() ||
                    x.asNumber() < 0 || x.asNumber() > 65535)
                    throw std::invalid_argument("roaring: bad array value");
                const long long val = static_cast<long long>(x.asNumber());
                if (val <= prev)
                    throw std::invalid_argument(
                        "roaring: array values not strictly increasing");
                prev = val;
                c.array.push_back(static_cast<std::uint16_t>(val));
            }
            c.bitmap = false;
            c.card = c.array.size();
        } else if (kind == "bitmap") {
            strictKeys(cv, {"high", "kind", "words"}, "roaring.container");
            high = countField(cv, "high", "roaring.container");
            const auto* words = cv.find("words");
            if (!words || !words->isArray() || words->asArray().size() != 1024)
                throw std::invalid_argument("roaring: bad bitmap container");
            c.bitmap = true;
            c.words.reserve(1024);
            for (const auto& wv : words->asArray()) {
                if (!wv.isArray() || wv.asArray().size() != 2)
                    throw std::invalid_argument("roaring: bad bitmap word");
                std::uint64_t w = 0;
                for (int i = 0; i < 2; ++i) {
                    const auto& half = wv.asArray()[i];
                    if (!half.isNumber() ||
                        std::floor(half.asNumber()) != half.asNumber() ||
                        half.asNumber() < 0 || half.asNumber() > 4294967295.0)
                        throw std::invalid_argument("roaring: bad word half");
                    w |= static_cast<std::uint64_t>(
                             static_cast<std::uint32_t>(half.asNumber()))
                         << (32 * i);
                }
                c.card += static_cast<std::size_t>(std::popcount(w));
                c.words.push_back(w);
            }
            if (c.card <= kArrayMax)
                throw std::invalid_argument(
                    "roaring: non-canonical bitmap container");
        } else {
            throw std::invalid_argument("roaring: unknown container kind");
        }
        if (high > 65535 || static_cast<long long>(high) <= prevHigh)
            throw std::invalid_argument(
                "roaring: container highs not strictly increasing");
        prevHigh = static_cast<long long>(high);
        r.containers_.emplace(static_cast<std::uint16_t>(high), std::move(c));
    }
    r.rebuildCardinality();
    if (r.cardinality_ > kMaxCardinality)
        throw std::invalid_argument("roaring: over cardinality cap");
    const auto* st = v.find("stats");
    if (!st) throw std::invalid_argument("roaring: missing stats");
    strictKeys(*st, {"adds", "removes", "cleared", "lookups", "rejected"},
               "roaring.stats");
    r.stats_.adds = countField(*st, "adds", "roaring.stats");
    r.stats_.removes = countField(*st, "removes", "roaring.stats");
    r.stats_.cleared = countField(*st, "cleared", "roaring.stats");
    r.stats_.lookups = countField(*st, "lookups", "roaring.stats");
    r.stats_.rejected = countField(*st, "rejected", "roaring.stats");
    if (!r.verify())
        throw std::invalid_argument("roaring: stats identity broken");
    return r;
}

}  // namespace lumen::core18

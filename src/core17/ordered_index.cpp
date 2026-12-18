#include "lumen/core17/ordered_index.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <set>
#include <stdexcept>
#include <unordered_map>

namespace lumen::core17 {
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

std::uint64_t splitmix64(std::uint64_t x) {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}
std::uint64_t fnv1a(const std::string& s) {
    std::uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    return h;
}
}  // namespace

OrderedIndex::OrderedIndex(std::uint64_t seed) : seed_(seed) {
    if (seed > kMaxSeed)
        throw std::invalid_argument("OrderedIndex: seed out of range");
    head_ = new Node{};
    head_->level = kMaxLevel;
    head_->forward.assign(kMaxLevel, nullptr);
    head_->span.assign(kMaxLevel, 0);
}

OrderedIndex::~OrderedIndex() { freeAll(); }

OrderedIndex::OrderedIndex(OrderedIndex&& other) noexcept
    : seed_(other.seed_),
      head_(other.head_),
      size_(other.size_),
      currentMaxLevel_(other.currentMaxLevel_),
      stats_(other.stats_) {
    other.head_ = nullptr;
    other.size_ = 0;
    other.currentMaxLevel_ = 0;
}

OrderedIndex& OrderedIndex::operator=(OrderedIndex&& other) noexcept {
    if (this != &other) {
        freeAll();
        seed_ = other.seed_;
        head_ = other.head_;
        size_ = other.size_;
        currentMaxLevel_ = other.currentMaxLevel_;
        stats_ = other.stats_;
        other.head_ = nullptr;
        other.size_ = 0;
        other.currentMaxLevel_ = 0;
    }
    return *this;
}

void OrderedIndex::freeAll() {
    if (!head_) return;
    Node* cur = head_->forward.empty() ? nullptr : head_->forward[0];
    while (cur) {
        Node* next = cur->forward[0];
        delete cur;
        cur = next;
    }
    delete head_;
    head_ = nullptr;
    size_ = 0;
    currentMaxLevel_ = 0;
}

[[noreturn]] void OrderedIndex::reject(const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument(msg);
}

void OrderedIndex::requireKey(const std::string& key) const {
    if (key.empty() || key.size() > kMaxKeyLen)
        reject("OrderedIndex: key must be 1..128 chars");
}

int OrderedIndex::levelForKey(const std::string& key) const {
    // Geometric with p = 1/4 from fresh splitmix output per level,
    // so levels depend only on (seed, key) — never on insert order.
    std::uint64_t h = splitmix64(fnv1a(key) ^ seed_);
    int level = 1;
    while (level < kMaxLevel && (h & 3ULL) == 0) {
        ++level;
        h = splitmix64(h);
    }
    return level;
}

OrderedIndex::Node* OrderedIndex::findLess(const std::string& key,
                                           Node** update) const {
    Node* x = head_;
    for (int i = kMaxLevel - 1; i >= 0; --i) {
        while (x->forward[i] && x->forward[i]->key < key)
            x = x->forward[i];
        if (update) update[i] = x;
    }
    return x;
}

bool OrderedIndex::upsert(const std::string& key, std::int64_t value) {
    requireKey(key);
    if (value > kMaxAbsValue || value < -kMaxAbsValue)
        reject("OrderedIndex: value beyond exact range");
    Node* update[kMaxLevel];
    // Track the rank of each update node (head counts as -1) so
    // spans can be spliced exactly.
    std::int64_t rankAt[kMaxLevel];
    Node* x = head_;
    std::int64_t pos = -1;
    for (int i = kMaxLevel - 1; i >= 0; --i) {
        while (x->forward[i] && x->forward[i]->key < key) {
            pos += static_cast<std::int64_t>(x->span[i]);
            x = x->forward[i];
        }
        update[i] = x;
        rankAt[i] = pos;
    }
    Node* next = x->forward[0];
    if (next && next->key == key) {
        next->value = value;
        ++stats_.updates;
        return false;
    }
    if (size_ >= kMaxEntries) reject("OrderedIndex: entry cap reached");
    const int level = levelForKey(key);
    Node* node = new Node{};
    node->key = key;
    node->value = value;
    node->level = level;
    node->forward.assign(level, nullptr);
    node->span.assign(level, 0);
    for (int i = 0; i < level; ++i) {
        node->forward[i] = update[i]->forward[i];
        node->span[i] = update[i]->span[i] -
                        static_cast<std::size_t>(rankAt[0] - rankAt[i]);
        update[i]->forward[i] = node;
        update[i]->span[i] =
            static_cast<std::size_t>(rankAt[0] - rankAt[i]) + 1;
    }
    for (int i = level; i < kMaxLevel; ++i) update[i]->span[i] += 1;
    ++size_;
    if (level > currentMaxLevel_) currentMaxLevel_ = level;
    ++stats_.inserts;
    return true;
}

std::optional<std::int64_t> OrderedIndex::get(const std::string& key) const {
    requireKey(key);
    ++stats_.lookups;
    Node* x = findLess(key, nullptr);
    Node* next = x->forward[0];
    if (next && next->key == key) return next->value;
    return std::nullopt;
}

bool OrderedIndex::contains(const std::string& key) const {
    requireKey(key);
    Node* x = findLess(key, nullptr);
    Node* next = x->forward[0];
    return next && next->key == key;
}

bool OrderedIndex::erase(const std::string& key) {
    requireKey(key);
    Node* update[kMaxLevel];
    Node* x = findLess(key, update);
    Node* node = x->forward[0];
    if (!node || node->key != key) return false;
    for (int i = 0; i < kMaxLevel; ++i) {
        if (update[i]->forward[i] == node) {
            update[i]->span[i] = update[i]->span[i] + node->span[i] - 1;
            update[i]->forward[i] = node->forward[i];
        } else {
            update[i]->span[i] -= 1;
        }
    }
    const int erasedLevel = node->level;
    delete node;
    --size_;
    ++stats_.erases;
    if (erasedLevel >= currentMaxLevel_) {
        currentMaxLevel_ = 0;
        for (Node* cur = head_->forward[0]; cur; cur = cur->forward[0])
            currentMaxLevel_ = std::max(currentMaxLevel_, cur->level);
    }
    return true;
}

void OrderedIndex::clear() {
    stats_.erases += size_;
    Node* cur = head_->forward[0];
    while (cur) {
        Node* next = cur->forward[0];
        delete cur;
        cur = next;
    }
    head_->forward.assign(kMaxLevel, nullptr);
    head_->span.assign(kMaxLevel, 0);
    size_ = 0;
    currentMaxLevel_ = 0;
}

std::optional<OrderedIndex::Entry> OrderedIndex::first() const {
    Node* n = head_->forward[0];
    if (!n) return std::nullopt;
    return Entry{n->key, n->value};
}

std::optional<OrderedIndex::Entry> OrderedIndex::last() const {
    Node* x = head_;
    for (int i = kMaxLevel - 1; i >= 0; --i)
        while (x->forward[i]) x = x->forward[i];
    if (x == head_) return std::nullopt;
    return Entry{x->key, x->value};
}

std::optional<OrderedIndex::Entry> OrderedIndex::floor(
    const std::string& key) const {
    requireKey(key);
    Node* x = findLess(key, nullptr);
    Node* next = x->forward[0];
    if (next && next->key == key) return Entry{next->key, next->value};
    if (x == head_) return std::nullopt;
    return Entry{x->key, x->value};
}

std::optional<OrderedIndex::Entry> OrderedIndex::ceil(
    const std::string& key) const {
    requireKey(key);
    Node* x = findLess(key, nullptr);
    Node* next = x->forward[0];
    if (!next) return std::nullopt;
    return Entry{next->key, next->value};
}

std::size_t OrderedIndex::rank(const std::string& key) const {
    requireKey(key);
    std::int64_t pos = -1;
    Node* x = head_;
    for (int i = kMaxLevel - 1; i >= 0; --i) {
        while (x->forward[i] && x->forward[i]->key < key) {
            pos += static_cast<std::int64_t>(x->span[i]);
            x = x->forward[i];
        }
    }
    return static_cast<std::size_t>(pos + 1);
}

std::optional<OrderedIndex::Entry> OrderedIndex::select(
    std::size_t position) const {
    if (position >= size_) return std::nullopt;
    std::int64_t pos = -1;
    Node* x = head_;
    const auto target = static_cast<std::int64_t>(position);
    for (int i = kMaxLevel - 1; i >= 0; --i) {
        while (x->forward[i] &&
               pos + static_cast<std::int64_t>(x->span[i]) <= target) {
            pos += static_cast<std::int64_t>(x->span[i]);
            x = x->forward[i];
        }
    }
    if (pos != target || x == head_) return std::nullopt;  // cannot happen
    return Entry{x->key, x->value};
}

std::size_t OrderedIndex::countInRange(const std::string& lo,
                                       const std::string& hi) const {
    requireKey(lo);
    requireKey(hi);
    if (lo > hi) reject("OrderedIndex: lo > hi");
    // count(<= hi) - count(< lo), both via span walks.
    auto countLessOrEqual = [&](const std::string& key) {
        std::int64_t pos = -1;
        Node* x = head_;
        for (int i = kMaxLevel - 1; i >= 0; --i) {
            while (x->forward[i] && x->forward[i]->key <= key) {
                pos += static_cast<std::int64_t>(x->span[i]);
                x = x->forward[i];
            }
        }
        return static_cast<std::size_t>(pos + 1);
    };
    return countLessOrEqual(hi) - rank(lo);
}

std::vector<OrderedIndex::Entry> OrderedIndex::range(const std::string& lo,
                                                     const std::string& hi,
                                                     std::size_t limit) const {
    requireKey(lo);
    requireKey(hi);
    if (lo > hi) reject("OrderedIndex: lo > hi");
    if (limit == 0) reject("OrderedIndex: limit must be >= 1");
    std::vector<Entry> out;
    Node* x = findLess(lo, nullptr);
    Node* cur = x->forward[0];
    while (cur && cur->key <= hi && out.size() < limit) {
        out.emplace_back(cur->key, cur->value);
        cur = cur->forward[0];
    }
    return out;
}

std::vector<OrderedIndex::Entry> OrderedIndex::entries() const {
    std::vector<Entry> out;
    out.reserve(size_);
    for (Node* cur = head_->forward[0]; cur; cur = cur->forward[0])
        out.emplace_back(cur->key, cur->value);
    return out;
}

std::optional<int> OrderedIndex::levelOf(const std::string& key) const {
    requireKey(key);
    Node* x = findLess(key, nullptr);
    Node* next = x->forward[0];
    if (next && next->key == key) return next->level;
    return std::nullopt;
}

bool OrderedIndex::verify() const {
    if (!head_ || head_->level != kMaxLevel) return false;
    std::unordered_map<const Node*, std::int64_t> rankOf;
    rankOf[head_] = -1;
    std::size_t count = 0;
    int maxLevel = 0;
    std::string prev;
    for (Node* cur = head_->forward[0]; cur; cur = cur->forward[0]) {
        if (cur->key.empty() || cur->key.size() > kMaxKeyLen) return false;
        if (count > 0 && cur->key <= prev) return false;
        prev = cur->key;
        if (cur->level != levelForKey(cur->key)) return false;
        if (static_cast<int>(cur->forward.size()) != cur->level)
            return false;
        if (cur->span.size() != cur->forward.size()) return false;
        rankOf[cur] = static_cast<std::int64_t>(count);
        maxLevel = std::max(maxLevel, cur->level);
        ++count;
        if (count > size_) return false;
    }
    if (count != size_ || maxLevel != currentMaxLevel_) return false;
    auto checkSpans = [&](const Node* node) {
        const std::int64_t myRank = rankOf[node];
        for (int i = 0; i < node->level; ++i) {
            const Node* fwd = node->forward[i];
            std::int64_t expected;
            if (fwd) {
                auto it = rankOf.find(fwd);
                if (it == rankOf.end()) return false;
                if (fwd->level <= i) return false;
                expected = it->second - myRank;
            } else {
                expected = static_cast<std::int64_t>(size_) - 1 - myRank;
            }
            if (expected < 0 ||
                node->span[i] != static_cast<std::size_t>(expected))
                return false;
        }
        return true;
    };
    if (!checkSpans(head_)) return false;
    for (Node* cur = head_->forward[0]; cur; cur = cur->forward[0])
        if (!checkSpans(cur)) return false;
    if (stats_.inserts < stats_.erases ||
        stats_.inserts - stats_.erases != size_)
        return false;
    return true;
}

std::string OrderedIndex::explain() const {
    return "OrderedIndex: deterministic skip list, " +
           std::to_string(size_) + " entries, tallest tower " +
           std::to_string(currentMaxLevel_) +
           ". Levels derive from hash(key) ^ seed, so the same key "
           "set always builds the same structure; an adversary who "
           "knows the seed could craft degrading keys, so this is "
           "an index for show data, not hostile input. rank/select "
           "are exact; range() truncation is visible via "
           "countInRange().";
}

core::json::Value OrderedIndex::toJson() const {
    json::Value::Array entries;
    for (Node* cur = head_->forward[0]; cur; cur = cur->forward[0]) {
        json::Value entry(json::Value::Object{});
        entry.set("key", json::Value(cur->key));
        entry.set("value", json::Value(static_cast<double>(cur->value)));
        entries.push_back(std::move(entry));
    }
    json::Value::Object stats;
    stats.emplace_back("inserts", num(stats_.inserts));
    stats.emplace_back("updates", num(stats_.updates));
    stats.emplace_back("erases", num(stats_.erases));
    stats.emplace_back("lookups", num(stats_.lookups));
    stats.emplace_back("rejected", num(stats_.rejected));
    json::Value::Object root;
    root.emplace_back("format", json::Value("lumen-core17-index/1"));
    root.emplace_back("seed", num(seed_));
    root.emplace_back("entries", json::Value(std::move(entries)));
    root.emplace_back("stats", json::Value(std::move(stats)));
    return json::Value(std::move(root));
}

OrderedIndex OrderedIndex::fromJson(const core::json::Value& v) {
    strictKeys(v, {"format", "seed", "entries", "stats"}, "index");
    const auto* fmt = v.find("format");
    if (!fmt || !fmt->isString() ||
        fmt->asString() != "lumen-core17-index/1")
        throw std::invalid_argument("index: bad format");
    const std::uint64_t seed = countField(v, "seed", "index");
    if (seed > kMaxSeed) throw std::invalid_argument("index: seed range");
    const auto* entries = v.find("entries");
    if (!entries || !entries->isArray())
        throw std::invalid_argument("index: bad entries");
    if (entries->asArray().size() > kMaxEntries)
        throw std::invalid_argument("index: over entry cap");
    OrderedIndex idx(seed);
    std::string prev;
    for (const auto& ev : entries->asArray()) {
        strictKeys(ev, {"key", "value"}, "index.entry");
        const auto* kf = ev.find("key");
        const auto* vf = ev.find("value");
        if (!kf || !kf->isString() || !vf || !vf->isNumber() ||
            !std::isfinite(vf->asNumber()))
            throw std::invalid_argument("index: bad entry");
        const std::string key = kf->asString();
        const double d = vf->asNumber();
        if (key.empty() || key.size() > kMaxKeyLen ||
            (!prev.empty() && key <= prev))
            throw std::invalid_argument("index: keys not strictly sorted");
        if (std::floor(d) != d ||
            d > static_cast<double>(kMaxAbsValue) ||
            d < -static_cast<double>(kMaxAbsValue))
            throw std::invalid_argument("index: value out of range");
        prev = key;
        idx.upsert(key, static_cast<std::int64_t>(d));
    }
    const auto* st = v.find("stats");
    if (!st) throw std::invalid_argument("index: missing stats");
    strictKeys(*st, {"inserts", "updates", "erases", "lookups", "rejected"},
               "index.stats");
    idx.stats_.inserts = countField(*st, "inserts", "index.stats");
    idx.stats_.updates = countField(*st, "updates", "index.stats");
    idx.stats_.erases = countField(*st, "erases", "index.stats");
    idx.stats_.lookups = countField(*st, "lookups", "index.stats");
    idx.stats_.rejected = countField(*st, "rejected", "index.stats");
    if (!idx.verify())
        throw std::invalid_argument("index: stats identities broken");
    return idx;
}

}  // namespace lumen::core17

#include "lumen/core15/sequence_treap.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <set>
#include <stdexcept>
#include <utility>

namespace lumen::core15 {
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
json::Value num(std::uint64_t x) {
    return json::Value(static_cast<double>(x));
}
std::uint64_t splitmix64(std::uint64_t x) {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}
constexpr std::uint64_t kMaxSeq = 9007199254740992ULL;  // 2^53
}  // namespace

SequenceTreap::SequenceTreap(std::uint64_t seed) : rngState_(seed) {}

[[noreturn]] void SequenceTreap::reject(const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument(msg);
}
void SequenceTreap::checkValue(std::int64_t v, const char* what) const {
    if (v > kMaxAbsValue || v < -kMaxAbsValue)
        reject(std::string(what) + ": value outside +/-2^40 bound");
}
void SequenceTreap::checkRange(std::size_t lo, std::size_t hi,
                               const char* what) const {
    if (lo >= hi || hi > size())
        reject(std::string(what) +
               ": range must satisfy 0 <= lo < hi <= size");
}

std::uint64_t SequenceTreap::nextPriority() {
    rngState_ = splitmix64(rngState_);
    return rngState_;
}

int SequenceTreap::newNode(std::int64_t value) {
    Node n;
    n.value = value;
    n.priority = nextPriority();
    n.seq = nextSeq_++;
    n.sum = n.mn = n.mx = value;
    if (!freeList_.empty()) {
        const int idx = freeList_.back();
        freeList_.pop_back();
        pool_[static_cast<std::size_t>(idx)] = n;
        return idx;
    }
    pool_.push_back(n);
    return static_cast<int>(pool_.size()) - 1;
}

void SequenceTreap::pull(int t) const {
    if (t < 0) return;
    Node& n = pool_[static_cast<std::size_t>(t)];
    n.subtreeSize = 1 + subtreeSizeOf(n.left) + subtreeSizeOf(n.right);
    n.sum = n.value;
    n.mn = n.mx = n.value;
    for (int child : {n.left, n.right}) {
        if (child < 0) continue;
        const Node& c = pool_[static_cast<std::size_t>(child)];
        n.sum += c.sum;
        n.mn = std::min(n.mn, c.mn);
        n.mx = std::max(n.mx, c.mx);
    }
}

void SequenceTreap::push(int t) const {
    if (t < 0) return;
    Node& n = pool_[static_cast<std::size_t>(t)];
    if (!n.rev) return;
    n.rev = false;
    std::swap(n.left, n.right);
    for (int child : {n.left, n.right})
        if (child >= 0)
            pool_[static_cast<std::size_t>(child)].rev ^= true;
}

// Precedence: smaller (priority, seq) sits higher in the tree.
void SequenceTreap::split(int t, std::size_t k, int& l, int& r) const {
    if (t < 0) {
        l = r = -1;
        return;
    }
    push(t);
    Node& n = pool_[static_cast<std::size_t>(t)];
    const std::size_t leftSize =
        static_cast<std::size_t>(subtreeSizeOf(n.left));
    if (k <= leftSize) {
        split(n.left, k, l, n.left);
        r = t;
        pull(r);
    } else {
        split(n.right, k - leftSize - 1, n.right, r);
        l = t;
        pull(l);
    }
}

int SequenceTreap::merge(int a, int b) const {
    if (a < 0) return b;
    if (b < 0) return a;
    const Node& na = pool_[static_cast<std::size_t>(a)];
    const Node& nb = pool_[static_cast<std::size_t>(b)];
    const bool aHigher = na.priority < nb.priority ||
                         (na.priority == nb.priority && na.seq < nb.seq);
    if (aHigher) {
        push(a);
        pool_[static_cast<std::size_t>(a)].right =
            merge(pool_[static_cast<std::size_t>(a)].right, b);
        pull(a);
        return a;
    }
    push(b);
    pool_[static_cast<std::size_t>(b)].left =
        merge(a, pool_[static_cast<std::size_t>(b)].left);
    pull(b);
    return b;
}

int SequenceTreap::buildFrom(const std::vector<std::int64_t>& values) {
    // Cartesian tree over fresh nodes, O(m). Caller validated
    // values/size/seq budget.
    std::vector<int> stack;
    int root = -1;
    for (std::int64_t v : values) {
        const int cur = newNode(v);
        int last = -1;
        while (!stack.empty()) {
            const Node& top = pool_[static_cast<std::size_t>(stack.back())];
            const Node& c = pool_[static_cast<std::size_t>(cur)];
            const bool topHigher =
                top.priority < c.priority ||
                (top.priority == c.priority && top.seq < c.seq);
            if (topHigher) break;
            last = stack.back();
            stack.pop_back();
        }
        pool_[static_cast<std::size_t>(cur)].left = last;
        if (!stack.empty())
            pool_[static_cast<std::size_t>(stack.back())].right = cur;
        stack.push_back(cur);
    }
    if (!stack.empty()) root = stack.front();
    // Aggregates bottom-up (iterative post-order).
    if (root >= 0) {
        std::vector<int> order;
        std::vector<int> todo{root};
        while (!todo.empty()) {
            const int t = todo.back();
            todo.pop_back();
            order.push_back(t);
            const Node& n = pool_[static_cast<std::size_t>(t)];
            if (n.left >= 0) todo.push_back(n.left);
            if (n.right >= 0) todo.push_back(n.right);
        }
        for (auto it = order.rbegin(); it != order.rend(); ++it)
            pull(*it);
    }
    return root;
}

SequenceTreap SequenceTreap::fromVector(
    const std::vector<std::int64_t>& values, std::uint64_t seed) {
    if (values.size() > kMaxSize)
        throw std::invalid_argument(
            "SequenceTreap::fromVector: size over 2^20 cap");
    for (std::int64_t v : values)
        if (v > kMaxAbsValue || v < -kMaxAbsValue)
            throw std::invalid_argument(
                "SequenceTreap::fromVector: value outside +/-2^40");
    SequenceTreap out(seed);
    out.root_ = out.buildFrom(values);
    out.stats_.inserts = values.size();
    return out;
}

std::size_t SequenceTreap::size() const {
    return static_cast<std::size_t>(subtreeSizeOf(root_));
}

std::size_t SequenceTreap::height() const {
    if (root_ < 0) return 0;
    std::size_t best = 0;
    std::vector<std::pair<int, std::size_t>> todo{{root_, 1}};
    while (!todo.empty()) {
        auto [t, depth] = todo.back();
        todo.pop_back();
        best = std::max(best, depth);
        const Node& n = pool_[static_cast<std::size_t>(t)];
        if (n.left >= 0) todo.emplace_back(n.left, depth + 1);
        if (n.right >= 0) todo.emplace_back(n.right, depth + 1);
    }
    return best;
}

void SequenceTreap::collect(int t, std::vector<std::int64_t>& out) const {
    // Iterative inorder with lazy pushes.
    std::vector<int> stack;
    int cur = t;
    while (cur >= 0 || !stack.empty()) {
        while (cur >= 0) {
            push(cur);
            stack.push_back(cur);
            cur = pool_[static_cast<std::size_t>(cur)].left;
        }
        cur = stack.back();
        stack.pop_back();
        out.push_back(pool_[static_cast<std::size_t>(cur)].value);
        cur = pool_[static_cast<std::size_t>(cur)].right;
    }
}

std::vector<std::int64_t> SequenceTreap::toVector() const {
    std::vector<std::int64_t> out;
    out.reserve(size());
    collect(root_, out);
    return out;
}

std::int64_t SequenceTreap::at(std::size_t index) const {
    if (index >= size()) reject("SequenceTreap::at: index out of bounds");
    ++stats_.queries;
    int t = root_;
    std::size_t i = index;
    while (t >= 0) {
        push(t);
        const Node& n = pool_[static_cast<std::size_t>(t)];
        const std::size_t leftSize =
            static_cast<std::size_t>(subtreeSizeOf(n.left));
        if (i < leftSize) {
            t = n.left;
        } else if (i == leftSize) {
            return n.value;
        } else {
            i -= leftSize + 1;
            t = n.right;
        }
    }
    reject("SequenceTreap::at: internal inconsistency");  // unreachable
}

std::int64_t SequenceTreap::rangeSum(std::size_t lo,
                                     std::size_t hi) const {
    checkRange(lo, hi, "SequenceTreap::rangeSum");
    ++stats_.queries;
    int a, bc, b, c;
    split(root_, lo, a, bc);
    split(bc, hi - lo, b, c);
    const std::int64_t out = pool_[static_cast<std::size_t>(b)].sum;
    root_ = merge(a, merge(b, c));
    return out;
}
std::int64_t SequenceTreap::rangeMin(std::size_t lo,
                                     std::size_t hi) const {
    checkRange(lo, hi, "SequenceTreap::rangeMin");
    ++stats_.queries;
    int a, bc, b, c;
    split(root_, lo, a, bc);
    split(bc, hi - lo, b, c);
    const std::int64_t out = pool_[static_cast<std::size_t>(b)].mn;
    root_ = merge(a, merge(b, c));
    return out;
}
std::int64_t SequenceTreap::rangeMax(std::size_t lo,
                                     std::size_t hi) const {
    checkRange(lo, hi, "SequenceTreap::rangeMax");
    ++stats_.queries;
    int a, bc, b, c;
    split(root_, lo, a, bc);
    split(bc, hi - lo, b, c);
    const std::int64_t out = pool_[static_cast<std::size_t>(b)].mx;
    root_ = merge(a, merge(b, c));
    return out;
}

std::optional<std::size_t> SequenceTreap::findFirstIn(
    int t, std::int64_t value, std::size_t base) const {
    if (t < 0) return std::nullopt;
    const Node& n0 = pool_[static_cast<std::size_t>(t)];
    if (value < n0.mn || value > n0.mx) return std::nullopt;
    push(t);
    const Node& n = pool_[static_cast<std::size_t>(t)];
    if (auto hit = findFirstIn(n.left, value, base)) return hit;
    const std::size_t self =
        base + static_cast<std::size_t>(subtreeSizeOf(n.left));
    if (n.value == value) return self;
    return findFirstIn(n.right, value, self + 1);
}

std::optional<std::size_t> SequenceTreap::findFirst(
    std::int64_t value) const {
    ++stats_.queries;
    if (value > kMaxAbsValue || value < -kMaxAbsValue)
        return std::nullopt;  // cannot be present, exact answer
    return findFirstIn(root_, value, 0);
}

void SequenceTreap::set(std::size_t index, std::int64_t value) {
    if (index >= size()) reject("SequenceTreap::set: index out of bounds");
    checkValue(value, "SequenceTreap::set");
    std::vector<int> path;
    int t = root_;
    std::size_t i = index;
    while (t >= 0) {
        push(t);
        path.push_back(t);
        const Node& n = pool_[static_cast<std::size_t>(t)];
        const std::size_t leftSize =
            static_cast<std::size_t>(subtreeSizeOf(n.left));
        if (i < leftSize) {
            t = n.left;
        } else if (i == leftSize) {
            break;
        } else {
            i -= leftSize + 1;
            t = n.right;
        }
    }
    pool_[static_cast<std::size_t>(path.back())].value = value;
    for (auto it = path.rbegin(); it != path.rend(); ++it) pull(*it);
}

void SequenceTreap::insert(std::size_t index, std::int64_t value) {
    if (index > size()) reject("SequenceTreap::insert: index out of bounds");
    checkValue(value, "SequenceTreap::insert");
    if (size() >= kMaxSize)
        reject("SequenceTreap::insert: size cap 2^20 reached");
    if (nextSeq_ >= kMaxSeq)
        reject("SequenceTreap::insert: creation sequence exhausted");
    const int node = newNode(value);
    int a, b;
    split(root_, index, a, b);
    root_ = merge(merge(a, node), b);
    ++stats_.inserts;
}

void SequenceTreap::pushBack(std::int64_t value) { insert(size(), value); }

void SequenceTreap::insertRange(
    std::size_t index, const std::vector<std::int64_t>& values) {
    if (index > size())
        reject("SequenceTreap::insertRange: index out of bounds");
    if (values.empty())
        reject("SequenceTreap::insertRange: empty block");
    if (values.size() > kMaxSize - size())
        reject("SequenceTreap::insertRange: size cap 2^20 would break");
    if (values.size() > kMaxSeq - nextSeq_)
        reject("SequenceTreap::insertRange: creation sequence exhausted");
    for (std::int64_t v : values)
        checkValue(v, "SequenceTreap::insertRange");
    const int block = buildFrom(values);
    int a, b;
    split(root_, index, a, b);
    root_ = merge(merge(a, block), b);
    stats_.inserts += values.size();
}

void SequenceTreap::concat(const SequenceTreap& other) {
    if (other.empty()) return;
    insertRange(size(), other.toVector());
}

void SequenceTreap::freeSubtree(int t) {
    if (t < 0) return;
    std::vector<int> todo{t};
    while (!todo.empty()) {
        const int cur = todo.back();
        todo.pop_back();
        const Node& n = pool_[static_cast<std::size_t>(cur)];
        if (n.left >= 0) todo.push_back(n.left);
        if (n.right >= 0) todo.push_back(n.right);
        freeList_.push_back(cur);
    }
}

std::vector<std::int64_t> SequenceTreap::eraseRange(std::size_t lo,
                                                    std::size_t hi) {
    checkRange(lo, hi, "SequenceTreap::eraseRange");
    int a, bc, b, c;
    split(root_, lo, a, bc);
    split(bc, hi - lo, b, c);
    std::vector<std::int64_t> out;
    out.reserve(hi - lo);
    collect(b, out);
    freeSubtree(b);
    root_ = merge(a, c);
    stats_.erases += hi - lo;
    return out;
}

std::int64_t SequenceTreap::erase(std::size_t index) {
    if (index >= size()) reject("SequenceTreap::erase: index out of bounds");
    return eraseRange(index, index + 1).front();
}

void SequenceTreap::reverseRange(std::size_t lo, std::size_t hi) {
    checkRange(lo, hi, "SequenceTreap::reverseRange");
    int a, bc, b, c;
    split(root_, lo, a, bc);
    split(bc, hi - lo, b, c);
    if (b >= 0) pool_[static_cast<std::size_t>(b)].rev ^= true;
    root_ = merge(a, merge(b, c));
    ++stats_.reversals;
}

void SequenceTreap::moveRange(std::size_t lo, std::size_t hi,
                              std::size_t dest) {
    checkRange(lo, hi, "SequenceTreap::moveRange");
    if (dest > size() - (hi - lo))
        reject("SequenceTreap::moveRange: dest out of bounds");
    int a, bc, b, c;
    split(root_, lo, a, bc);
    split(bc, hi - lo, b, c);
    const int rest = merge(a, c);
    int x, y;
    split(rest, dest, x, y);
    root_ = merge(merge(x, b), y);
    ++stats_.moves;
}

void SequenceTreap::rotateLeft(std::int64_t k) {
    if (empty()) reject("SequenceTreap::rotateLeft: empty sequence");
    const std::int64_t n = static_cast<std::int64_t>(size());
    std::int64_t kk = k % n;
    if (kk < 0) kk += n;
    if (kk != 0) {
        int a, b;
        split(root_, static_cast<std::size_t>(kk), a, b);
        root_ = merge(b, a);
    }
    ++stats_.rotations;
}

void SequenceTreap::clear() {
    stats_.erases += size();
    freeSubtree(root_);
    root_ = -1;
}

std::string SequenceTreap::explain() const {
    if (empty())
        return "SequenceTreap: empty (cap 2^20, values +/-2^40).";
    const Node& r = pool_[static_cast<std::size_t>(root_)];
    return "SequenceTreap: size=" + std::to_string(size()) +
           " height=" + std::to_string(height()) +
           " sum=" + std::to_string(r.sum) +
           " min=" + std::to_string(r.mn) +
           " max=" + std::to_string(r.mx) +
           " (expected O(log n) edits, exact int64 aggregates).";
}

core::json::Value SequenceTreap::toJson() const {
    // Inorder nodes with lazy tags pushed, so the saved sequence is
    // the logical one and (priority, seq) keys rebuild this shape.
    std::vector<int> inorder;
    inorder.reserve(size());
    std::vector<int> stack;
    int cur = root_;
    while (cur >= 0 || !stack.empty()) {
        while (cur >= 0) {
            push(cur);
            stack.push_back(cur);
            cur = pool_[static_cast<std::size_t>(cur)].left;
        }
        cur = stack.back();
        stack.pop_back();
        inorder.push_back(cur);
        cur = pool_[static_cast<std::size_t>(cur)].right;
    }
    json::Value::Array values, prioHi, prioLo, seqs;
    for (int t : inorder) {
        const Node& n = pool_[static_cast<std::size_t>(t)];
        values.emplace_back(static_cast<double>(n.value));
        prioHi.emplace_back(static_cast<double>(n.priority >> 32));
        prioLo.emplace_back(
            static_cast<double>(n.priority & 0xFFFFFFFFULL));
        seqs.emplace_back(static_cast<double>(n.seq));
    }
    return json::Value(json::Value::Object{
        {"format", json::Value("lumen-core15-sequencetreap/1")},
        {"rngHi", num(rngState_ >> 32)},
        {"rngLo", num(rngState_ & 0xFFFFFFFFULL)},
        {"nextSeq", num(nextSeq_)},
        {"values", json::Value(std::move(values))},
        {"prioHi", json::Value(std::move(prioHi))},
        {"prioLo", json::Value(std::move(prioLo))},
        {"seqs", json::Value(std::move(seqs))},
        {"stats", json::Value(json::Value::Object{
                      {"inserts", num(stats_.inserts)},
                      {"erases", num(stats_.erases)},
                      {"reversals", num(stats_.reversals)},
                      {"moves", num(stats_.moves)},
                      {"rotations", num(stats_.rotations)},
                      {"queries", num(stats_.queries)},
                      {"rejected", num(stats_.rejected)},
                  })},
    });
}

SequenceTreap SequenceTreap::fromJson(const core::json::Value& v) {
    constexpr const char* kWhat = "SequenceTreap::fromJson";
    strictKeys(v,
               {"format", "rngHi", "rngLo", "nextSeq", "values", "prioHi",
                "prioLo", "seqs", "stats"},
               kWhat);
    const auto* format = v.find("format");
    if (!format || format->asString() != "lumen-core15-sequencetreap/1")
        throw std::invalid_argument(std::string(kWhat) + ": bad format");
    const std::uint64_t rngHi = countField(v, "rngHi", kWhat);
    const std::uint64_t rngLo = countField(v, "rngLo", kWhat);
    if (rngHi > 0xFFFFFFFFULL || rngLo > 0xFFFFFFFFULL)
        throw std::invalid_argument(std::string(kWhat) +
                                    ": rng half > 32bit");
    const std::uint64_t nextSeq = countField(v, "nextSeq", kWhat);
    const auto* values = v.find("values");
    const auto* prioHi = v.find("prioHi");
    const auto* prioLo = v.find("prioLo");
    const auto* seqs = v.find("seqs");
    if (!values || !values->isArray() || !prioHi || !prioHi->isArray() ||
        !prioLo || !prioLo->isArray() || !seqs || !seqs->isArray())
        throw std::invalid_argument(std::string(kWhat) +
                                    ": missing node arrays");
    const std::size_t n = values->asArray().size();
    if (n > kMaxSize || prioHi->asArray().size() != n ||
        prioLo->asArray().size() != n || seqs->asArray().size() != n)
        throw std::invalid_argument(std::string(kWhat) +
                                    ": node array size mismatch/cap");
    if (nextSeq < n)
        throw std::invalid_argument(std::string(kWhat) +
                                    ": nextSeq below node count");
    auto half = [&](const json::Value& x) -> std::uint64_t {
        if (!x.isNumber() || !std::isfinite(x.asNumber()) ||
            std::floor(x.asNumber()) != x.asNumber() || x.asNumber() < 0 ||
            x.asNumber() > 4294967295.0)
            throw std::invalid_argument(std::string(kWhat) +
                                        ": priority half out of range");
        return static_cast<std::uint64_t>(x.asNumber());
    };
    SequenceTreap out(0);
    out.rngState_ = (rngHi << 32) | rngLo;
    out.nextSeq_ = nextSeq;
    out.pool_.reserve(n);
    std::set<std::uint64_t> seenSeqs;
    for (std::size_t i = 0; i < n; ++i) {
        const auto& xv = values->asArray()[i];
        if (!xv.isNumber() || !std::isfinite(xv.asNumber()) ||
            std::floor(xv.asNumber()) != xv.asNumber() ||
            xv.asNumber() > static_cast<double>(kMaxAbsValue) ||
            xv.asNumber() < -static_cast<double>(kMaxAbsValue))
            throw std::invalid_argument(std::string(kWhat) +
                                        ": value out of bound");
        const auto& xs = seqs->asArray()[i];
        if (!xs.isNumber() || !std::isfinite(xs.asNumber()) ||
            std::floor(xs.asNumber()) != xs.asNumber() ||
            xs.asNumber() < 0 ||
            xs.asNumber() >= static_cast<double>(nextSeq))
            throw std::invalid_argument(std::string(kWhat) +
                                        ": seq out of range");
        const std::uint64_t seq = static_cast<std::uint64_t>(xs.asNumber());
        if (!seenSeqs.insert(seq).second)
            throw std::invalid_argument(std::string(kWhat) +
                                        ": duplicate seq");
        Node node;
        node.value = static_cast<std::int64_t>(xv.asNumber());
        node.priority = (half(prioHi->asArray()[i]) << 32) |
                        half(prioLo->asArray()[i]);
        node.seq = seq;
        node.sum = node.mn = node.mx = node.value;
        out.pool_.push_back(node);
    }
    // Rebuild the Cartesian tree of the saved inorder sequence
    // under (priority, seq) precedence — the exact saved shape.
    std::vector<int> stack;
    for (std::size_t i = 0; i < n; ++i) {
        const int cur = static_cast<int>(i);
        int last = -1;
        while (!stack.empty()) {
            const Node& top = out.pool_[static_cast<std::size_t>(stack.back())];
            const Node& c = out.pool_[static_cast<std::size_t>(cur)];
            const bool topHigher =
                top.priority < c.priority ||
                (top.priority == c.priority && top.seq < c.seq);
            if (topHigher) break;
            last = stack.back();
            stack.pop_back();
        }
        out.pool_[static_cast<std::size_t>(cur)].left = last;
        if (!stack.empty())
            out.pool_[static_cast<std::size_t>(stack.back())].right = cur;
        stack.push_back(cur);
    }
    out.root_ = stack.empty() ? -1 : stack.front();
    if (out.height() > kMaxHeight)
        throw std::invalid_argument(
            std::string(kWhat) +
            ": shape deeper than kMaxHeight (refusing degenerate "
            "chain)");
    if (out.root_ >= 0) {
        std::vector<int> order;
        std::vector<int> todo{out.root_};
        while (!todo.empty()) {
            const int t = todo.back();
            todo.pop_back();
            order.push_back(t);
            const Node& nd = out.pool_[static_cast<std::size_t>(t)];
            if (nd.left >= 0) todo.push_back(nd.left);
            if (nd.right >= 0) todo.push_back(nd.right);
        }
        for (auto it = order.rbegin(); it != order.rend(); ++it)
            out.pull(*it);
    }
    const auto* stats = v.find("stats");
    if (!stats) throw std::invalid_argument(std::string(kWhat) + ": no stats");
    strictKeys(*stats,
               {"inserts", "erases", "reversals", "moves", "rotations",
                "queries", "rejected"},
               kWhat);
    out.stats_.inserts = countField(*stats, "inserts", kWhat);
    out.stats_.erases = countField(*stats, "erases", kWhat);
    out.stats_.reversals = countField(*stats, "reversals", kWhat);
    out.stats_.moves = countField(*stats, "moves", kWhat);
    out.stats_.rotations = countField(*stats, "rotations", kWhat);
    out.stats_.queries = countField(*stats, "queries", kWhat);
    out.stats_.rejected = countField(*stats, "rejected", kWhat);
    if (out.stats_.inserts < out.stats_.erases ||
        out.stats_.inserts - out.stats_.erases != n)
        throw std::invalid_argument(
            std::string(kWhat) +
            ": inserts-erases != size accounting broken");
    return out;
}

}  // namespace lumen::core15

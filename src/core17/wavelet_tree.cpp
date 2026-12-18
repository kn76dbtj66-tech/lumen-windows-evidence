#include "lumen/core17/wavelet_tree.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <set>
#include <stdexcept>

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
}  // namespace

[[noreturn]] void WaveletTree::reject(const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument(msg);
}

WaveletTree::WaveletTree(std::vector<std::uint32_t> values)
    : values_(std::move(values)) {
    if (values_.size() > kMaxSize)
        throw std::invalid_argument("WaveletTree: size cap exceeded");
    uniq_ = values_;
    std::sort(uniq_.begin(), uniq_.end());
    uniq_.erase(std::unique(uniq_.begin(), uniq_.end()), uniq_.end());
    if (!values_.empty()) {
        std::vector<std::uint32_t> codes(values_.size());
        for (std::size_t i = 0; i < values_.size(); ++i)
            codes[i] = static_cast<std::uint32_t>(
                std::lower_bound(uniq_.begin(), uniq_.end(), values_[i]) -
                uniq_.begin());
        root_ = build(codes, 0, codes.size(), 0,
                      static_cast<std::uint32_t>(uniq_.size() - 1));
    }
}

int WaveletTree::build(std::vector<std::uint32_t>& codes, std::size_t begin,
                       std::size_t end, std::uint32_t lo, std::uint32_t hi) {
    const int self = static_cast<int>(nodes_.size());
    nodes_.push_back(Node{});
    nodes_[self].lo = lo;
    nodes_[self].hi = hi;
    nodes_[self].pref.assign(end - begin + 1, 0);
    if (lo == hi) return self;  // leaf: every element is this value
    const std::uint32_t mid = lo + (hi - lo) / 2;
    std::vector<std::uint32_t> left, right;
    left.reserve(end - begin);
    right.reserve(end - begin);
    for (std::size_t i = begin; i < end; ++i) {
        if (codes[i] <= mid) {
            left.push_back(codes[i]);
        } else {
            right.push_back(codes[i]);
        }
        nodes_[self].pref[i - begin + 1] =
            static_cast<std::uint32_t>(left.size());
    }
    // Children own contiguous sub-sequences; recurse on copies so
    // this node's pref stays the only record of the partition.
    const int l = build(left, 0, left.size(), lo, mid);
    const int r = build(right, 0, right.size(), mid + 1, hi);
    nodes_[self].left = l;
    nodes_[self].right = r;
    return self;
}

std::optional<std::uint32_t> WaveletTree::min() const {
    if (uniq_.empty()) return std::nullopt;
    return uniq_.front();
}
std::optional<std::uint32_t> WaveletTree::max() const {
    if (uniq_.empty()) return std::nullopt;
    return uniq_.back();
}

std::uint32_t WaveletTree::at(std::size_t index) const {
    if (index >= values_.size()) reject("WaveletTree: index out of range");
    return values_[index];
}

void WaveletTree::requireRange(std::size_t l, std::size_t r) const {
    if (l > r) reject("WaveletTree: l > r");
    if (r >= values_.size())
        reject("WaveletTree: index range out of bounds");
}

std::uint64_t WaveletTree::countRec(int node, std::size_t l, std::size_t r,
                                    std::uint32_t qlo,
                                    std::uint32_t qhi) const {
    // [l, r) positions inside this node's segment; [qlo, qhi] codes.
    const Node& n = nodes_[node];
    if (l >= r || qhi < n.lo || qlo > n.hi) return 0;
    if (qlo <= n.lo && n.hi <= qhi) return r - l;
    const std::size_t leftL = n.pref[l];
    const std::size_t leftR = n.pref[r];
    const std::size_t rightL = l - leftL;
    const std::size_t rightR = r - leftR;
    return countRec(n.left, leftL, leftR, qlo, qhi) +
           countRec(n.right, rightL, rightR, qlo, qhi);
}

std::uint64_t WaveletTree::countInRange(std::size_t l, std::size_t r,
                                        std::uint32_t lo,
                                        std::uint32_t hi) const {
    requireRange(l, r);
    if (lo > hi) reject("WaveletTree: lo > hi");
    ++stats_.queries;
    // Clamp the value window to the compressed domain; values
    // outside [min,max] simply match nothing on that side. This is
    // not query clamping: the count is still exact for [lo,hi].
    const auto loIt = std::lower_bound(uniq_.begin(), uniq_.end(), lo);
    const auto hiIt = std::upper_bound(uniq_.begin(), uniq_.end(), hi);
    if (loIt == hiIt) return 0;
    const auto qlo = static_cast<std::uint32_t>(loIt - uniq_.begin());
    const auto qhi = static_cast<std::uint32_t>(hiIt - uniq_.begin() - 1);
    return countRec(root_, l, r + 1, qlo, qhi);
}

std::uint64_t WaveletTree::countValue(std::size_t l, std::size_t r,
                                      std::uint32_t value) const {
    return countInRange(l, r, value, value);
}

std::uint64_t WaveletTree::countLessThan(std::size_t l, std::size_t r,
                                         std::uint32_t value) const {
    requireRange(l, r);
    if (value == 0) {
        ++stats_.queries;
        return 0;
    }
    return countInRange(l, r, 0, value - 1);
}

std::uint64_t WaveletTree::countLessOrEqual(std::size_t l, std::size_t r,
                                            std::uint32_t value) const {
    return countInRange(l, r, 0, value);
}

std::uint32_t WaveletTree::kthSmallest(std::size_t l, std::size_t r,
                                       std::size_t k) const {
    requireRange(l, r);
    if (k >= r - l + 1) reject("WaveletTree: k past range length");
    ++stats_.queries;
    int node = root_;
    std::size_t begin = l, end = r + 1;  // [begin, end) in segment
    while (nodes_[node].lo != nodes_[node].hi) {
        const Node& n = nodes_[node];
        const std::size_t leftBegin = n.pref[begin];
        const std::size_t leftEnd = n.pref[end];
        const std::size_t leftCount = leftEnd - leftBegin;
        if (k < leftCount) {
            begin = leftBegin;
            end = leftEnd;
            node = n.left;
        } else {
            k -= leftCount;
            begin = begin - leftBegin;
            end = end - leftEnd;
            node = n.right;
        }
    }
    return uniq_[nodes_[node].lo];
}

std::uint32_t WaveletTree::quantileExact(std::size_t l, std::size_t r,
                                         double q) const {
    requireRange(l, r);
    if (!std::isfinite(q) || q < 0.0 || q > 1.0)
        reject("WaveletTree: q must be in [0,1]");
    const std::size_t len = r - l + 1;
    std::size_t rank = 0;
    if (q > 0.0) {
        rank = static_cast<std::size_t>(
                   std::ceil(q * static_cast<double>(len))) -
               1;
        if (rank >= len) rank = len - 1;
    }
    return kthSmallest(l, r, rank);
}

std::string WaveletTree::explain() const {
    return "WaveletTree: exact order statistics over a snapshot of " +
           std::to_string(values_.size()) + " values (" +
           std::to_string(uniq_.size()) +
           " distinct). Counts and quantiles are exact for the "
           "stored sequence, not sketch estimates; the sequence is "
           "immutable, so appending means rebuilding. Out-of-range "
           "queries throw instead of clamping.";
}

core::json::Value WaveletTree::toJson() const {
    json::Value::Array vals;
    vals.reserve(values_.size());
    for (std::uint32_t v : values_) vals.emplace_back(num(v));
    json::Value::Object stats;
    stats.emplace_back("queries", num(stats_.queries));
    stats.emplace_back("rejected", num(stats_.rejected));
    json::Value::Object root;
    root.emplace_back("format", json::Value("lumen-core17-wavelet/1"));
    root.emplace_back("values", json::Value(std::move(vals)));
    root.emplace_back("stats", json::Value(std::move(stats)));
    return json::Value(std::move(root));
}

WaveletTree WaveletTree::fromJson(const core::json::Value& v) {
    strictKeys(v, {"format", "values", "stats"}, "wavelet");
    const auto* fmt = v.find("format");
    if (!fmt || !fmt->isString() ||
        fmt->asString() != "lumen-core17-wavelet/1")
        throw std::invalid_argument("wavelet: bad format");
    const auto* vals = v.find("values");
    if (!vals || !vals->isArray())
        throw std::invalid_argument("wavelet: bad values");
    if (vals->asArray().size() > kMaxSize)
        throw std::invalid_argument("wavelet: over size cap");
    std::vector<std::uint32_t> values;
    values.reserve(vals->asArray().size());
    for (const auto& el : vals->asArray()) {
        if (!el.isNumber() || !std::isfinite(el.asNumber()))
            throw std::invalid_argument("wavelet: bad value");
        const double d = el.asNumber();
        if (d < 0 || std::floor(d) != d || d > 4294967295.0)
            throw std::invalid_argument("wavelet: value out of uint32");
        values.push_back(static_cast<std::uint32_t>(d));
    }
    const auto* st = v.find("stats");
    if (!st) throw std::invalid_argument("wavelet: missing stats");
    strictKeys(*st, {"queries", "rejected"}, "wavelet.stats");
    WaveletTree tree(std::move(values));
    tree.stats_.queries = countField(*st, "queries", "wavelet.stats");
    tree.stats_.rejected = countField(*st, "rejected", "wavelet.stats");
    return tree;
}

}  // namespace lumen::core17

#include "lumen/core8/selection_mask.hpp"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <stdexcept>

namespace lumen::core8 {
namespace {
[[noreturn]] void fail(const std::string& msg) { throw std::invalid_argument(msg); }
void checkSize(std::size_t size) {
    if (size > SelectionMask::kMaxSize)
        fail("SelectionMask: size " + std::to_string(size) + " exceeds max " +
             std::to_string(SelectionMask::kMaxSize));
}
std::string trim(const std::string& s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}
std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
// Parse a 1-based position; rejects empty, signs, junk and overflow.
std::size_t parsePos(const std::string& tok, const std::string& whole) {
    if (tok.empty()) fail("SelectionMask: empty position in '" + whole + "'");
    std::size_t v = 0;
    for (char c : tok) {
        if (!std::isdigit(static_cast<unsigned char>(c)))
            fail("SelectionMask: invalid position '" + tok + "' in '" + whole + "'");
        if (v > (SelectionMask::kMaxSize) / 10)
            fail("SelectionMask: position too large in '" + whole + "'");
        v = v * 10 + static_cast<std::size_t>(c - '0');
    }
    if (v == 0) fail("SelectionMask: positions are 1-based, got 0 in '" + whole + "'");
    return v;
}
}  // namespace

SelectionMask::SelectionMask(std::size_t size) : size_(size) {
    checkSize(size);
    words_.assign((size + 63) / 64, 0);
}

void SelectionMask::maskTail() {
    if (size_ % 64 != 0 && !words_.empty())
        words_.back() &= (std::uint64_t{1} << (size_ % 64)) - 1;
}
void SelectionMask::checkIndex(std::size_t i, const char* what) const {
    if (i >= size_)
        fail(std::string("SelectionMask::") + what + ": index " + std::to_string(i) +
             " out of range (size " + std::to_string(size_) + ")");
}
void SelectionMask::checkSameSize(const SelectionMask& o, const char* what) const {
    if (size_ != o.size_)
        fail(std::string("SelectionMask::") + what + ": size mismatch (" +
             std::to_string(size_) + " vs " + std::to_string(o.size_) + ")");
}

SelectionMask SelectionMask::none(std::size_t size) { return SelectionMask(size); }
SelectionMask SelectionMask::all(std::size_t size) {
    SelectionMask m(size);
    m.setAll();
    return m;
}
SelectionMask SelectionMask::range(std::size_t size, std::size_t first,
                                   std::size_t lastInclusive) {
    SelectionMask m(size);
    m.setRange(first, lastInclusive);
    return m;
}
SelectionMask SelectionMask::everyNth(std::size_t size, std::size_t n, std::size_t offset) {
    if (n == 0) fail("SelectionMask::everyNth: n must be >= 1");
    if (offset >= n) fail("SelectionMask::everyNth: offset must be < n");
    SelectionMask m(size);
    for (std::size_t i = offset; i < size; i += n) m.set(i);
    return m;
}
SelectionMask SelectionMask::blocks(std::size_t size, std::size_t on, std::size_t off) {
    if (on == 0) fail("SelectionMask::blocks: on must be >= 1");
    if (off == 0) fail("SelectionMask::blocks: off must be >= 1 (use all())");
    SelectionMask m(size);
    for (std::size_t i = 0; i < size; ++i)
        if (i % (on + off) < on) m.set(i);
    return m;
}

SelectionMask SelectionMask::parseRangeString(std::size_t size, const std::string& text) {
    SelectionMask m(size);
    const std::string whole = trim(text);
    if (whole.empty() || lower(whole) == "none") return m;
    if (lower(whole) == "all") {
        m.setAll();
        return m;
    }
    std::size_t pos = 0;
    while (pos <= whole.size()) {
        const std::size_t comma = whole.find(',', pos);
        const std::string part =
            trim(whole.substr(pos, comma == std::string::npos ? comma : comma - pos));
        if (part.empty()) fail("SelectionMask: empty item in '" + text + "'");
        const std::size_t dash = part.find('-');
        if (dash == std::string::npos) {
            const std::size_t p = parsePos(trim(part), text);
            if (p > size)
                fail("SelectionMask: position " + std::to_string(p) + " exceeds size " +
                     std::to_string(size) + " in '" + text + "'");
            m.set(p - 1);
        } else {
            if (part.find('-', dash + 1) != std::string::npos)
                fail("SelectionMask: malformed range '" + part + "' in '" + text + "'");
            const std::size_t a = parsePos(trim(part.substr(0, dash)), text);
            const std::size_t b = parsePos(trim(part.substr(dash + 1)), text);
            if (b < a)
                fail("SelectionMask: reversed range '" + part + "' in '" + text + "'");
            if (b > size)
                fail("SelectionMask: position " + std::to_string(b) + " exceeds size " +
                     std::to_string(size) + " in '" + text + "'");
            m.setRange(a - 1, b - 1);
        }
        if (comma == std::string::npos) break;
        pos = comma + 1;
        if (pos > whole.size()) fail("SelectionMask: trailing comma in '" + text + "'");
    }
    return m;
}

std::size_t SelectionMask::count() const {
    std::size_t n = 0;
    for (std::uint64_t w : words_) n += static_cast<std::size_t>(std::popcount(w));
    return n;
}
double SelectionMask::fraction() const {
    return size_ == 0 ? 0.0
                      : static_cast<double>(count()) / static_cast<double>(size_);
}
bool SelectionMask::test(std::size_t i) const {
    checkIndex(i, "test");
    return (words_[i / 64] >> (i % 64)) & 1u;
}
void SelectionMask::set(std::size_t i, bool value) {
    checkIndex(i, "set");
    if (value)
        words_[i / 64] |= std::uint64_t{1} << (i % 64);
    else
        words_[i / 64] &= ~(std::uint64_t{1} << (i % 64));
}
bool SelectionMask::toggle(std::size_t i) {
    checkIndex(i, "toggle");
    words_[i / 64] ^= std::uint64_t{1} << (i % 64);
    return test(i);
}
void SelectionMask::setRange(std::size_t first, std::size_t lastInclusive, bool value) {
    checkIndex(first, "setRange");
    checkIndex(lastInclusive, "setRange");
    if (lastInclusive < first) fail("SelectionMask::setRange: last < first");
    for (std::size_t i = first; i <= lastInclusive; ++i) set(i, value);
}
void SelectionMask::toggleRange(std::size_t first, std::size_t lastInclusive) {
    checkIndex(first, "toggleRange");
    checkIndex(lastInclusive, "toggleRange");
    if (lastInclusive < first) fail("SelectionMask::toggleRange: last < first");
    for (std::size_t i = first; i <= lastInclusive; ++i) toggle(i);
}
void SelectionMask::setAll() {
    std::fill(words_.begin(), words_.end(), ~std::uint64_t{0});
    maskTail();
}
void SelectionMask::clearAll() { std::fill(words_.begin(), words_.end(), 0); }
void SelectionMask::invert() {
    for (auto& w : words_) w = ~w;
    maskTail();
}

SelectionMask SelectionMask::inverted() const {
    SelectionMask m = *this;
    m.invert();
    return m;
}
namespace {
template <typename F>
SelectionMask combine(const SelectionMask& a, const SelectionMask& b, const char* what,
                      F f) {
    if (a.size() != b.size())
        fail(std::string("SelectionMask::") + what + ": size mismatch (" +
             std::to_string(a.size()) + " vs " + std::to_string(b.size()) + ")");
    SelectionMask m(a.size());
    // Rebuild through the public index API to stay inside the invariant.
    for (std::size_t i = 0; i < a.size(); ++i)
        if (f(a.test(i), b.test(i))) m.set(i);
    return m;
}
}  // namespace
SelectionMask SelectionMask::united(const SelectionMask& o) const {
    return combine(*this, o, "united", [](bool a, bool b) { return a || b; });
}
SelectionMask SelectionMask::intersected(const SelectionMask& o) const {
    return combine(*this, o, "intersected", [](bool a, bool b) { return a && b; });
}
SelectionMask SelectionMask::subtracted(const SelectionMask& o) const {
    return combine(*this, o, "subtracted", [](bool a, bool b) { return a && !b; });
}
SelectionMask SelectionMask::xorWith(const SelectionMask& o) const {
    return combine(*this, o, "xorWith", [](bool a, bool b) { return a != b; });
}
bool SelectionMask::isSubsetOf(const SelectionMask& o) const {
    checkSameSize(o, "isSubsetOf");
    for (std::size_t i = 0; i < words_.size(); ++i)
        if (words_[i] & ~o.words_[i]) return false;
    return true;
}
bool SelectionMask::overlaps(const SelectionMask& o) const {
    checkSameSize(o, "overlaps");
    for (std::size_t i = 0; i < words_.size(); ++i)
        if (words_[i] & o.words_[i]) return true;
    return false;
}

std::vector<std::size_t> SelectionMask::indices() const {
    std::vector<std::size_t> out;
    out.reserve(count());
    for (std::size_t w = 0; w < words_.size(); ++w) {
        std::uint64_t word = words_[w];
        while (word) {
            out.push_back(w * 64 + static_cast<std::size_t>(std::countr_zero(word)));
            word &= word - 1;
        }
    }
    return out;
}
std::optional<std::size_t> SelectionMask::firstSet() const { return nextSet(0); }
std::optional<std::size_t> SelectionMask::lastSet() const {
    if (size_ == 0) return std::nullopt;
    return prevSet(size_ - 1);
}
std::optional<std::size_t> SelectionMask::nextSet(std::size_t from) const {
    if (from >= size_) return std::nullopt;
    std::size_t w = from / 64;
    std::uint64_t word = words_[w] & (~std::uint64_t{0} << (from % 64));
    for (;;) {
        if (word) return w * 64 + static_cast<std::size_t>(std::countr_zero(word));
        if (++w >= words_.size()) return std::nullopt;
        word = words_[w];
    }
}
std::optional<std::size_t> SelectionMask::prevSet(std::size_t from) const {
    if (size_ == 0) return std::nullopt;
    from = std::min(from, size_ - 1);
    std::size_t w = from / 64;
    const unsigned bit = static_cast<unsigned>(from % 64);
    std::uint64_t word =
        words_[w] & (bit == 63 ? ~std::uint64_t{0} : ((std::uint64_t{1} << (bit + 1)) - 1));
    for (;;) {
        if (word) return w * 64 + 63 - static_cast<std::size_t>(std::countl_zero(word));
        if (w == 0) return std::nullopt;
        word = words_[--w];
    }
}
std::optional<std::size_t> SelectionMask::nthSet(std::size_t n) const {
    for (std::size_t w = 0; w < words_.size(); ++w) {
        std::uint64_t word = words_[w];
        const auto c = static_cast<std::size_t>(std::popcount(word));
        if (n >= c) {
            n -= c;
            continue;
        }
        while (n-- > 0) word &= word - 1;
        return w * 64 + static_cast<std::size_t>(std::countr_zero(word));
    }
    return std::nullopt;
}

SelectionMask SelectionMask::shifted(std::int64_t by) const {
    SelectionMask m(size_);
    for (std::size_t i : indices()) {
        const std::int64_t j = static_cast<std::int64_t>(i) + by;
        if (j >= 0 && j < static_cast<std::int64_t>(size_))
            m.set(static_cast<std::size_t>(j));
    }
    return m;
}
SelectionMask SelectionMask::rotated(std::int64_t by) const {
    SelectionMask m(size_);
    if (size_ == 0) return m;
    const std::int64_t n = static_cast<std::int64_t>(size_);
    const std::int64_t k = ((by % n) + n) % n;
    for (std::size_t i : indices())
        m.set(static_cast<std::size_t>((static_cast<std::int64_t>(i) + k) % n));
    return m;
}
SelectionMask SelectionMask::resized(std::size_t newSize) const {
    SelectionMask m(newSize);
    const std::size_t keep = std::min(size_, newSize);
    for (std::size_t i = 0; i < keep; ++i)
        if (test(i)) m.set(i);
    return m;
}

std::string SelectionMask::toRangeString() const {
    std::string out;
    std::optional<std::size_t> start, prev;
    auto flush = [&] {
        if (!start) return;
        if (!out.empty()) out += ", ";
        out += std::to_string(*start + 1);
        if (*prev != *start) out += "-" + std::to_string(*prev + 1);
    };
    for (std::size_t i : indices()) {
        if (start && i == *prev + 1) {
            prev = i;
        } else {
            flush();
            start = prev = i;
        }
    }
    flush();
    return out;
}
std::string SelectionMask::explain() const {
    const std::size_t c = count();
    std::string s = std::to_string(c) + " of " + std::to_string(size_) + " selected";
    if (size_ > 0)
        s += " (" + std::to_string(static_cast<long long>(std::llround(fraction() * 100))) +
             "%)";
    if (c > 0) s += ": " + toRangeString();
    return s;
}

core::json::Value SelectionMask::toJson() const {
    core::json::Value::Array idx;
    for (std::size_t i : indices()) idx.push_back(core::json::Value(static_cast<double>(i)));
    core::json::Value v(core::json::Value::Object{});
    v.set("format", core::json::Value("lumen-core8-mask/1"));
    v.set("size", core::json::Value(static_cast<double>(size_)));
    v.set("indices", core::json::Value(std::move(idx)));
    return v;
}
SelectionMask SelectionMask::fromJson(const core::json::Value& v) {
    if (!v.isObject()) fail("SelectionMask::fromJson: not an object");
    for (const auto& [k, val] : v.asObject()) {
        (void)val;
        if (k != "format" && k != "size" && k != "indices")
            fail("SelectionMask::fromJson: unknown key '" + k + "'");
    }
    const auto* fmt = v.find("format");
    if (!fmt || !fmt->isString() || fmt->asString() != "lumen-core8-mask/1")
        fail("SelectionMask::fromJson: bad or missing format");
    const auto* sz = v.find("size");
    if (!sz || !sz->isNumber() || std::floor(sz->asNumber()) != sz->asNumber() ||
        sz->asNumber() < 0 || sz->asNumber() > static_cast<double>(kMaxSize))
        fail("SelectionMask::fromJson: bad size");
    const auto* idx = v.find("indices");
    if (!idx || !idx->isArray()) fail("SelectionMask::fromJson: bad indices");
    SelectionMask m(static_cast<std::size_t>(sz->asNumber()));
    for (const auto& e : idx->asArray()) {
        if (!e.isNumber() || std::floor(e.asNumber()) != e.asNumber() || e.asNumber() < 0 ||
            e.asNumber() >= static_cast<double>(m.size_))
            fail("SelectionMask::fromJson: index out of range");
        const auto i = static_cast<std::size_t>(e.asNumber());
        if (m.test(i)) fail("SelectionMask::fromJson: duplicate index " + std::to_string(i));
        m.set(i);
    }
    return m;
}

}  // namespace lumen::core8

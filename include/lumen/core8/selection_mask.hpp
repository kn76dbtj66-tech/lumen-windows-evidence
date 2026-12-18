#pragma once
// LUMEN core8 — selection masks: fixed-size bitmask algebra for fixture /
// channel / cue selection. Pure logic, no I/O, no output (demo mode only).
//
// Indices are 0-based in code; the human range-string form is 1-based
// ("1-3, 5" selects indices 0,1,2,4), matching console fixture numbering.
// Invariant: bits at or beyond size() are always zero, so equality is exact.
// Every invalid index/size/mismatch throws std::invalid_argument naming the
// cause — nothing is silently clamped or ignored.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core8 {

class SelectionMask {
public:
    static constexpr std::size_t kMaxSize = std::size_t{1} << 24;

    explicit SelectionMask(std::size_t size = 0);

    // Factories (all validate size and parameters).
    static SelectionMask none(std::size_t size);
    static SelectionMask all(std::size_t size);
    static SelectionMask range(std::size_t size, std::size_t first, std::size_t lastInclusive);
    // Positions offset, offset+n, offset+2n, ... (offset < n). n==1 => all.
    static SelectionMask everyNth(std::size_t size, std::size_t n, std::size_t offset = 0);
    // Repeating blocks: `on` selected then `off` skipped (e.g. 2-on/2-off).
    static SelectionMask blocks(std::size_t size, std::size_t on, std::size_t off);
    // 1-based human form: "1-3, 5, 9-9", "all", "none", "" (empty = none).
    // Whitespace tolerated; reversed ranges / out-of-range / junk throw.
    static SelectionMask parseRangeString(std::size_t size, const std::string& text);

    [[nodiscard]] std::size_t size() const { return size_; }
    [[nodiscard]] std::size_t count() const;
    [[nodiscard]] bool empty() const { return count() == 0; }  // none selected
    [[nodiscard]] bool full() const { return count() == size_; }
    [[nodiscard]] bool any() const { return count() != 0; }
    [[nodiscard]] double fraction() const;  // count/size, 0 when size==0

    [[nodiscard]] bool test(std::size_t index) const;
    void set(std::size_t index, bool value = true);
    void clear(std::size_t index) { set(index, false); }
    bool toggle(std::size_t index);  // returns the new value
    void setRange(std::size_t first, std::size_t lastInclusive, bool value = true);
    void clearRange(std::size_t first, std::size_t lastInclusive) {
        setRange(first, lastInclusive, false);
    }
    void toggleRange(std::size_t first, std::size_t lastInclusive);
    void setAll();
    void clearAll();
    void invert();  // in place, within size()

    // Algebra. Sizes must match exactly or it throws (no implicit resize).
    [[nodiscard]] SelectionMask inverted() const;
    [[nodiscard]] SelectionMask united(const SelectionMask& o) const;
    [[nodiscard]] SelectionMask intersected(const SelectionMask& o) const;
    [[nodiscard]] SelectionMask subtracted(const SelectionMask& o) const;  // this - o
    [[nodiscard]] SelectionMask xorWith(const SelectionMask& o) const;
    [[nodiscard]] bool isSubsetOf(const SelectionMask& o) const;
    [[nodiscard]] bool overlaps(const SelectionMask& o) const;
    [[nodiscard]] bool disjoint(const SelectionMask& o) const { return !overlaps(o); }
    bool operator==(const SelectionMask& o) const {
        return size_ == o.size_ && words_ == o.words_;
    }
    bool operator!=(const SelectionMask& o) const { return !(*this == o); }

    // Traversal, all in ascending index order.
    [[nodiscard]] std::vector<std::size_t> indices() const;
    [[nodiscard]] std::optional<std::size_t> firstSet() const;
    [[nodiscard]] std::optional<std::size_t> lastSet() const;
    [[nodiscard]] std::optional<std::size_t> nextSet(std::size_t fromInclusive) const;
    [[nodiscard]] std::optional<std::size_t> prevSet(std::size_t fromInclusive) const;
    [[nodiscard]] std::optional<std::size_t> nthSet(std::size_t n) const;  // 0-based n

    // Fixed-size shifts: bits leaving the mask are dropped, zeros enter.
    [[nodiscard]] SelectionMask shifted(std::int64_t by) const;  // + = towards higher index
    [[nodiscard]] SelectionMask rotated(std::int64_t by) const;   // wraps within size()
    // New size, prefix preserved; shrinking drops high bits, growing pads 0.
    [[nodiscard]] SelectionMask resized(std::size_t newSize) const;

    [[nodiscard]] std::string toRangeString() const;  // 1-based, "" when empty
    [[nodiscard]] std::string explain() const;        // AI/human summary line

    // Strict JSON: {"format":"lumen-core8-mask/1","size":N,"indices":[...]}.
    // fromJson validates everything before constructing (atomic by value).
    [[nodiscard]] core::json::Value toJson() const;
    static SelectionMask fromJson(const core::json::Value& v);

private:
    void checkIndex(std::size_t index, const char* what) const;
    void checkSameSize(const SelectionMask& o, const char* what) const;
    void maskTail();
    std::size_t size_ = 0;
    std::vector<std::uint64_t> words_;
};

inline SelectionMask operator|(const SelectionMask& a, const SelectionMask& b) {
    return a.united(b);
}
inline SelectionMask operator&(const SelectionMask& a, const SelectionMask& b) {
    return a.intersected(b);
}
inline SelectionMask operator^(const SelectionMask& a, const SelectionMask& b) {
    return a.xorWith(b);
}
inline SelectionMask operator-(const SelectionMask& a, const SelectionMask& b) {
    return a.subtracted(b);
}
inline SelectionMask operator~(const SelectionMask& a) { return a.inverted(); }

}  // namespace lumen::core8

#pragma once
// DMX range algebra (lumen::fix3): inclusive 8-bit ranges as values, set
// operations over them, percent/16-bit conversions, quantisation/snapping.
// Pure data math; demo mode only, nothing here emits output.
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix3 {

struct DmxRange {
    int lo = 0, hi = 255; // inclusive
    [[nodiscard]] bool valid() const { return lo >= 0 && hi <= 255 && lo <= hi; }
    [[nodiscard]] int width() const { return valid() ? hi - lo + 1 : 0; }
    [[nodiscard]] bool contains(int v) const { return v >= lo && v <= hi; }
    [[nodiscard]] bool overlaps(const DmxRange& o) const { return lo <= o.hi && o.lo <= hi; }
    [[nodiscard]] bool adjacentTo(const DmxRange& o) const {
        return hi + 1 == o.lo || o.hi + 1 == lo;
    }
    [[nodiscard]] std::optional<DmxRange> intersection(const DmxRange& o) const;
    [[nodiscard]] DmxRange clamped() const; // into 0..255, lo<=hi
    [[nodiscard]] std::string toString() const; // "0-255", "128"
    bool operator==(const DmxRange&) const = default;
};

// Normalised set of DMX values: sorted, disjoint, non-adjacent ranges.
class RangeSet {
public:
    RangeSet() = default;
    explicit RangeSet(std::vector<DmxRange> ranges); // normalises (clamps, merges)
    static RangeSet full();
    static RangeSet single(int v);
    [[nodiscard]] const std::vector<DmxRange>& ranges() const { return ranges_; }
    [[nodiscard]] bool empty() const { return ranges_.empty(); }
    [[nodiscard]] bool isFull() const { return covered() == 256; }
    [[nodiscard]] int covered() const;
    [[nodiscard]] double percentCovered() const { return covered() * 100.0 / 256.0; }
    [[nodiscard]] bool contains(int v) const;
    [[nodiscard]] std::vector<DmxRange> gaps() const; // complement within 0..255
    [[nodiscard]] RangeSet unite(const RangeSet& o) const;
    [[nodiscard]] RangeSet intersect(const RangeSet& o) const;
    [[nodiscard]] RangeSet subtract(const RangeSet& o) const;
    [[nodiscard]] RangeSet complement() const { return RangeSet(gaps()); }
    [[nodiscard]] RangeSet symmetricDifference(const RangeSet& o) const;
    [[nodiscard]] bool isSubsetOf(const RangeSet& o) const;
    [[nodiscard]] std::string toString() const; // "0-15, 32-63" / "(empty)"
    bool operator==(const RangeSet& o) const { return ranges_ == o.ranges_; }

private:
    std::vector<DmxRange> ranges_;
};

enum class Rounding { Floor, Nearest, Ceil };
// Percent (0..100, clamped) <-> DMX. Nearest is the console convention:
// 50% -> 128, 100% -> 255.
[[nodiscard]] int percentToDmx(double percent, Rounding r = Rounding::Nearest);
[[nodiscard]] double dmxToPercent(int dmx);
// 16/24-bit coarse+fine packing. Inputs clamped to bytes.
[[nodiscard]] std::uint32_t combine16(int coarse, int fine);
[[nodiscard]] std::pair<int, int> split16(std::uint32_t value); // {coarse, fine}
[[nodiscard]] std::uint32_t combine24(int coarse, int fine, int ultraFine);
[[nodiscard]] double value16ToPercent(std::uint32_t value);
[[nodiscard]] std::uint32_t percentToValue16(double percent);
// Snap to `steps` evenly spaced levels across 0..255 (steps>=2; else identity).
[[nodiscard]] int quantizeDmx(int value, int steps);
// Nearest boundary within tolerance (inclusive), else the value unchanged.
[[nodiscard]] int snapToBoundary(int value, const std::vector<int>& boundaries, int tolerance);
// Centre deadband (pan/tilt centre detent): values within width/2 of centre
// collapse to centre. width<=0 = identity.
[[nodiscard]] int applyDeadband(int value, int centre, int width);

} // namespace lumen::fix3

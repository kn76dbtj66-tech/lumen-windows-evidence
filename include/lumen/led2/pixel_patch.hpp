#pragma once
// Pixel patch planning: lay pixel runs (strips, bars, matrices, panel blocks)
// onto DMX universes without ever splitting one pixel across a universe
// boundary, honouring grouping, alignment, reserved ranges and existing
// occupants. Pure planning -- nothing is transmitted.
#include "lumen/led2/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::led2 {

inline constexpr int kDmxUniverseCapacity = 512;
inline constexpr int kSacnMaxUniverse = 63999;   // sACN universe 1..63999
inline constexpr int kArtNetMaxPortAddress = 32767; // 15-bit Port-Address

// Channel layout of one control pixel. Order matters for wiring reports;
// channelsPerPixel() is what the patch arithmetic uses.
enum class ColorFormat { Mono, RGB, GRB, BGR, RGBW, GRBW, RGBA, RGBWA, RGBWAUV };
int channelsPerPixel(ColorFormat f);
const char* toString(ColorFormat f);
// Component letter at channel offset 0..channels-1 ('\0' if out of range),
// e.g. GRB -> 'G','R','B'. Lets a UI label every patched slot.
char componentAt(ColorFormat f, int channelOffset);

struct PixelRunSpec {
    std::string id;
    std::string name;
    std::int64_t pixelCount = 0;              // physical pixels
    ColorFormat format = ColorFormat::RGB;
    int groupSize = 1;                        // physical px per control pixel
    bool allowSplitAcrossUniverses = true;    // false: whole run in one universe
    bool alignToUniverse = false;             // start at slot 1 of a fresh universe
    int startUniverse = 0;                    // 0 = planner chooses; else 1-based pin
    int startAddress = 0;                     // 0 = planner chooses; else 1..512 pin
    bool enabled = true;
    bool operator==(const PixelRunSpec&) const = default;
    // Control pixels after grouping (ceil: a partial last group still costs
    // a full control pixel). 0 for invalid specs.
    [[nodiscard]] std::int64_t controlPixels() const;
    [[nodiscard]] std::int64_t channels() const { return controlPixels() * channelsPerPixel(format); }
};

// A range already taken by something else (conventional fixtures, another
// pixel system). The planner routes around these; it never overlaps them.
struct ReservedRange {
    int universe = 1;
    int start = 1; // 1-based inclusive
    int end = 0;   // inclusive
    std::string label;
    [[nodiscard]] bool valid(int capacity = kDmxUniverseCapacity) const {
        return universe >= 1 && start >= 1 && end >= start && end <= capacity;
    }
    bool operator==(const ReservedRange&) const = default;
};

struct PixelPatchOptions {
    int universeCapacity = kDmxUniverseCapacity;
    int firstUniverse = 1;
    int maxUniverses = 0;        // 0 = unlimited (still bounded by protocol checks)
    int gapChannels = 0;         // spare slots left between consecutive runs
    bool compact = true;         // false: every run starts a fresh universe
};

struct PixelSegment {
    std::string runId;
    int segmentIndex = 0;        // 0-based within the run
    int universe = 1;
    int startAddress = 1;        // 1-based
    int endAddress = 0;          // inclusive
    std::int64_t firstControlPixel = 0; // 0-based within the run
    std::int64_t controlPixels = 0;
    [[nodiscard]] int channels() const { return endAddress >= startAddress ? endAddress - startAddress + 1 : 0; }
    bool operator==(const PixelSegment&) const = default;
};

struct RunPatchSummary {
    std::string runId;
    std::int64_t physicalPixels = 0;
    std::int64_t controlPixels = 0;
    std::int64_t channels = 0;
    int firstUniverse = 0, lastUniverse = 0; // 0 = unplaced
    int segmentCount = 0;
    bool placed = false;
};

struct UniverseUsage {
    int universe = 1;
    int usedChannels = 0;      // pixel segments only
    int reservedChannels = 0;
    int freeChannels = 0;
    int segmentCount = 0;
    double utilization = 0;    // used / capacity, 0..1
};

struct PixelPatchPlan {
    std::vector<PixelSegment> segments;
    std::vector<RunPatchSummary> runs;
    std::vector<UniverseUsage> universes;
    IssueList issues;
    std::int64_t totalPhysicalPixels = 0;
    std::int64_t totalControlPixels = 0;
    std::int64_t totalChannels = 0;
    int universesUsed = 0;
    double meanUtilization = 0; // over used universes, 0..1
    [[nodiscard]] bool ok() const { return !hasErrors(issues); }
    [[nodiscard]] const RunPatchSummary* summary(const std::string& runId) const;
};

// Sequential deterministic planner. Runs are placed in input order (pinned
// runs at their pin, checked against everything already placed/reserved);
// a pixel is atomic: if the next pixel does not fit the slots left in the
// current universe, the run continues at slot 1 of the next universe and
// the tail slots stay free (reported via UniverseUsage).
PixelPatchPlan planPixelPatch(const std::vector<PixelRunSpec>& runs,
                              const PixelPatchOptions& options = {},
                              const std::vector<ReservedRange>& reserved = {});

// Independent checker for any segment list (e.g. an imported patch):
// overlaps, out-of-capacity slots, duplicate segment indices, and -- when
// `runs` are given -- control-pixel coverage gaps/overlaps per run.
IssueList validatePixelSegments(const std::vector<PixelSegment>& segments,
                                const std::vector<PixelRunSpec>& runs = {},
                                int universeCapacity = kDmxUniverseCapacity);

struct PixelLocation {
    int universe = 0;
    int address = 0;            // 1-based start slot of the control pixel
    std::int64_t controlPixel = 0;
    int segmentIndex = -1;
};
// Where does physical pixel `physicalPixel` (0-based) of a run land?
// Grouping is applied. nullopt: unknown/unplaced run or out of range.
std::optional<PixelLocation> locatePixel(const PixelPatchPlan& plan,
                                         const std::vector<PixelRunSpec>& runs,
                                         const std::string& runId,
                                         std::int64_t physicalPixel);

// Lower-bound estimate ignoring fragmentation/reservations.
struct PatchEstimate {
    std::int64_t channels = 0;
    int universes = 0;          // ceil with per-pixel atomicity per universe
    int pixelsPerUniverse = 0;  // for the (single) format asked about, else 0
};
PatchEstimate estimatePatch(const std::vector<PixelRunSpec>& runs,
                            int universeCapacity = kDmxUniverseCapacity);

// ---- protocol addressing helpers (numbers only, no output) ----
struct ArtNetAddress { int net = 0, subNet = 0, universe = 0; }; // 7/4/4 bits
// Logical universe (1-based as shown to operators) <-> Art-Net Port-Address
// (0-based 15-bit). logical 1 == Port-Address 0. nullopt outside 1..32768.
std::optional<ArtNetAddress> artNetFromLogical(int logicalUniverse);
std::optional<int> logicalFromArtNet(ArtNetAddress a);
bool sacnUniverseValid(int logicalUniverse); // 1..63999

// ---- matrix wiring order ----
enum class GridStart { TopLeft, TopRight, BottomLeft, BottomRight };
struct GridOrderOptions {
    GridStart start = GridStart::TopLeft;
    bool serpentine = true;  // boustrophedon rows (typical strip matrix)
    bool columnMajor = false; // traverse columns instead of rows
};
// order[chainIndex] = y*width+x for every cell of a width x height matrix.
std::vector<int> gridChainOrder(int width, int height, GridOrderOptions opt = {});
// Inverse: chain index of cell (x,y), -1 if outside.
int gridChainIndex(int width, int height, int x, int y, GridOrderOptions opt = {});

// ---- reports ----
std::string pixelPatchReport(const PixelPatchPlan& plan,
                             const std::vector<PixelRunSpec>& runs);
std::string pixelPatchCsv(const PixelPatchPlan& plan);
std::string pixelPatchJson(const PixelPatchPlan& plan);

} // namespace lumen::led2

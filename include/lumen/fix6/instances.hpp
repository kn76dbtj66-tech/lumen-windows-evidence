#pragma once
// Instance expansion depth (lumen::fix6): one patched fixture type as the
// console actually addresses it -- a main (global) instance plus one
// sub-instance per pixel/cell, each with its own channels, DMX offsets and
// matrix coordinates. Includes patch addressing (universe overflow is
// reported, never silently wrapped), instance selection expressions
// ("1-3,5", "odd", "main", "pixels", "all"), pixel-group resolution and
// matrix wiring orders. Demo mode only: layouts and addresses are data;
// nothing here emits DMX or enables physical output. A coordinate or pixel
// the definition does not declare stays unknown (-1 / warning), never
// invented.
#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "lumen/fixtures/fixture.hpp"

namespace lumen::fix6 {

using fixtures::FixtureDefinition;

enum class InstanceKind { Main, Pixel };
[[nodiscard]] const char* toString(InstanceKind kind);

struct InstanceChannel {
    int slot = 0;          // 1-based DMX slot within the mode
    std::string channelKey;
    std::string attribute;
    bool fine = false;
    int coarseSlot = 0;    // for a fine channel: its coarse slot, else 0
};

struct FixtureInstance {
    std::string id;        // "main" or "pixel:<pixelKey>"
    std::string label;     // "Main" or "Pixel <pixelKey>"
    InstanceKind kind = InstanceKind::Main;
    std::string pixelKey;  // "" for main
    int ordinal = 0;       // 0 = main, 1..N = pixel order in the layout
    int x = -1, y = -1, z = -1; // matrix coordinates, -1 = unknown
    std::vector<InstanceChannel> channels; // slot order, fine included
    std::vector<std::string> attributes;   // distinct coarse, slot order
    bool hasDimmer = false;
    bool hasColor = false; // any ColorAdd_*/ColorSub_* coarse channel
    [[nodiscard]] int firstSlot() const; // 0 when the instance is empty
    [[nodiscard]] int lastSlot() const;
    [[nodiscard]] bool hasAttribute(const std::string& attribute) const;
};

struct InstanceLayout {
    std::string displayName;
    std::string modeName;
    int footprint = 0;
    std::vector<FixtureInstance> instances; // main first, then pixels
    int pixelCount = 0;
    int emptySlots = 0;
    int unknownSlots = 0; // mode slots naming an undefined channel
    bool uniformPixels = true; // every pixel has the same attribute set
    bool hasGlobalDimmer = false;
    bool pixelsHaveDimmer = false;
    // Pixels carry colour but no dimmer of their own: the console must
    // synthesise a virtual dimmer per pixel (scaled by any global dimmer).
    bool needsVirtualDimmer = false;
    std::vector<std::string> warnings;
    [[nodiscard]] const FixtureInstance* instance(const std::string& id) const;
    [[nodiscard]] std::vector<std::string> summaryLines() const;
};

// Expand one personality. Pixel instances come from channel pixelKeys;
// ordering follows the declared matrix pixelKeys when present (declared
// pixels with no channel in this mode still appear, empty, with a warning;
// undeclared pixelKeys are appended in slot order with unknown coordinates
// and a warning). nullopt for an out-of-range mode index.
[[nodiscard]] std::optional<InstanceLayout> expandInstances(
    const FixtureDefinition& def, std::size_t modeIndex);

// ------------------------------------------------------------- addressing
struct InstanceAddress {
    std::string instanceId;
    int universe = 0;      // universe of the instance's first slot
    int address = 0;       // 1-based address of its first slot in `universe`
    int endUniverse = 0;
    int endAddress = 0;    // address of its last slot (may exceed the
                           // universe size when it crosses: no wrapping)
    bool crossesUniverse = false;
    bool empty = false;    // instance has no channels in this mode
};

struct PatchAddressing {
    bool valid = false;    // start address / universe size were usable
    bool fits = false;     // whole footprint inside one universe
    int startAddress = 0, universe = 0, universeSize = 0;
    int endAddress = 0;    // startAddress + footprint - 1 (unwrapped)
    int overflowSlots = 0; // slots past the end of the universe
    std::vector<InstanceAddress> instances;
    std::vector<std::string> warnings;
};

// Address a layout at a patch start. Overflow is reported per instance and
// in total; addresses are never wrapped into the next universe silently.
[[nodiscard]] PatchAddressing addressInstances(const InstanceLayout& layout,
                                               int startAddress, int universe = 1,
                                               int universeSize = 512);

// -------------------------------------------------------------- selection
struct SelectionResult {
    bool ok = false;
    std::vector<std::string> instanceIds; // layout order, de-duplicated
    std::string error;                    // set when !ok; ids then empty
};

// Selection expression over pixel ordinals (1-based):
//   "all" | "main" | "pixels" | "odd" | "even" |
//   comma list of N | N-M (either direction) | "main" | pixel key,
// e.g. "1-3,5", "main,2", "A,C". Case-insensitive keywords. Any invalid
// token fails the whole selection (no partial selection is returned).
[[nodiscard]] SelectionResult parseInstanceSelection(const InstanceLayout& layout,
                                                     const std::string& expression);

// Declared pixel group (matrix pixelGroups) -> instance ids, layout order.
// nullopt when the definition declares no such group.
[[nodiscard]] std::optional<std::vector<std::string>> pixelGroupInstances(
    const FixtureDefinition& def, const InstanceLayout& layout,
    const std::string& groupName);

// ---------------------------------------------------------- matrix orders
enum class MatrixOrder {
    RowMajor,        // x fastest, then y, then z
    ColumnMajor,     // y fastest, then x, then z
    SerpentineRows,  // row-major, odd rows reversed in x
    SerpentineColumns,
    ReverseRowMajor,
};
[[nodiscard]] const char* toString(MatrixOrder order);

// Wiring/visualisation order of every cell of an X*Y*Z matrix as {x,y,z}
// coordinates. A zero/negative axis counts as 1 only when another axis is
// positive (a 1-D strip); all-zero counts yield an empty order.
[[nodiscard]] std::vector<std::array<int, 3>> matrixOrder(
    const std::array<int, 3>& counts, MatrixOrder order);

} // namespace lumen::fix6

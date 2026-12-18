#pragma once
// LUMEN core16 — DMX universe packer (bin packing with alignment).
// The substrate under auto-patch: given fixture footprints, pack
// them into the fewest universes without splitting a fixture,
// honouring per-fixture start-address alignment (some fixtures
// want 2/4/8/16-aligned starts) and reserved channel ranges kept
// free in every universe (house dimmers, safety channels...).
// Pure planning logic, no Qt, no I/O, NO physical output: a
// placement is a proposal for the operator/Copilot to preview
// and apply through the normal undoable patch path, never a
// transmission. Demo mode only, like everything in LUMEN.
//
// Honesty rules:
//  * `optimal` is true ONLY when proven: either the exact
//    branch-and-bound solver finished, or the placement meets
//    the stated lower bound. A heuristic result says so in
//    `method`, with the lower bound and gap next to it — it is
//    never dressed up as optimal.
//  * Exact solving is capped (items and search nodes); past the
//    cap pack() falls back to the heuristic and says so in
//    `method`, packExact() throws instead of guessing.
//  * Oversize/duplicate/unaligned inputs and a maxBins the
//    solver cannot meet throw with the reason; a heuristic
//    failure to meet maxBins is reported as exactly that, not
//    as proof of infeasibility. Nothing is silently dropped,
//    split, or overlapped: verify() re-checks any placement.
//  * JSON restore cannot re-prove optimality, so fromJson()
//    downgrades `optimal` to (binsUsed == lowerBound).
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core16 {

struct PackItem {
    std::string id;
    int footprint = 1;   // channels, 1..capacity
    int alignment = 1;   // power of two, 1..512; offset % alignment == 0
};

struct Placement {
    std::string id;
    int bin = 0;     // universe index, 0-based
    int offset = 0;  // channel offset inside the universe, 0-based
};

struct PackOptions {
    int capacity = 512;  // channels per universe, 16..4096
    int maxBins = 1024;  // hard cap, 1..1024
    // Half-open [begin,end) channel ranges kept free in EVERY
    // universe. Must be sorted, non-overlapping, inside capacity.
    std::vector<std::pair<int, int>> reserved;
};

struct PackResult {
    std::vector<Placement> placements;  // input order
    int capacity = 512;
    std::vector<std::pair<int, int>> reserved;
    int binsUsed = 0;
    int lowerBoundBins = 0;  // proven floor, see packer docs
    bool optimal = false;    // proven only, see header
    std::string method;      // "exact" / "best-fit-decreasing" / ...
    std::int64_t wasteChannels = 0;  // free usable channels in used bins
    [[nodiscard]] int gap() const { return binsUsed - lowerBoundBins; }
};

class UniversePacker {
public:
    static constexpr std::size_t kMaxItems = 100000;
    static constexpr std::size_t kMaxIdBytes = 256;
    static constexpr std::size_t kExactMaxItems = 22;
    static constexpr std::uint64_t kExactNodeBudget = 2000000;

    // Exact when items <= kExactMaxItems and the node budget
    // holds, else best-fit-decreasing heuristic. Throws on any
    // invalid input or unmet maxBins (see header for wording).
    static PackResult pack(const std::vector<PackItem>& items,
                           const PackOptions& options = {});
    // Heuristic only; optimal only if it meets the lower bound.
    static PackResult packHeuristic(const std::vector<PackItem>& items,
                                    const PackOptions& options = {});
    // Exact only; throws past the item/node caps.
    static PackResult packExact(const std::vector<PackItem>& items,
                                const PackOptions& options = {});

    // Proven lower bound on bins: max of usable-capacity bound
    // and the count of items too big to share a universe with
    // another such item. Validates inputs like pack() does.
    static int lowerBound(const std::vector<PackItem>& items,
                          const PackOptions& options = {});

    // Independent re-check of a placement against items+options:
    // returns nullopt when valid, else a human-readable reason.
    // Checks every item placed exactly once, alignment, bounds,
    // reserved ranges and pairwise overlap inside each bin.
    static std::optional<std::string> verify(
        const std::vector<PackItem>& items, const PackOptions& options,
        const std::vector<Placement>& placements);

    static std::string explain(const PackResult& result);

    // lumen-core16-pack/1. Strict keys/types; placements are
    // re-verified against the stored items/options and binsUsed /
    // waste / lowerBound recomputed — tampered figures throw.
    // `optimal` is downgraded as described in the header.
    static core::json::Value toJson(const std::vector<PackItem>& items,
                                    const PackResult& result);
    static std::pair<std::vector<PackItem>, PackResult> fromJson(
        const core::json::Value& v);
};

}  // namespace lumen::core16

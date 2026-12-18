#pragma once
// LUMEN core3 DMX merge engine: the per-frame hot path, built for scale
// (dozens of universes x many layers at 40+ fps) on top of the semantics of
// lumen/core's DmxEngine. Pure C++20, no Qt, in-memory only: this merges
// virtual frames, it never transmits anything (demo mode, see SAFETY.md).
//
// Merge semantics are IDENTICAL to core::DmxEngine (tests cross-check the
// two engines on randomized workloads): enabled layers apply in
// (priority, write-sequence) order; an HTP cell raises the result when its
// value is >= it, an LTP cell overwrites it. Grand master / blackout are
// applied after merging, with round-to-nearest.
//
// How it stays fast:
//  * Flat structure-of-arrays buffers laid out [universe][layer][512], so a
//    full-universe merge streams each layer's 512 cells sequentially
//    (prefetch/vectorizer friendly) instead of striding across layers.
//  * Dirty tracking: a 512-bit dirty mask per universe. A frame where 3
//    channels changed merges 3 channels, not 512 x universes. Universes
//    with no dirty channels are skipped entirely and their cached frame is
//    reused as-is (the common case: most universes are static per frame).
//  * Adaptive strategy: few dirty channels -> per-channel incremental
//    merge; many -> streaming full merge (threshold configurable). Both
//    paths produce bit-identical results (tested).
//  * Redundant-write suppression: writing the value/mode a cell already
//    holds marks nothing dirty (effects/playback rewriting static values
//    every frame cost almost nothing). Note the write sequence is NOT
//    refreshed by a redundant write: it is not a new LTP claim.
//  * Grand master / blackout are a cached 256-entry LUT; changing the
//    master re-applies the LUT to the cached requested frame without
//    re-merging any layer.
//  * No allocation in steady state: merge(), writes and frame access reuse
//    buffers sized on structural change (add/remove universe/layer) only.
//  * Changed-channel lists per universe from the last merge, so downstream
//    (network/virtual output) can send only what actually changed.
//  * Counters for everything (channels merged/changed, skipped universes,
//    redundant writes...) plus a deterministic benchmark harness, so perf
//    claims are measured, not asserted.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "lumen/core2/attribute_registry.hpp" // MergeMode

namespace lumen::core3 {

inline constexpr int kChannelsPerUniverse = 512;
using MergeMode = core2::MergeMode;

struct LayerInfo {
    int id = -1; // stable across add/remove of other layers
    std::string name;
    int priority = 0;
    bool enabled = true;
    std::size_t touchedCells = 0; // across all universes
};

struct MergeStats {
    std::uint64_t writes = 0;           // cell writes accepted (incl. bulk cells)
    std::uint64_t redundantWrites = 0;  // writes that changed nothing, not dirtied
    std::uint64_t releases = 0;         // cells released
    std::uint64_t frames = 0;           // merge() calls
    std::uint64_t fullUniverseMerges = 0;
    std::uint64_t incrementalUniverseMerges = 0;
    std::uint64_t masterOnlyUniverses = 0; // LUT re-applied, no layer merge
    std::uint64_t skippedUniverses = 0;    // clean universe, cached frame reused
    std::uint64_t channelsMerged = 0;      // channels actually recomputed
    std::uint64_t channelsChanged = 0;     // effective value changed vs last frame
    std::size_t universeCount = 0;
    std::size_t layerCount = 0;
    std::size_t memoryBytes = 0; // buffers owned by the engine
};

struct FrameResult {
    std::uint64_t frame = 0;
    int universesMerged = 0;      // full + incremental
    int universesSkipped = 0;
    int universesChanged = 0;     // effective frame differs from previous
    std::uint64_t channelsMerged = 0;
    std::uint64_t channelsChanged = 0;
    bool anyChanged = false;
};

class FastMergeEngine {
public:
    FastMergeEngine() = default;

    // ---- structure (allocates; not per-frame) -----------------------------
    bool addUniverse(int universe);    // id >= 1, unique; keeps existing data
    bool removeUniverse(int universe);
    [[nodiscard]] bool hasUniverse(int universe) const;
    [[nodiscard]] std::vector<int> universeIds() const { return universes_; }

    // Returns the stable layer id, or -1 (empty/duplicate name).
    int addLayer(const std::string& name, int priority = 0);
    bool removeLayer(int layerId);
    [[nodiscard]] int layerId(const std::string& name) const; // -1 if unknown
    [[nodiscard]] std::vector<LayerInfo> layers() const;
    bool setLayerPriority(int layerId, int priority);
    bool setLayerEnabled(int layerId, bool enabled);

    // Dirty channels above this count use the streaming full merge.
    // 0 = always full, 512 = always incremental. Default 128.
    void setFullMergeThreshold(int dirtyChannels);
    [[nodiscard]] int fullMergeThreshold() const { return fullThreshold_; }

    // ---- writes (hot path, no allocation) ---------------------------------
    // Channel is 1..512. Unknown layer/universe or bad channel -> false.
    bool set(int layerId, int universe, int channel, std::uint8_t value,
             MergeMode mode = MergeMode::Htp);
    // Bulk: values.size() cells starting at startChannel; must fit inside
    // the universe (no wrap, no partial write on error).
    bool setRange(int layerId, int universe, int startChannel,
                  std::span<const std::uint8_t> values, MergeMode mode = MergeMode::Htp);
    bool fillRange(int layerId, int universe, int startChannel, int count,
                   std::uint8_t value, MergeMode mode = MergeMode::Htp);
    bool setUniverse(int layerId, int universe,
                     std::span<const std::uint8_t, kChannelsPerUniverse> values,
                     MergeMode mode = MergeMode::Htp);
    // Multi-byte attribute, big-endian coarse-first (8/16/24/32 bit).
    // Fails with no partial write if it would cross the 512 boundary.
    bool setAttribute(int layerId, int universe, int startChannel, int bits,
                      std::uint32_t value, MergeMode mode = MergeMode::Ltp);
    bool setAttributeNormalized(int layerId, int universe, int startChannel, int bits,
                                double v01, MergeMode mode = MergeMode::Ltp);

    bool release(int layerId, int universe, int channel);
    bool releaseRange(int layerId, int universe, int startChannel, int count);
    void clearLayer(int layerId);          // all universes
    void clearLayerUniverse(int layerId, int universe);
    void clearAllLayers();

    // ---- master section ----------------------------------------------------
    void setGrandMaster(double v01); // clamped 0..1, NaN -> 0; no-op if unchanged
    [[nodiscard]] double grandMaster() const { return grandMaster_; }
    void setBlackout(bool on);
    [[nodiscard]] bool blackout() const { return blackout_; }

    // ---- merge + frame access ----------------------------------------------
    // Recompute only what is dirty; clean universes keep their cached frame.
    FrameResult merge();
    // Force every universe through the streaming merge next merge()
    // (e.g. after bulk external state change); results are identical.
    void invalidateAll();

    // Cached frames from the last merge() (all-zero before the first).
    // Empty span for an unknown universe. Views are invalidated by
    // structural change (add/remove universe/layer), not by writes/merge.
    [[nodiscard]] std::span<const std::uint8_t>
    requestedFrame(int universe) const;
    [[nodiscard]] std::span<const std::uint8_t>
    effectiveFrame(int universe) const;
    [[nodiscard]] std::uint8_t requestedValue(int universe, int channel) const;
    [[nodiscard]] std::uint8_t effectiveValue(int universe, int channel) const;
    // Layer id that determined the requested value at the last merge,
    // -1 when no enabled layer touches the channel / unknown universe.
    [[nodiscard]] int sourceLayer(int universe, int channel) const;
    // 1-based channels whose effective value changed in the last merge().
    [[nodiscard]] std::span<const std::uint16_t> changedChannels(int universe) const;
    [[nodiscard]] bool universeChanged(int universe) const;
    [[nodiscard]] int dirtyChannelCount(int universe) const; // pending, pre-merge

    [[nodiscard]] MergeStats stats() const;
    void resetStats();

private:
    struct LayerMeta {
        int id = -1;
        std::string name;
        int priority = 0;
        bool enabled = true;
    };

    [[nodiscard]] int universeIndex(int universe) const;
    [[nodiscard]] int layerSlot(int layerId) const;
    [[nodiscard]] std::size_t cellIndex(int ui, int slot, int ch) const {
        return (static_cast<std::size_t>(ui) * layers_.size() +
                static_cast<std::size_t>(slot)) *
                   kChannelsPerUniverse +
               static_cast<std::size_t>(ch);
    }
    void rebuildBuffers(const std::vector<int>& oldUniverses,
                        const std::vector<LayerMeta>& oldLayers);
    void rebuildLayerOrder();
    void rebuildMasterLut();
    void markDirty(int ui, int ch);
    void markUniverseDirty(int ui); // all 512
    void markLayerDirty(int slot);  // channels this layer touches
    bool writeCell(int ui, int slot, int ch, std::uint8_t value, MergeMode mode);
    // Merge one channel of one universe; returns requested value and
    // writes the winning layer slot (or -1) to sourceSlot.
    [[nodiscard]] std::uint8_t mergeChannel(int ui, int ch, int& sourceSlot) const;
    void mergeUniverseFull(int ui, FrameResult& result);
    void mergeUniverseIncremental(int ui, FrameResult& result);
    void applyMasterUniverse(int ui, FrameResult& result, bool countChanged,
                             bool countAsMasterOnly = true);

    std::vector<int> universes_;   // sorted ascending
    std::vector<LayerMeta> layers_; // slot order = insertion order
    std::vector<int> layerOrder_;  // enabled slots, priority ascending (stable)
    int nextLayerId_ = 1;
    int fullThreshold_ = 128;

    // SoA cell buffers, index cellIndex(ui, slot, ch).
    std::vector<std::uint8_t> values_;
    std::vector<std::uint8_t> flags_; // bit0 touched, bit1 LTP
    std::vector<std::uint64_t> seqs_; // global write sequence (LTP order)
    std::uint64_t seq_ = 0;

    // Cached output per universe.
    std::vector<std::array<std::uint8_t, kChannelsPerUniverse>> requested_;
    std::vector<std::array<std::uint8_t, kChannelsPerUniverse>> effective_;
    std::vector<std::array<int, kChannelsPerUniverse>> sourceSlot_;
    std::vector<std::vector<std::uint16_t>> changed_; // last merge, per universe
    std::vector<std::array<std::uint64_t, kChannelsPerUniverse / 64>> dirtyMask_;
    std::vector<int> dirtyCount_;
    std::vector<char> universeChanged_;
    bool masterDirty_ = false;
    bool everMerged_ = false;

    double grandMaster_ = 1.0;
    bool blackout_ = false;
    std::array<std::uint8_t, 256> masterLut_{};

    // Streaming-merge scratch (512 entries, reused, never reallocated).
    mutable std::array<std::uint8_t, kChannelsPerUniverse> scratchLtpValue_{};
    mutable std::array<int, kChannelsPerUniverse> scratchLtpPriority_{};
    mutable std::array<std::uint64_t, kChannelsPerUniverse> scratchLtpSeq_{};
    mutable std::array<int, kChannelsPerUniverse> scratchLtpSource_{};
    mutable std::array<char, kChannelsPerUniverse> scratchHasLtp_{};
    mutable std::array<std::uint8_t, kChannelsPerUniverse> scratchHtpValue_{};
    mutable std::array<int, kChannelsPerUniverse> scratchHtpPriority_{};
    mutable std::array<std::uint64_t, kChannelsPerUniverse> scratchHtpSeq_{};
    mutable std::array<int, kChannelsPerUniverse> scratchHtpSource_{};
    mutable std::array<char, kChannelsPerUniverse> scratchHasHtp_{};

    MergeStats stats_{};
};

// ---- deterministic benchmark ----------------------------------------------
// Same pseudo-random workload run twice: adaptive (incremental) vs forced
// full merge every frame. Checksums must match; timings are reported, not
// asserted, so CI on a loaded machine cannot flake. The honest perf claim
// is channelsMerged: incremental merges only what changed.
struct MergeBenchmarkConfig {
    int universes = 64;
    int layers = 16;
    int frames = 200;
    int writesPerFrame = 256; // scattered cell writes before each merge
    std::uint64_t seed = 0x1CEB00DAull;
};
struct MergeBenchmarkResult {
    double incrementalNsPerFrame = 0.0;
    double fullNsPerFrame = 0.0;
    double speedup = 0.0; // full / incremental (>1 = incremental faster)
    std::uint64_t incrementalChannelsMerged = 0;
    std::uint64_t fullChannelsMerged = 0;
    std::uint64_t checksum = 0; // identical for both runs when correct
    bool checksumsMatch = false;
    std::size_t memoryBytes = 0;
};
MergeBenchmarkResult runMergeBenchmark(const MergeBenchmarkConfig& config = {});

} // namespace lumen::core3

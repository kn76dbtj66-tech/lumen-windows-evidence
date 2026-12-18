#include "lumen/core3/merge_engine.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>

namespace lumen::core3 {
namespace {
constexpr std::uint8_t kTouched = 0x1;
constexpr std::uint8_t kLtp = 0x2;
} // namespace

// ---------------------------------------------------------------- structure
int FastMergeEngine::universeIndex(int universe) const {
    const auto it = std::lower_bound(universes_.begin(), universes_.end(), universe);
    if (it == universes_.end() || *it != universe) return -1;
    return static_cast<int>(it - universes_.begin());
}
int FastMergeEngine::layerSlot(int layerId) const {
    for (std::size_t i = 0; i < layers_.size(); ++i)
        if (layers_[i].id == layerId) return static_cast<int>(i);
    return -1;
}
bool FastMergeEngine::hasUniverse(int universe) const { return universeIndex(universe) >= 0; }

// Reallocate SoA buffers for the current universes_/layers_, preserving the
// cells of universes/layers that existed before (matched by id). Structural
// change only; steady-state writes/merges never come here.
void FastMergeEngine::rebuildBuffers(const std::vector<int>& oldUniverses,
                                     const std::vector<LayerMeta>& oldLayers) {
    const std::size_t cells =
        universes_.size() * layers_.size() * kChannelsPerUniverse;
    std::vector<std::uint8_t> values(cells, 0), flags(cells, 0);
    std::vector<std::uint64_t> seqs(cells, 0);
    const auto oldIndex = [](const std::vector<int>& v, int id) {
        const auto it = std::lower_bound(v.begin(), v.end(), id);
        return (it != v.end() && *it == id) ? static_cast<int>(it - v.begin()) : -1;
    };
    for (std::size_t ui = 0; ui < universes_.size(); ++ui) {
        const int oui = oldIndex(oldUniverses, universes_[ui]);
        if (oui < 0) continue;
        for (std::size_t slot = 0; slot < layers_.size(); ++slot) {
            int oslot = -1;
            for (std::size_t i = 0; i < oldLayers.size(); ++i)
                if (oldLayers[i].id == layers_[slot].id) oslot = static_cast<int>(i);
            if (oslot < 0) continue;
            const std::size_t src = (static_cast<std::size_t>(oui) * oldLayers.size() +
                                     static_cast<std::size_t>(oslot)) *
                                    kChannelsPerUniverse;
            const std::size_t dst = cellIndex(static_cast<int>(ui), static_cast<int>(slot), 0);
            std::memcpy(&values[dst], &values_[src], kChannelsPerUniverse);
            std::memcpy(&flags[dst], &flags_[src], kChannelsPerUniverse);
            std::memcpy(&seqs[dst], &seqs_[src],
                        kChannelsPerUniverse * sizeof(std::uint64_t));
        }
    }
    values_ = std::move(values);
    flags_ = std::move(flags);
    seqs_ = std::move(seqs);

    // Cached frames follow universes by id as well.
    auto remapFrames = [&](auto& frames) {
        std::decay_t<decltype(frames)> next(universes_.size());
        for (std::size_t ui = 0; ui < universes_.size(); ++ui) {
            const int oui = oldIndex(oldUniverses, universes_[ui]);
            if (oui >= 0 && static_cast<std::size_t>(oui) < frames.size())
                next[ui] = frames[static_cast<std::size_t>(oui)];
            else
                next[ui].fill(0);
        }
        frames = std::move(next);
    };
    remapFrames(requested_);
    remapFrames(effective_);
    {
        std::vector<std::array<int, kChannelsPerUniverse>> next(universes_.size());
        for (auto& a : next) a.fill(-1);
        sourceSlot_ = std::move(next); // sources recomputed on next merge
    }
    changed_.assign(universes_.size(), {});
    dirtyMask_.assign(universes_.size(), {});
    dirtyCount_.assign(universes_.size(), 0);
    universeChanged_.assign(universes_.size(), 0);
    // Everything is potentially stale after a structural change.
    for (std::size_t ui = 0; ui < universes_.size(); ++ui)
        markUniverseDirty(static_cast<int>(ui));
    rebuildLayerOrder();
}

bool FastMergeEngine::addUniverse(int universe) {
    if (universe < 1 || hasUniverse(universe)) return false;
    const auto oldUniverses = universes_;
    const auto oldLayers = layers_;
    universes_.insert(std::lower_bound(universes_.begin(), universes_.end(), universe),
                      universe);
    rebuildBuffers(oldUniverses, oldLayers);
    return true;
}
bool FastMergeEngine::removeUniverse(int universe) {
    const int ui = universeIndex(universe);
    if (ui < 0) return false;
    const auto oldUniverses = universes_;
    const auto oldLayers = layers_;
    universes_.erase(universes_.begin() + ui);
    rebuildBuffers(oldUniverses, oldLayers);
    return true;
}
int FastMergeEngine::addLayer(const std::string& name, int priority) {
    if (name.empty() || layerId(name) >= 0) return -1;
    const auto oldUniverses = universes_;
    const auto oldLayers = layers_;
    const int id = nextLayerId_++;
    layers_.push_back(LayerMeta{id, name, priority, true});
    rebuildBuffers(oldUniverses, oldLayers);
    return id;
}
bool FastMergeEngine::removeLayer(int layerId) {
    const int slot = layerSlot(layerId);
    if (slot < 0) return false;
    const auto oldUniverses = universes_;
    const auto oldLayers = layers_;
    layers_.erase(layers_.begin() + slot);
    rebuildBuffers(oldUniverses, oldLayers);
    return true;
}
int FastMergeEngine::layerId(const std::string& name) const {
    for (const auto& l : layers_)
        if (l.name == name) return l.id;
    return -1;
}
std::vector<LayerInfo> FastMergeEngine::layers() const {
    std::vector<LayerInfo> out;
    out.reserve(layers_.size());
    for (std::size_t slot = 0; slot < layers_.size(); ++slot) {
        LayerInfo info;
        info.id = layers_[slot].id;
        info.name = layers_[slot].name;
        info.priority = layers_[slot].priority;
        info.enabled = layers_[slot].enabled;
        for (std::size_t ui = 0; ui < universes_.size(); ++ui) {
            const std::size_t base =
                cellIndex(static_cast<int>(ui), static_cast<int>(slot), 0);
            for (int ch = 0; ch < kChannelsPerUniverse; ++ch)
                if (flags_[base + static_cast<std::size_t>(ch)] & kTouched)
                    ++info.touchedCells;
        }
        out.push_back(std::move(info));
    }
    return out;
}
void FastMergeEngine::rebuildLayerOrder() {
    layerOrder_.clear();
    for (std::size_t i = 0; i < layers_.size(); ++i)
        if (layers_[i].enabled) layerOrder_.push_back(static_cast<int>(i));
    std::stable_sort(layerOrder_.begin(), layerOrder_.end(), [&](int a, int b) {
        return layers_[static_cast<std::size_t>(a)].priority <
               layers_[static_cast<std::size_t>(b)].priority;
    });
}
bool FastMergeEngine::setLayerPriority(int layerId, int priority) {
    const int slot = layerSlot(layerId);
    if (slot < 0) return false;
    if (layers_[static_cast<std::size_t>(slot)].priority == priority) return true;
    layers_[static_cast<std::size_t>(slot)].priority = priority;
    rebuildLayerOrder();
    markLayerDirty(slot);
    return true;
}
bool FastMergeEngine::setLayerEnabled(int layerId, bool enabled) {
    const int slot = layerSlot(layerId);
    if (slot < 0) return false;
    if (layers_[static_cast<std::size_t>(slot)].enabled == enabled) return true;
    layers_[static_cast<std::size_t>(slot)].enabled = enabled;
    rebuildLayerOrder();
    markLayerDirty(slot);
    return true;
}
void FastMergeEngine::setFullMergeThreshold(int dirtyChannels) {
    fullThreshold_ = std::clamp(dirtyChannels, 0, kChannelsPerUniverse);
}

// ------------------------------------------------------------------- dirty
void FastMergeEngine::markDirty(int ui, int ch) {
    auto& word = dirtyMask_[static_cast<std::size_t>(ui)][static_cast<std::size_t>(ch) / 64];
    const std::uint64_t bit = 1ull << (ch % 64);
    if (!(word & bit)) {
        word |= bit;
        ++dirtyCount_[static_cast<std::size_t>(ui)];
    }
}
void FastMergeEngine::markUniverseDirty(int ui) {
    dirtyMask_[static_cast<std::size_t>(ui)].fill(~0ull);
    dirtyCount_[static_cast<std::size_t>(ui)] = kChannelsPerUniverse;
}
void FastMergeEngine::markLayerDirty(int slot) {
    for (std::size_t ui = 0; ui < universes_.size(); ++ui) {
        const std::size_t base = cellIndex(static_cast<int>(ui), slot, 0);
        for (int ch = 0; ch < kChannelsPerUniverse; ++ch)
            if (flags_[base + static_cast<std::size_t>(ch)] & kTouched)
                markDirty(static_cast<int>(ui), ch);
    }
}
void FastMergeEngine::invalidateAll() {
    for (std::size_t ui = 0; ui < universes_.size(); ++ui)
        markUniverseDirty(static_cast<int>(ui));
}

// ------------------------------------------------------------------ writes
bool FastMergeEngine::writeCell(int ui, int slot, int ch, std::uint8_t value,
                                MergeMode mode) {
    const std::size_t cell = cellIndex(ui, slot, ch);
    const std::uint8_t flags =
        static_cast<std::uint8_t>(kTouched | (mode == MergeMode::Ltp ? kLtp : 0));
    ++stats_.writes;
    if (flags_[cell] == flags && values_[cell] == value) {
        ++stats_.redundantWrites; // no new LTP claim, nothing to re-merge
        return true;
    }
    values_[cell] = value;
    flags_[cell] = flags;
    seqs_[cell] = ++seq_;
    markDirty(ui, ch);
    return true;
}
bool FastMergeEngine::set(int layerId, int universe, int channel, std::uint8_t value,
                          MergeMode mode) {
    const int slot = layerSlot(layerId);
    const int ui = universeIndex(universe);
    if (slot < 0 || ui < 0 || channel < 1 || channel > kChannelsPerUniverse) return false;
    return writeCell(ui, slot, channel - 1, value, mode);
}
bool FastMergeEngine::setRange(int layerId, int universe, int startChannel,
                               std::span<const std::uint8_t> values, MergeMode mode) {
    const int slot = layerSlot(layerId);
    const int ui = universeIndex(universe);
    if (slot < 0 || ui < 0 || startChannel < 1 ||
        startChannel - 1 + static_cast<int>(values.size()) > kChannelsPerUniverse)
        return false;
    for (std::size_t i = 0; i < values.size(); ++i)
        writeCell(ui, slot, startChannel - 1 + static_cast<int>(i), values[i], mode);
    return true;
}
bool FastMergeEngine::fillRange(int layerId, int universe, int startChannel, int count,
                                std::uint8_t value, MergeMode mode) {
    const int slot = layerSlot(layerId);
    const int ui = universeIndex(universe);
    if (slot < 0 || ui < 0 || startChannel < 1 || count < 0 ||
        startChannel - 1 + count > kChannelsPerUniverse)
        return false;
    for (int i = 0; i < count; ++i)
        writeCell(ui, slot, startChannel - 1 + i, value, mode);
    return true;
}
bool FastMergeEngine::setUniverse(
    int layerId, int universe,
    std::span<const std::uint8_t, kChannelsPerUniverse> values, MergeMode mode) {
    return setRange(layerId, universe, 1,
                    std::span<const std::uint8_t>(values.data(), values.size()), mode);
}
bool FastMergeEngine::setAttribute(int layerId, int universe, int startChannel, int bits,
                                   std::uint32_t value, MergeMode mode) {
    if (bits != 8 && bits != 16 && bits != 24 && bits != 32) return false;
    const int width = bits / 8;
    const int slot = layerSlot(layerId);
    const int ui = universeIndex(universe);
    if (slot < 0 || ui < 0 || startChannel < 1 ||
        startChannel + width - 1 > kChannelsPerUniverse)
        return false;
    const std::uint32_t max = bits == 32 ? 0xFFFFFFFFu : ((1u << bits) - 1u);
    value = std::min(value, max);
    for (int i = 0, shift = bits - 8; i < width; ++i, shift -= 8)
        writeCell(ui, slot, startChannel - 1 + i,
                  static_cast<std::uint8_t>((value >> shift) & 0xFFu), mode);
    return true;
}
bool FastMergeEngine::setAttributeNormalized(int layerId, int universe, int startChannel,
                                             int bits, double v01, MergeMode mode) {
    if (bits != 8 && bits != 16 && bits != 24 && bits != 32) return false;
    const double c = std::isnan(v01) ? 0.0 : std::clamp(v01, 0.0, 1.0);
    const std::uint32_t max = bits == 32 ? 0xFFFFFFFFu : ((1u << bits) - 1u);
    return setAttribute(layerId, universe, startChannel, bits,
                        static_cast<std::uint32_t>(std::llround(c * max)), mode);
}
bool FastMergeEngine::release(int layerId, int universe, int channel) {
    return releaseRange(layerId, universe, channel, 1);
}
bool FastMergeEngine::releaseRange(int layerId, int universe, int startChannel, int count) {
    const int slot = layerSlot(layerId);
    const int ui = universeIndex(universe);
    if (slot < 0 || ui < 0 || startChannel < 1 || count < 0 ||
        startChannel - 1 + count > kChannelsPerUniverse)
        return false;
    for (int i = 0; i < count; ++i) {
        const int ch = startChannel - 1 + i;
        const std::size_t cell = cellIndex(ui, slot, ch);
        if (flags_[cell] & kTouched) {
            flags_[cell] = 0;
            values_[cell] = 0;
            seqs_[cell] = 0;
            ++stats_.releases;
            markDirty(ui, ch);
        }
    }
    return true;
}
void FastMergeEngine::clearLayerUniverse(int layerId, int universe) {
    const int slot = layerSlot(layerId);
    const int ui = universeIndex(universe);
    if (slot < 0 || ui < 0) return;
    const std::size_t base = cellIndex(ui, slot, 0);
    for (int ch = 0; ch < kChannelsPerUniverse; ++ch) {
        if (flags_[base + static_cast<std::size_t>(ch)] & kTouched) {
            ++stats_.releases;
            markDirty(ui, ch);
        }
    }
    std::memset(&flags_[base], 0, kChannelsPerUniverse);
    std::memset(&values_[base], 0, kChannelsPerUniverse);
    std::memset(&seqs_[base], 0, kChannelsPerUniverse * sizeof(std::uint64_t));
}
void FastMergeEngine::clearLayer(int layerId) {
    for (const int u : universes_) clearLayerUniverse(layerId, u);
}
void FastMergeEngine::clearAllLayers() {
    for (const auto& l : layers_) clearLayer(l.id);
}

// ------------------------------------------------------------------ master
void FastMergeEngine::rebuildMasterLut() {
    for (int v = 0; v < 256; ++v)
        masterLut_[static_cast<std::size_t>(v)] =
            blackout_ ? std::uint8_t{0}
                      : static_cast<std::uint8_t>(std::llround(v * grandMaster_));
}
void FastMergeEngine::setGrandMaster(double v01) {
    const double c = std::isnan(v01) ? 0.0 : std::clamp(v01, 0.0, 1.0);
    if (c == grandMaster_) return;
    grandMaster_ = c;
    rebuildMasterLut();
    masterDirty_ = true;
}
void FastMergeEngine::setBlackout(bool on) {
    if (on == blackout_) return;
    blackout_ = on;
    rebuildMasterLut();
    masterDirty_ = true;
}

// ------------------------------------------------------------------- merge
// Two-pass form of the sequential semantics (see header): the last LTP cell
// in (priority, seq) order overwrites everything before it; only HTP cells
// at/after it can then raise the result, largest value winning, ties to the
// last in merge order. Identical to core::DmxEngine::mergeChannel.
std::uint8_t FastMergeEngine::mergeChannel(int ui, int ch, int& sourceSlot) const {
    bool hasLtp = false;
    std::uint8_t ltpValue = 0;
    int ltpPriority = 0, ltpSource = -1;
    std::uint64_t ltpSeq = 0;
    for (const int slot : layerOrder_) {
        const std::size_t cell = cellIndex(ui, slot, ch);
        if (flags_[cell] != (kTouched | kLtp)) continue;
        const int priority = layers_[static_cast<std::size_t>(slot)].priority;
        if (!hasLtp || priority > ltpPriority ||
            (priority == ltpPriority && seqs_[cell] > ltpSeq)) {
            hasLtp = true;
            ltpValue = values_[cell];
            ltpPriority = priority;
            ltpSeq = seqs_[cell];
            ltpSource = slot;
        }
    }
    bool hasHtp = false;
    std::uint8_t htpValue = 0;
    int htpPriority = 0, htpSource = -1;
    std::uint64_t htpSeq = 0;
    for (const int slot : layerOrder_) {
        const std::size_t cell = cellIndex(ui, slot, ch);
        if (flags_[cell] != kTouched) continue;
        const int priority = layers_[static_cast<std::size_t>(slot)].priority;
        if (hasLtp && (priority < ltpPriority ||
                       (priority == ltpPriority && seqs_[cell] < ltpSeq)))
            continue;
        const std::uint8_t v = values_[cell];
        if (!hasHtp || v > htpValue ||
            (v == htpValue && (priority > htpPriority ||
                                (priority == htpPriority && seqs_[cell] > htpSeq)))) {
            hasHtp = true;
            htpValue = v;
            htpPriority = priority;
            htpSeq = seqs_[cell];
            htpSource = slot;
        }
    }
    if (hasHtp && (!hasLtp || htpValue >= ltpValue)) {
        sourceSlot = htpSource;
        return htpValue;
    }
    if (hasLtp) {
        sourceSlot = ltpSource;
        return ltpValue;
    }
    sourceSlot = -1;
    return 0;
}

void FastMergeEngine::mergeUniverseIncremental(int ui, FrameResult& result) {
    const auto mask = dirtyMask_[static_cast<std::size_t>(ui)];
    auto& requested = requested_[static_cast<std::size_t>(ui)];
    auto& effective = effective_[static_cast<std::size_t>(ui)];
    auto& sources = sourceSlot_[static_cast<std::size_t>(ui)];
    auto& changed = changed_[static_cast<std::size_t>(ui)];
    for (int word = 0; word < kChannelsPerUniverse / 64; ++word) {
        std::uint64_t bits = mask[static_cast<std::size_t>(word)];
        while (bits) {
            const int bit = std::countr_zero(bits);
            bits &= bits - 1;
            const int ch = word * 64 + bit;
            int source = -1;
            const std::uint8_t req = mergeChannel(ui, ch, source);
            requested[static_cast<std::size_t>(ch)] = req;
            sources[static_cast<std::size_t>(ch)] = source;
            const std::uint8_t eff = masterLut_[req];
            if (eff != effective[static_cast<std::size_t>(ch)]) {
                effective[static_cast<std::size_t>(ch)] = eff;
                changed.push_back(static_cast<std::uint16_t>(ch + 1));
                ++result.channelsChanged;
            }
            ++result.channelsMerged;
        }
    }
    ++stats_.incrementalUniverseMerges;
}

// Streaming full merge: layer-outer, channel-inner over contiguous 512-cell
// slices. Scratch state per channel lives in fixed arrays (L1-resident).
void FastMergeEngine::mergeUniverseFull(int ui, FrameResult& result) {
    scratchHasLtp_.fill(0);
    scratchHasHtp_.fill(0);
    for (const int slot : layerOrder_) { // LTP pass, priority ascending
        const int priority = layers_[static_cast<std::size_t>(slot)].priority;
        const std::size_t base = cellIndex(ui, slot, 0);
        for (int ch = 0; ch < kChannelsPerUniverse; ++ch) {
            const std::size_t cell = base + static_cast<std::size_t>(ch);
            if (flags_[cell] != (kTouched | kLtp)) continue;
            const std::size_t i = static_cast<std::size_t>(ch);
            if (!scratchHasLtp_[i] || priority > scratchLtpPriority_[i] ||
                (priority == scratchLtpPriority_[i] && seqs_[cell] > scratchLtpSeq_[i])) {
                scratchHasLtp_[i] = 1;
                scratchLtpValue_[i] = values_[cell];
                scratchLtpPriority_[i] = priority;
                scratchLtpSeq_[i] = seqs_[cell];
                scratchLtpSource_[i] = slot;
            }
        }
    }
    for (const int slot : layerOrder_) { // HTP pass
        const int priority = layers_[static_cast<std::size_t>(slot)].priority;
        const std::size_t base = cellIndex(ui, slot, 0);
        for (int ch = 0; ch < kChannelsPerUniverse; ++ch) {
            const std::size_t cell = base + static_cast<std::size_t>(ch);
            if (flags_[cell] != kTouched) continue;
            const std::size_t i = static_cast<std::size_t>(ch);
            if (scratchHasLtp_[i] &&
                (priority < scratchLtpPriority_[i] ||
                 (priority == scratchLtpPriority_[i] && seqs_[cell] < scratchLtpSeq_[i])))
                continue;
            const std::uint8_t v = values_[cell];
            if (!scratchHasHtp_[i] || v > scratchHtpValue_[i] ||
                (v == scratchHtpValue_[i] &&
                 (priority > scratchHtpPriority_[i] ||
                  (priority == scratchHtpPriority_[i] && seqs_[cell] > scratchHtpSeq_[i])))) {
                scratchHasHtp_[i] = 1;
                scratchHtpValue_[i] = v;
                scratchHtpPriority_[i] = priority;
                scratchHtpSeq_[i] = seqs_[cell];
                scratchHtpSource_[i] = slot;
            }
        }
    }
    auto& requested = requested_[static_cast<std::size_t>(ui)];
    auto& effective = effective_[static_cast<std::size_t>(ui)];
    auto& sources = sourceSlot_[static_cast<std::size_t>(ui)];
    auto& changed = changed_[static_cast<std::size_t>(ui)];
    for (int ch = 0; ch < kChannelsPerUniverse; ++ch) {
        const std::size_t i = static_cast<std::size_t>(ch);
        std::uint8_t req = 0;
        int source = -1;
        if (scratchHasHtp_[i] && (!scratchHasLtp_[i] || scratchHtpValue_[i] >= scratchLtpValue_[i])) {
            req = scratchHtpValue_[i];
            source = scratchHtpSource_[i];
        } else if (scratchHasLtp_[i]) {
            req = scratchLtpValue_[i];
            source = scratchLtpSource_[i];
        }
        requested[i] = req;
        sources[i] = source;
        const std::uint8_t eff = masterLut_[req];
        if (eff != effective[i]) {
            effective[i] = eff;
            changed.push_back(static_cast<std::uint16_t>(ch + 1));
            ++result.channelsChanged;
        }
    }
    result.channelsMerged += kChannelsPerUniverse;
    ++stats_.fullUniverseMerges;
}

void FastMergeEngine::applyMasterUniverse(int ui, FrameResult& result, bool countChanged,
                                          bool countAsMasterOnly) {
    const auto& requested = requested_[static_cast<std::size_t>(ui)];
    auto& effective = effective_[static_cast<std::size_t>(ui)];
    auto& changed = changed_[static_cast<std::size_t>(ui)];
    for (int ch = 0; ch < kChannelsPerUniverse; ++ch) {
        const std::size_t i = static_cast<std::size_t>(ch);
        const std::uint8_t eff = masterLut_[requested[i]];
        if (eff != effective[i]) {
            effective[i] = eff;
            if (countChanged) {
                changed.push_back(static_cast<std::uint16_t>(ch + 1));
                ++result.channelsChanged;
            }
        }
    }
    if (countAsMasterOnly) ++stats_.masterOnlyUniverses;
}

FrameResult FastMergeEngine::merge() {
    if (!everMerged_) { // LUT starts zeroed; build it before first use
        rebuildMasterLut();
        everMerged_ = true;
    }
    FrameResult result;
    result.frame = ++stats_.frames;
    for (std::size_t ui = 0; ui < universes_.size(); ++ui) {
        changed_[ui].clear();
        universeChanged_[ui] = 0;
        const int dirty = dirtyCount_[ui];
        if (dirty == 0 && !masterDirty_) {
            ++result.universesSkipped;
            ++stats_.skippedUniverses;
            continue;
        }
        if (dirty > 0) {
            ++result.universesMerged;
            if (dirty > fullThreshold_)
                mergeUniverseFull(static_cast<int>(ui), result);
            else
                mergeUniverseIncremental(static_cast<int>(ui), result);
            dirtyMask_[ui].fill(0);
            dirtyCount_[ui] = 0;
            if (masterDirty_) {
                // Merged channels already used the current LUT; the rest
                // of the universe still needs it applied.
                applyMasterUniverse(static_cast<int>(ui), result, true, false);
                std::sort(changed_[ui].begin(), changed_[ui].end());
            }
        } else {
            applyMasterUniverse(static_cast<int>(ui), result, true);
        }
        if (!changed_[ui].empty()) {
            universeChanged_[ui] = 1;
            ++result.universesChanged;
        }
    }
    masterDirty_ = false;
    stats_.channelsMerged += result.channelsMerged;
    stats_.channelsChanged += result.channelsChanged;
    result.anyChanged = result.channelsChanged > 0;
    return result;
}

// ------------------------------------------------------------- frame access
std::span<const std::uint8_t>
FastMergeEngine::requestedFrame(int universe) const {
    const int ui = universeIndex(universe);
    if (ui < 0) return {};
    return std::span<const std::uint8_t>(
        requested_[static_cast<std::size_t>(ui)].data(), kChannelsPerUniverse);
}
std::span<const std::uint8_t>
FastMergeEngine::effectiveFrame(int universe) const {
    const int ui = universeIndex(universe);
    if (ui < 0) return {};
    return std::span<const std::uint8_t>(
        effective_[static_cast<std::size_t>(ui)].data(), kChannelsPerUniverse);
}
std::uint8_t FastMergeEngine::requestedValue(int universe, int channel) const {
    const auto frame = requestedFrame(universe);
    if (frame.empty() || channel < 1 || channel > kChannelsPerUniverse) return 0;
    return frame[static_cast<std::size_t>(channel - 1)];
}
std::uint8_t FastMergeEngine::effectiveValue(int universe, int channel) const {
    const auto frame = effectiveFrame(universe);
    if (frame.empty() || channel < 1 || channel > kChannelsPerUniverse) return 0;
    return frame[static_cast<std::size_t>(channel - 1)];
}
int FastMergeEngine::sourceLayer(int universe, int channel) const {
    const int ui = universeIndex(universe);
    if (ui < 0 || channel < 1 || channel > kChannelsPerUniverse) return -1;
    const int slot = sourceSlot_[static_cast<std::size_t>(ui)]
                                 [static_cast<std::size_t>(channel - 1)];
    return slot < 0 ? -1 : layers_[static_cast<std::size_t>(slot)].id;
}
std::span<const std::uint16_t> FastMergeEngine::changedChannels(int universe) const {
    const int ui = universeIndex(universe);
    if (ui < 0) return {};
    const auto& v = changed_[static_cast<std::size_t>(ui)];
    return {v.data(), v.size()};
}
bool FastMergeEngine::universeChanged(int universe) const {
    const int ui = universeIndex(universe);
    return ui >= 0 && universeChanged_[static_cast<std::size_t>(ui)] != 0;
}
int FastMergeEngine::dirtyChannelCount(int universe) const {
    const int ui = universeIndex(universe);
    return ui < 0 ? 0 : dirtyCount_[static_cast<std::size_t>(ui)];
}
MergeStats FastMergeEngine::stats() const {
    MergeStats out = stats_;
    out.universeCount = universes_.size();
    out.layerCount = layers_.size();
    out.memoryBytes = values_.size() + flags_.size() +
                      seqs_.size() * sizeof(std::uint64_t) +
                      (requested_.size() + effective_.size()) * kChannelsPerUniverse +
                      sourceSlot_.size() * kChannelsPerUniverse * sizeof(int);
    for (const auto& c : changed_) out.memoryBytes += c.capacity() * sizeof(std::uint16_t);
    return out;
}
void FastMergeEngine::resetStats() {
    const auto frames = stats_.frames;
    stats_ = MergeStats{};
    stats_.frames = frames; // frame numbering stays monotonic
}

// ---------------------------------------------------------------- benchmark
MergeBenchmarkResult runMergeBenchmark(const MergeBenchmarkConfig& config) {
    MergeBenchmarkResult result;
    const int universes = std::max(1, config.universes);
    const int layers = std::max(1, config.layers);
    const int frames = std::max(1, config.frames);
    const int writes = std::max(0, config.writesPerFrame);

    auto runOnce = [&](bool forceFull, double& nsPerFrame,
                       std::uint64_t& channelsMerged, std::uint64_t& checksum) {
        FastMergeEngine engine;
        for (int u = 1; u <= universes; ++u) engine.addUniverse(u);
        std::vector<int> layerIds;
        for (int l = 0; l < layers; ++l)
            layerIds.push_back(engine.addLayer("layer" + std::to_string(l), l % 5));
        if (forceFull) engine.setFullMergeThreshold(0);
        // Seed a dense show: every layer touches every universe.
        std::array<std::uint8_t, kChannelsPerUniverse> seed{};
        for (int l = 0; l < layers; ++l) {
            for (int ch = 0; ch < kChannelsPerUniverse; ++ch)
                seed[static_cast<std::size_t>(ch)] =
                    static_cast<std::uint8_t>((ch * 7 + l * 31) & 0xFF);
            for (int u = 1; u <= universes; ++u)
                engine.setUniverse(layerIds[static_cast<std::size_t>(l)], u, seed,
                                   l % 3 == 0 ? MergeMode::Ltp : MergeMode::Htp);
        }
        engine.merge();
        engine.resetStats();
        std::uint64_t rng = config.seed ? config.seed : 1;
        auto next = [&]() { // xorshift64*, deterministic across runs/platforms
            rng ^= rng >> 12;
            rng ^= rng << 25;
            rng ^= rng >> 27;
            return rng * 0x2545F4914F6CDD1Dull;
        };
        checksum = 1469598103934665603ull; // FNV-1a offset basis
        const auto t0 = std::chrono::steady_clock::now();
        for (int f = 0; f < frames; ++f) {
            for (int w = 0; w < writes; ++w) {
                const std::uint64_t r = next();
                engine.set(layerIds[r % static_cast<std::uint64_t>(layers)],
                           1 + static_cast<int>((r >> 8) % static_cast<std::uint64_t>(universes)),
                           1 + static_cast<int>((r >> 20) % kChannelsPerUniverse),
                           static_cast<std::uint8_t>(r >> 32),
                           (r & 0x40) ? MergeMode::Ltp : MergeMode::Htp);
            }
            if (forceFull) engine.invalidateAll();
            engine.merge();
            // Fold one universe per frame into the checksum (cheap, and the
            // same universe sequence in both runs).
            const auto frame = engine.effectiveFrame(1 + (f % universes));
            for (const std::uint8_t v : frame) {
                checksum ^= v;
                checksum *= 1099511628211ull;
            }
        }
        const auto t1 = std::chrono::steady_clock::now();
        nsPerFrame = static_cast<double>(
                         std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0)
                             .count()) /
                     frames;
        channelsMerged = engine.stats().channelsMerged;
        result.memoryBytes = engine.stats().memoryBytes;
    };

    std::uint64_t incChecksum = 0, fullChecksum = 0;
    runOnce(false, result.incrementalNsPerFrame, result.incrementalChannelsMerged,
            incChecksum);
    runOnce(true, result.fullNsPerFrame, result.fullChannelsMerged, fullChecksum);
    result.checksum = incChecksum;
    result.checksumsMatch = incChecksum == fullChecksum;
    result.speedup = result.incrementalNsPerFrame > 0
                         ? result.fullNsPerFrame / result.incrementalNsPerFrame
                         : 0.0;
    return result;
}

} // namespace lumen::core3

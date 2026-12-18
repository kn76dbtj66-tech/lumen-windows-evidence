#include "lumen/core/dmx_engine.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace lumen::core {
namespace {
constexpr std::uint8_t kTouched = 0x1;
constexpr std::uint8_t kLtp = 0x2;
} // namespace

std::uint32_t DmxEngine::maxValueForBits(int bits) {
    if (bits != 8 && bits != 16 && bits != 24 && bits != 32)
        throw std::invalid_argument("attribute bits must be 8/16/24/32");
    return bits == 32 ? 0xFFFFFFFFu : ((1u << bits) - 1u);
}
std::vector<std::uint8_t> DmxEngine::encode(std::uint32_t value, int bits) {
    const std::uint32_t max = maxValueForBits(bits);
    value = std::min(value, max);
    // Sized up front: one allocation, no push_back growth reallocations.
    std::vector<std::uint8_t> out(static_cast<std::size_t>(bits / 8));
    for (int i = 0, shift = bits - 8; shift >= 0; ++i, shift -= 8)
        out[static_cast<std::size_t>(i)] =
            static_cast<std::uint8_t>((value >> shift) & 0xFFu);
    return out;
}
std::uint32_t DmxEngine::decode(const std::uint8_t* bytes, int bits) {
    (void)maxValueForBits(bits);
    if (!bytes) throw std::invalid_argument("decode: null bytes");
    std::uint32_t v = 0;
    for (int i = 0; i < bits / 8; ++i) v = (v << 8) | bytes[i];
    return v;
}
std::vector<std::uint8_t> DmxEngine::encodeNormalized(double v01, int bits) {
    const double c = std::isnan(v01) ? 0.0 : std::clamp(v01, 0.0, 1.0);  // KI4
    return encode(static_cast<std::uint32_t>(std::llround(c * maxValueForBits(bits))), bits);
}
double DmxEngine::decodeNormalized(const std::uint8_t* bytes, int bits) {
    return static_cast<double>(decode(bytes, bits)) / maxValueForBits(bits);
}

std::uint8_t FrameSnapshot::value(int universe, int channel) const {
    auto it = universes.find(universe);
    if (it == universes.end() || channel < 1 || channel > kChannelsPerUniverse) return 0;
    return it->second[static_cast<std::size_t>(channel - 1)];
}
std::uint8_t FrameSnapshot::requestedValue(int universe, int channel) const {
    auto it = requested.find(universe);
    if (it == requested.end() || channel < 1 || channel > kChannelsPerUniverse) return 0;
    return it->second[static_cast<std::size_t>(channel - 1)];
}

// ---- universes (sorted; flat per-layer slices follow this order) ----
int DmxEngine::universeIndex(int universe) const {
    const auto it = std::lower_bound(universes_.begin(), universes_.end(), universe);
    if (it == universes_.end() || *it != universe) return -1;
    return static_cast<int>(it - universes_.begin());
}
int DmxEngine::ensureUniverse(int universe) {
    const auto it = std::lower_bound(universes_.begin(), universes_.end(), universe);
    if (it != universes_.end() && *it == universe)
        return static_cast<int>(it - universes_.begin());
    const auto idx = static_cast<std::size_t>(it - universes_.begin());
    // Insert a zeroed 512-cell slice into every layer's flat buffers.
    // Structural change only; appending (ascending ids) is a plain resize.
    const auto cellPos = static_cast<std::ptrdiff_t>(idx * kChannelsPerUniverse);
    for (auto& l : layers_) {
        l.seq.insert(l.seq.begin() + cellPos, kChannelsPerUniverse, 0);
        l.value.insert(l.value.begin() + cellPos, kChannelsPerUniverse, 0);
        l.flags.insert(l.flags.begin() + cellPos, kChannelsPerUniverse, 0);
        l.universeTouched.insert(l.universeTouched.begin() +
                                     static_cast<std::ptrdiff_t>(idx),
                                 0);
    }
    universes_.insert(it, universe);
    return static_cast<int>(idx);
}
bool DmxEngine::addUniverse(int universe) {
    if (universe < 1 || hasUniverse(universe)) return false;
    ensureUniverse(universe);
    return true;
}
bool DmxEngine::removeUniverse(int universe) {
    const int idx = universeIndex(universe);
    if (idx < 0) return false;
    const auto cellPos = static_cast<std::ptrdiff_t>(
        static_cast<std::size_t>(idx) * kChannelsPerUniverse);
    for (auto& l : layers_) {
        l.seq.erase(l.seq.begin() + cellPos, l.seq.begin() + cellPos + kChannelsPerUniverse);
        l.value.erase(l.value.begin() + cellPos, l.value.begin() + cellPos + kChannelsPerUniverse);
        l.flags.erase(l.flags.begin() + cellPos, l.flags.begin() + cellPos + kChannelsPerUniverse);
        l.universeTouched.erase(l.universeTouched.begin() + idx);
    }
    universes_.erase(universes_.begin() + idx);
    return true;
}
bool DmxEngine::hasUniverse(int universe) const { return universeIndex(universe) >= 0; }
std::vector<int> DmxEngine::universeIds() const { return universes_; }

// ---- layers ----
int DmxEngine::findLayerIndex(const std::string& name) const {
    for (std::size_t i = 0; i < layers_.size(); ++i)
        if (layers_[i].name == name) return static_cast<int>(i);
    return -1;
}
void DmxEngine::rebuildLayerOrder() {
    // Hoisted out of the per-channel merge: rebuilt only when the layer
    // set / priorities / enabled flags change, never per frame. Capacity
    // is retained, so steady-state rebuilds do not allocate either.
    layerOrder_.clear();
    for (std::size_t i = 0; i < layers_.size(); ++i)
        if (layers_[i].enabled) layerOrder_.push_back(static_cast<int>(i));
    std::stable_sort(layerOrder_.begin(), layerOrder_.end(),
                     [&](int a, int b) { return layers_[a].priority < layers_[b].priority; });
}
bool DmxEngine::addLayer(const std::string& name, int priority) {
    if (name.empty() || findLayerIndex(name) >= 0) return false;
    Layer layer;
    layer.name = name;
    layer.priority = priority;
    layer.enabled = true;
    const std::size_t cells = universes_.size() * kChannelsPerUniverse;
    layer.seq.assign(cells, 0);
    layer.value.assign(cells, 0);
    layer.flags.assign(cells, 0);
    layer.universeTouched.assign(universes_.size(), 0);
    layers_.push_back(std::move(layer));
    rebuildLayerOrder();
    return true;
}
bool DmxEngine::removeLayer(const std::string& name) {
    const int idx = findLayerIndex(name);
    if (idx < 0) return false;
    layers_.erase(layers_.begin() + idx);
    rebuildLayerOrder();
    return true;
}
bool DmxEngine::setLayerPriority(const std::string& name, int priority) {
    const int idx = findLayerIndex(name);
    if (idx < 0) return false;
    if (layers_[static_cast<std::size_t>(idx)].priority != priority) {
        layers_[static_cast<std::size_t>(idx)].priority = priority;
        rebuildLayerOrder();
    }
    return true;
}
bool DmxEngine::setLayerEnabled(const std::string& name, bool enabled) {
    const int idx = findLayerIndex(name);
    if (idx < 0) return false;
    if (layers_[static_cast<std::size_t>(idx)].enabled != enabled) {
        layers_[static_cast<std::size_t>(idx)].enabled = enabled;
        rebuildLayerOrder();
    }
    return true;
}
std::vector<std::string> DmxEngine::layerNames() const {
    std::vector<std::string> out;
    out.reserve(layers_.size());
    for (const auto& l : layers_) out.push_back(l.name);
    return out;
}
void DmxEngine::clearLayer(const std::string& name) {
    const int idx = findLayerIndex(name);
    if (idx < 0) return;
    Layer& l = layers_[static_cast<std::size_t>(idx)];
    // Zero in place: buffers (and capacity) are kept for reuse.
    std::fill(l.seq.begin(), l.seq.end(), 0);
    std::fill(l.value.begin(), l.value.end(), 0);
    std::fill(l.flags.begin(), l.flags.end(), 0);
    std::fill(l.universeTouched.begin(), l.universeTouched.end(), 0);
}
void DmxEngine::clearAllLayers() {
    for (auto& l : layers_) {
        std::fill(l.seq.begin(), l.seq.end(), 0);
        std::fill(l.value.begin(), l.value.end(), 0);
        std::fill(l.flags.begin(), l.flags.end(), 0);
        std::fill(l.universeTouched.begin(), l.universeTouched.end(), 0);
    }
}

bool DmxEngine::setChannel(const std::string& layer, int universe, int channel,
                           std::uint8_t value, MergeMode mode) {
    const int li = findLayerIndex(layer);
    if (li < 0 || universe < 1 || channel < 1 || channel > kChannelsPerUniverse)
        return false;
    const int ui = ensureUniverse(universe);
    Layer& l = layers_[static_cast<std::size_t>(li)];
    const std::size_t cell = static_cast<std::size_t>(ui) * kChannelsPerUniverse +
                             static_cast<std::size_t>(channel - 1);
    l.value[cell] = value;
    l.flags[cell] = static_cast<std::uint8_t>(
        kTouched | (mode == MergeMode::Ltp ? kLtp : 0));
    l.seq[cell] = ++seq_;
    l.universeTouched[static_cast<std::size_t>(ui)] = 1;
    return true;
}
bool DmxEngine::releaseChannel(const std::string& layer, int universe, int channel) {
    const int li = findLayerIndex(layer);
    if (li < 0 || channel < 1 || channel > kChannelsPerUniverse) return false;
    const int ui = universeIndex(universe);
    if (ui < 0) return false;
    Layer& l = layers_[static_cast<std::size_t>(li)];
    // Preserve the old map-backed semantics: releasing in a universe the
    // layer never wrote is a failure, even though the flat slice exists.
    if (!l.universeTouched[static_cast<std::size_t>(ui)]) return false;
    const std::size_t cell = static_cast<std::size_t>(ui) * kChannelsPerUniverse +
                             static_cast<std::size_t>(channel - 1);
    l.seq[cell] = 0;
    l.value[cell] = 0;
    l.flags[cell] = 0;
    return true;
}
bool DmxEngine::setAttribute(const std::string& layer, int universe, int startChannel,
                             int bits, std::uint32_t value, MergeMode mode) {
    if (bits != 8 && bits != 16 && bits != 24 && bits != 32) return false;
    const int width = bits / 8;
    if (startChannel < 1 || startChannel + width - 1 > kChannelsPerUniverse) return false;
    const int li = findLayerIndex(layer);
    if (li < 0) return false;
    // Historical quirk, preserved: universe < 1 wrote nothing yet reported
    // success (the old code ignored setChannel's failure per byte).
    if (universe < 1) return true;
    // Direct flat writes: no encode() vector, no per-byte layer/universe
    // lookups. Sequence numbers still advance per byte, coarse first.
    value = std::min(value, maxValueForBits(bits));
    const int ui = ensureUniverse(universe);
    Layer& l = layers_[static_cast<std::size_t>(li)];
    const std::size_t base = static_cast<std::size_t>(ui) * kChannelsPerUniverse +
                             static_cast<std::size_t>(startChannel - 1);
    const std::uint8_t flags = static_cast<std::uint8_t>(
        kTouched | (mode == MergeMode::Ltp ? kLtp : 0));
    for (int i = 0, shift = bits - 8; i < width; ++i, shift -= 8) {
        const std::size_t cell = base + static_cast<std::size_t>(i);
        l.value[cell] = static_cast<std::uint8_t>((value >> shift) & 0xFFu);
        l.flags[cell] = flags;
        l.seq[cell] = ++seq_;
    }
    l.universeTouched[static_cast<std::size_t>(ui)] = 1;
    return true;
}
bool DmxEngine::setAttributeNormalized(const std::string& layer, int universe, int startChannel,
                                       int bits, double v01, MergeMode mode) {
    if (bits != 8 && bits != 16 && bits != 24 && bits != 32) return false;
    const double c = std::clamp(v01, 0.0, 1.0);
    return setAttribute(layer, universe, startChannel, bits,
                        static_cast<std::uint32_t>(std::llround(c * maxValueForBits(bits))), mode);
}
std::optional<std::uint32_t> DmxEngine::attributeValue(int universe, int startChannel, int bits) const {
    if (bits != 8 && bits != 16 && bits != 24 && bits != 32) return std::nullopt;
    if (startChannel < 1 || startChannel + bits / 8 - 1 > kChannelsPerUniverse) return std::nullopt;
    const int ui = universeIndex(universe);
    std::uint8_t buf[4] = {0, 0, 0, 0};
    if (ui >= 0)
        for (int i = 0; i < bits / 8; ++i)
            buf[i] = mergeChannel(ui, startChannel - 1 + i).value;
    return decode(buf, bits);
}
std::optional<double> DmxEngine::attributeNormalized(int universe, int startChannel, int bits) const {
    auto v = attributeValue(universe, startChannel, bits);
    if (!v) return std::nullopt;
    return static_cast<double>(*v) / maxValueForBits(bits);
}

void DmxEngine::setGrandMaster(double v01) {  // KI4: NaN must not poison
    grandMaster_ = std::isnan(v01) ? 0.0 : std::clamp(v01, 0.0, 1.0);
}
void DmxEngine::advanceTime(double dt) { if (dt > 0) time_ += dt; }
void DmxEngine::setTime(double seconds) { time_ = std::max(0.0, seconds); }

// Sequential merge semantics: enabled layers apply in (priority, write-seq)
// order; HTP raises the result when its value is >= it, LTP overwrites it.
// That is exactly reproduced by two linear passes, with no per-channel
// sort/vector/string:
//   1. the last LTP cell in merge order (max priority, then max seq)
//      overwrites everything before it, so only it matters among LTPs;
//   2. after it, only HTP cells later in merge order can raise the
//      result, and the winner is the largest such value, ties going to
//      the last in merge order (>= in the sequential form). With no LTP,
//      the same rule over all HTP cells applies (including a touched 0,
//      which still names a source layer).
// Write seqs are globally unique, so (priority, seq) is a total order on
// touched cells and pass order over layers does not affect the outcome.
DmxEngine::MergeResult DmxEngine::mergeChannel(int universeIdx, int channelIdx) const {
    const std::size_t cell = static_cast<std::size_t>(universeIdx) * kChannelsPerUniverse +
                             static_cast<std::size_t>(channelIdx);
    bool hasLtp = false;
    std::uint8_t ltpValue = 0;
    int ltpPriority = 0, ltpSource = -1;
    std::uint64_t ltpSeq = 0;
    for (const int li : layerOrder_) {
        const Layer& l = layers_[static_cast<std::size_t>(li)];
        if (l.flags[cell] != (kTouched | kLtp)) continue;
        if (!hasLtp || l.priority > ltpPriority ||
            (l.priority == ltpPriority && l.seq[cell] > ltpSeq)) {
            hasLtp = true;
            ltpValue = l.value[cell];
            ltpPriority = l.priority;
            ltpSeq = l.seq[cell];
            ltpSource = li;
        }
    }
    bool hasHtp = false;
    std::uint8_t htpValue = 0;
    int htpPriority = 0, htpSource = -1;
    std::uint64_t htpSeq = 0;
    for (const int li : layerOrder_) {
        const Layer& l = layers_[static_cast<std::size_t>(li)];
        if (l.flags[cell] != kTouched) continue;  // touched HTP only
        if (hasLtp && l.priority < ltpPriority) continue;
        if (hasLtp && l.priority == ltpPriority && l.seq[cell] < ltpSeq) continue;
        const std::uint8_t v = l.value[cell];
        if (!hasHtp || v > htpValue ||
            (v == htpValue && (l.priority > htpPriority ||
                                (l.priority == htpPriority && l.seq[cell] > htpSeq)))) {
            hasHtp = true;
            htpValue = v;
            htpPriority = l.priority;
            htpSeq = l.seq[cell];
            htpSource = li;
        }
    }
    if (hasHtp && (!hasLtp || htpValue >= ltpValue)) return {htpValue, htpSource};
    if (hasLtp) return {ltpValue, ltpSource};
    return {};
}
std::uint8_t DmxEngine::applyMaster(std::uint8_t requested) const {
    if (blackout_) return 0;
    return static_cast<std::uint8_t>(std::llround(requested * grandMaster_));
}
std::uint8_t DmxEngine::requestedValue(int universe, int channel) const {
    if (channel < 1 || channel > kChannelsPerUniverse) return 0;
    const int ui = universeIndex(universe);
    return ui < 0 ? 0 : mergeChannel(ui, channel - 1).value;
}
std::uint8_t DmxEngine::effectiveValue(int universe, int channel) const {
    return applyMaster(requestedValue(universe, channel));
}

namespace {
// Make `map`'s keys exactly `universes` (both sorted ascending), reusing
// existing nodes when they already match. Allocates only on a key change.
void syncUniverseKeys(
    std::map<int, std::array<std::uint8_t, kChannelsPerUniverse>>& map,
    const std::vector<int>& universes) {
    if (map.size() == universes.size()) {
        auto it = map.begin();
        bool same = true;
        for (const int u : universes) {
            if (it->first != u) { same = false; break; }
            ++it;
        }
        if (same) return;
    }
    map.clear();
    for (const int u : universes) map.emplace_hint(map.end(), u, std::array<std::uint8_t, kChannelsPerUniverse>{});
}
} // namespace

void DmxEngine::snapshotInto(FrameSnapshot& out) const {
    out.frame = ++frame_;
    out.timeSeconds = time_;
    out.grandMaster = grandMaster_;
    out.blackout = blackout_;
    syncUniverseKeys(out.universes, universes_);
    syncUniverseKeys(out.requested, universes_);
    // Grand-master/blackout as a 256-entry LUT on the stack: identical
    // rounding to applyMaster(), no per-channel llround.
    std::array<std::uint8_t, 256> master{};
    if (!blackout_) {
        if (grandMaster_ == 1.0) {
            for (int v = 0; v < 256; ++v) master[static_cast<std::size_t>(v)] = static_cast<std::uint8_t>(v);
        } else {
            for (int v = 0; v < 256; ++v)
                master[static_cast<std::size_t>(v)] =
                    static_cast<std::uint8_t>(std::llround(v * grandMaster_));
        }
    }
    // Both maps and universes_ are sorted by universe id: walk in lockstep,
    // no map lookups in the fill loop.
    auto effIt = out.universes.begin();
    auto reqIt = out.requested.begin();
    for (std::size_t ui = 0; ui < universes_.size(); ++ui, ++effIt, ++reqIt) {
        auto& eff = effIt->second;
        auto& req = reqIt->second;
        for (int ch = 0; ch < kChannelsPerUniverse; ++ch) {
            const std::uint8_t r = mergeChannel(static_cast<int>(ui), ch).value;
            req[static_cast<std::size_t>(ch)] = r;
            eff[static_cast<std::size_t>(ch)] = master[r];
        }
    }
}
FrameSnapshot DmxEngine::snapshot() const {
    FrameSnapshot snap;
    snapshotInto(snap);
    return snap;
}
void DmxEngine::universeMonitorInto(int universe, std::vector<ChannelMonitor>& out) const {
    out.resize(kChannelsPerUniverse);
    const int ui = universeIndex(universe);
    for (int ch = 0; ch < kChannelsPerUniverse; ++ch) {
        ChannelMonitor& m = out[static_cast<std::size_t>(ch)];
        m.channel = ch + 1;
        if (ui < 0) {
            m.requested = 0;
            m.effective = 0;
            m.sourceLayer.clear();
            m.active = false;
            continue;
        }
        const MergeResult merged = mergeChannel(ui, ch);
        m.requested = merged.value;
        m.effective = applyMaster(merged.value);
        if (merged.sourceLayer >= 0)
            m.sourceLayer = layers_[static_cast<std::size_t>(merged.sourceLayer)].name;
        else
            m.sourceLayer.clear();
        m.active = m.effective != 0;
    }
}
std::vector<ChannelMonitor> DmxEngine::universeMonitor(int universe) const {
    std::vector<ChannelMonitor> out;
    universeMonitorInto(universe, out);
    return out;
}
void DmxEngine::diagnosticsInto(DmxDiagnostics& out) const {
    out.universeCount = universes_.size();
    out.layerCount = layers_.size();
    out.frameCount = frame_;
    out.timeSeconds = time_;
    out.grandMaster = grandMaster_;
    out.blackout = blackout_;
    out.activeChannels = 0;
    out.touchedChannels = 0;
    // Master LUT as in snapshotInto (active == effective != 0).
    std::array<std::uint8_t, 256> master{};
    if (!blackout_)
        for (int v = 0; v < 256; ++v)
            master[static_cast<std::size_t>(v)] =
                static_cast<std::uint8_t>(std::llround(v * grandMaster_));
    for (std::size_t ui = 0; ui < universes_.size(); ++ui) {
        for (int ch = 0; ch < kChannelsPerUniverse; ++ch) {
            const MergeResult merged = mergeChannel(static_cast<int>(ui), ch);
            if (merged.sourceLayer >= 0) ++out.touchedChannels;
            if (master[merged.value] != 0) ++out.activeChannels;
        }
    }
    // Reuse existing warning strings (clear() would free their buffers and
    // force a fresh allocation per warning on every call).
    std::size_t w = 0;
    const auto addWarning = [&](const char* text) {
        if (w < out.warnings.size())
            out.warnings[w] = text;
        else
            out.warnings.emplace_back(text);
        ++w;
    };
    if (universes_.empty()) addWarning("no universes configured");
    if (layers_.empty()) addWarning("no layers configured");
    if (blackout_) addWarning("blackout active");
    if (grandMaster_ < 1.0) addWarning("grand master below full");
    out.warnings.resize(w);
}
DmxDiagnostics DmxEngine::diagnostics() const {
    DmxDiagnostics d;
    diagnosticsInto(d);
    return d;
}

} // namespace lumen::core

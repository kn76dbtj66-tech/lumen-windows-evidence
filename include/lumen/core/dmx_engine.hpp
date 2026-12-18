#pragma once
// LUMEN core DMX engine: pure C++20, no Qt, no physical output.
// Multi-universe (512 channels each), layered HTP/LTP merge with priorities,
// grand master, blackout, immutable snapshots, virtual clock, diagnostics.
//
// Performance: layer cells live in flat structure-of-arrays buffers sized
// only on structural change (add/remove universe/layer), the enabled-layer
// priority order is cached and rebuilt only when it changes, and merging a
// channel is O(layers) with no allocation, sorting or string copies.
// snapshotInto() into a reused FrameSnapshot is allocation-free once the
// snapshot's universe maps match the engine's universes; snapshot() pays
// only the returned maps' node allocations (2 per universe).
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::core {

inline constexpr int kChannelsPerUniverse = 512;

enum class MergeMode { Htp, Ltp };

struct ChannelMonitor {
    int channel = 0;              // 1..512
    std::uint8_t requested = 0;   // merged, before grand master / blackout
    std::uint8_t effective = 0;   // after grand master / blackout
    std::string sourceLayer;      // layer that last determined the value ("" if none)
    bool active = false;
};

struct FrameSnapshot {
    std::uint64_t frame = 0;
    double timeSeconds = 0.0;
    double grandMaster = 1.0;
    bool blackout = false;
    // universe id -> effective channel values (immutable copy)
    std::map<int, std::array<std::uint8_t, kChannelsPerUniverse>> universes;
    std::map<int, std::array<std::uint8_t, kChannelsPerUniverse>> requested;
    [[nodiscard]] std::uint8_t value(int universe, int channel) const;
    [[nodiscard]] std::uint8_t requestedValue(int universe, int channel) const;
};

struct DmxDiagnostics {
    std::size_t universeCount = 0;
    std::size_t layerCount = 0;
    std::size_t activeChannels = 0;   // effective != 0
    std::size_t touchedChannels = 0;  // any layer touches it
    std::uint64_t frameCount = 0;
    double timeSeconds = 0.0;
    double grandMaster = 1.0;
    bool blackout = false;
    std::vector<std::string> warnings;
};

class DmxEngine {
public:
    // ---- attribute encode/decode (big-endian: coarse byte first) ----
    // bits must be 8, 16, 24 or 32. Throws std::invalid_argument otherwise.
    static std::vector<std::uint8_t> encode(std::uint32_t value, int bits);
    static std::uint32_t decode(const std::uint8_t* bytes, int bits);
    static std::vector<std::uint8_t> encodeNormalized(double v01, int bits);
    static double decodeNormalized(const std::uint8_t* bytes, int bits);
    static std::uint32_t maxValueForBits(int bits);

    // ---- universes ----
    bool addUniverse(int universe);            // false if already present / id < 1
    bool removeUniverse(int universe);
    [[nodiscard]] bool hasUniverse(int universe) const;
    [[nodiscard]] std::vector<int> universeIds() const;

    // ---- layers ----
    // Higher priority wins for LTP; HTP takes the maximum. Within equal
    // priority, the most recently written LTP cell wins.
    bool addLayer(const std::string& name, int priority = 0);
    bool removeLayer(const std::string& name);
    bool setLayerPriority(const std::string& name, int priority);
    bool setLayerEnabled(const std::string& name, bool enabled);
    [[nodiscard]] std::vector<std::string> layerNames() const;
    void clearLayer(const std::string& name);
    void clearAllLayers();

    // Write one channel (1..512) on a layer. Creates the universe if needed.
    // Returns false for unknown layer / bad channel / bad universe.
    bool setChannel(const std::string& layer, int universe, int channel,
                    std::uint8_t value, MergeMode mode = MergeMode::Htp);
    bool releaseChannel(const std::string& layer, int universe, int channel);

    // Write a multi-byte attribute starting at startChannel (1-based).
    // Fails (no partial write) if it would cross the 512 boundary.
    bool setAttribute(const std::string& layer, int universe, int startChannel,
                      int bits, std::uint32_t value, MergeMode mode = MergeMode::Ltp);
    bool setAttributeNormalized(const std::string& layer, int universe, int startChannel,
                                int bits, double v01, MergeMode mode = MergeMode::Ltp);
    // Read merged (requested) attribute value back.
    [[nodiscard]] std::optional<std::uint32_t> attributeValue(int universe, int startChannel, int bits) const;
    [[nodiscard]] std::optional<double> attributeNormalized(int universe, int startChannel, int bits) const;

    // ---- master section ----
    void setGrandMaster(double v01);           // clamped 0..1
    [[nodiscard]] double grandMaster() const { return grandMaster_; }
    void setBlackout(bool on) { blackout_ = on; }
    [[nodiscard]] bool blackout() const { return blackout_; }

    // ---- virtual clock (frame-rate independent, deterministic in tests) ----
    void advanceTime(double dtSeconds);        // negative dt ignored
    void setTime(double seconds);
    [[nodiscard]] double now() const { return time_; }

    // ---- output (in-memory only; NO physical output in core) ----
    [[nodiscard]] FrameSnapshot snapshot() const;   // increments frame counter
    // Same as snapshot(), writing into `out` and reusing its universe maps.
    // Allocation-free once `out` is sized for the current universe set
    // (the per-frame path); allocates map nodes only when that set changes.
    void snapshotInto(FrameSnapshot& out) const;    // increments frame counter
    [[nodiscard]] std::uint8_t requestedValue(int universe, int channel) const;
    [[nodiscard]] std::uint8_t effectiveValue(int universe, int channel) const;
    [[nodiscard]] std::vector<ChannelMonitor> universeMonitor(int universe) const;
    // Reusing variant: `out` is resized to 512, keeping its capacity and
    // each entry's sourceLayer string capacity.
    void universeMonitorInto(int universe, std::vector<ChannelMonitor>& out) const;
    [[nodiscard]] DmxDiagnostics diagnostics() const;
    void diagnosticsInto(DmxDiagnostics& out) const;  // reuses out.warnings

private:
    // Flat SoA cell buffers per layer, index =
    // universeIndex * kChannelsPerUniverse + (channel - 1), where
    // universeIndex is the position in universes_ (kept sorted). All four
    // buffers are sized universes_.size() * kChannelsPerUniverse (the last
    // one universes_.size()) and only resized on structural change.
    struct Layer {
        std::string name; int priority = 0; bool enabled = true;
        std::vector<std::uint64_t> seq;    // write sequence per cell
        std::vector<std::uint8_t> value;   // cell value
        std::vector<std::uint8_t> flags;   // bit 0: touched, bit 1: LTP
        std::vector<std::uint8_t> universeTouched;  // layer wrote this universe
    };
    [[nodiscard]] int findLayerIndex(const std::string& name) const;  // -1 if none
    [[nodiscard]] int universeIndex(int universe) const;              // -1 if none
    int ensureUniverse(int universe);  // universe >= 1; inserts flat slices if new
    void rebuildLayerOrder();          // enabled layers, priority ascending (stable)
    struct MergeResult { std::uint8_t value = 0; int sourceLayer = -1; };
    // Merged requested value + source layer index for one channel.
    // O(layers), no allocation/sort/string copy (see .cpp for the proof
    // that two linear passes reproduce the sequential merge exactly).
    [[nodiscard]] MergeResult mergeChannel(int universeIdx, int channelIdx) const;
    [[nodiscard]] std::uint8_t applyMaster(std::uint8_t requested) const;

    std::vector<int> universes_;       // sorted ascending
    std::vector<Layer> layers_;
    std::vector<int> layerOrder_;      // cached merge order (indices into layers_)
    double grandMaster_ = 1.0;
    bool blackout_ = false;
    double time_ = 0.0;
    mutable std::uint64_t frame_ = 0;
    std::uint64_t seq_ = 0;
};

} // namespace lumen::core

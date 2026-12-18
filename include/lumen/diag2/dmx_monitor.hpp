#pragma once
// LUMEN diag2: DMX monitor analysis over virtual FrameSnapshots.
// Pure C++20 model, demo mode: reads snapshots, never transmits. All time
// is caller-supplied (snapshot.timeSeconds), so results are deterministic
// and unit-testable. Answers the questions a DMX monitor window raises:
// what is on, what changed, what is stuck / flickering / saturated, and
// how much of the requested look the grand master / blackout is eating.
#include "lumen/core/dmx_engine.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::diag2 {

enum class Severity { Info, Warning, Blocker };
[[nodiscard]] const char* toString(Severity s);

struct Issue {
    Severity severity = Severity::Info;
    std::string code;     // stable machine code, e.g. "dmx.stuck_channel"
    std::string message;  // human-readable, includes the numbers
    int universe = 0;     // 0 = rig-wide
    int channel = 0;      // 0 = universe/rig-wide, else 1..512
};

struct ChannelRef {
    int universe = 0;
    int channel = 0;  // 1..512
    std::uint8_t value = 0;
};

// Contiguous run of non-zero channels inside one universe (a patched
// fixture footprint usually shows up as one run).
struct ActiveRun {
    int universe = 0;
    int startChannel = 0;  // 1..512 inclusive
    int endChannel = 0;
    std::uint8_t peak = 0;
    [[nodiscard]] int length() const { return endChannel - startChannel + 1; }
};

struct UniverseStats {
    int universe = 0;
    std::size_t active = 0;   // effective != 0
    std::size_t zero = 0;
    std::size_t full = 0;     // effective == 255
    std::uint64_t sum = 0;
    double mean = 0.0;        // over all 512 channels
    double meanActive = 0.0;  // over active channels only (0 if none)
    std::uint8_t peak = 0;
    int peakChannel = 0;      // first channel at peak, 0 if all zero
    // 16 bins of 16 values each: bin b counts values in [16b, 16b+15].
    std::array<std::size_t, 16> histogram{};
    // Shannon entropy of the value distribution, bits (0 = one value only,
    // 8 = perfectly uniform). A flat look scores low; noise scores high.
    double entropyBits = 0.0;
    std::vector<ActiveRun> runs;
    // Requested (pre-master) comparison; valid only if hasRequested.
    bool hasRequested = false;
    std::size_t requestedActive = 0;
    std::size_t suppressed = 0;   // requested > 0 but effective == 0
    std::size_t attenuated = 0;   // 0 < effective < requested
    double meanRequested = 0.0;
    // Fraction of requested energy surviving to effective, 0..1
    // (1 when nothing was requested).
    double masterTransmission = 1.0;
};

struct FrameAnalysis {
    std::uint64_t frame = 0;
    double timeSeconds = 0.0;
    double grandMaster = 1.0;
    bool blackout = false;
    std::vector<UniverseStats> universes;  // sorted by universe id
    std::size_t totalChannels = 0;
    std::size_t totalActive = 0;
    std::size_t totalFull = 0;
    std::size_t totalSuppressed = 0;
    double mean = 0.0;
    std::uint8_t peak = 0;
    bool allZero = true;               // every effective channel is 0
    bool requestedAny = false;         // some requested channel > 0
    // Effective output is dark while a look is requested: blackout engaged
    // or grand master at/near zero. The classic "why is the stage dark?".
    bool darkWhileRequested = false;
    [[nodiscard]] const UniverseStats* universe(int id) const;
    [[nodiscard]] double activeFraction() const {
        return totalChannels ? double(totalActive) / double(totalChannels) : 0.0;
    }
};

[[nodiscard]] UniverseStats analyzeUniverse(
    int universe,
    const std::array<std::uint8_t, core::kChannelsPerUniverse>& effective,
    const std::array<std::uint8_t, core::kChannelsPerUniverse>* requested = nullptr);
[[nodiscard]] FrameAnalysis analyzeFrame(const core::FrameSnapshot& snap);

// ---- frame-to-frame diff -------------------------------------------------
struct ChannelChange {
    int universe = 0;
    int channel = 0;
    std::uint8_t before = 0;
    std::uint8_t after = 0;
    [[nodiscard]] int delta() const { return int(after) - int(before); }
};

struct FrameDiff {
    std::size_t comparedChannels = 0;  // universes present in either frame
    std::size_t changed = 0;
    std::size_t increased = 0;
    std::size_t decreased = 0;
    std::size_t turnedOn = 0;    // 0 -> >0
    std::size_t turnedOff = 0;   // >0 -> 0
    int maxAbsDelta = 0;
    ChannelRef maxDeltaAt{};     // value = after-value at that channel
    double meanAbsDelta = 0.0;   // over compared channels
    double meanAbsDeltaChanged = 0.0;
    // Largest changes first, capped at the caller's limit.
    std::vector<ChannelChange> changes;
    bool truncated = false;      // changes.size() < changed
    [[nodiscard]] double changedFraction() const {
        return comparedChannels ? double(changed) / double(comparedChannels) : 0.0;
    }
};

// Universes missing from one side are treated as all-zero on that side.
[[nodiscard]] FrameDiff diffFrames(const core::FrameSnapshot& before,
                                   const core::FrameSnapshot& after,
                                   std::size_t maxListedChanges = 64);

// ---- longitudinal per-channel activity -----------------------------------
struct ChannelActivity {
    int universe = 0;
    int channel = 0;
    std::uint8_t current = 0;
    std::uint8_t minValue = 0;
    std::uint8_t maxValue = 0;
    double mean = 0.0;
    double variance = 0.0;          // population variance over observations
    std::uint64_t observations = 0;
    std::uint64_t changes = 0;      // observations differing from previous
    std::uint64_t directionReversals = 0;  // sign flips of successive deltas
    std::uint64_t totalAbsDelta = 0;
    double firstSeenSeconds = 0.0;
    double lastChangeSeconds = 0.0;  // == firstSeen if never changed
    [[nodiscard]] double stddev() const;
    [[nodiscard]] double meanAbsDeltaPerChange() const {
        return changes ? double(totalAbsDelta) / double(changes) : 0.0;
    }
    // Reversals per change: near 1 = oscillating (flicker/strobe-like),
    // near 0 = monotonic fades.
    [[nodiscard]] double reversalRate() const {
        return changes > 1 ? double(directionReversals) / double(changes - 1) : 0.0;
    }
};

struct MonitorOptions {
    double stuckSeconds = 30.0;      // non-zero & unchanged this long = stuck
    std::uint64_t flickerMinReversals = 6;
    double flickerMinReversalRate = 0.6;
    double saturationFraction = 0.25;   // full/512 above this warns
    double rapidChangeFraction = 0.5;   // changed fraction above this warns
    std::size_t maxIssuesPerCode = 16;  // cap list spam, count stays honest
};

// Stateful monitor: feed snapshots in time order. Out-of-order snapshots
// (time going backwards) are still analyzed but do not corrupt activity
// timestamps: lastChange never moves backwards.
class DmxMonitor {
public:
    explicit DmxMonitor(MonitorOptions opts = {}) : opts_(opts) {}

    FrameAnalysis observe(const core::FrameSnapshot& snap);
    void reset();

    [[nodiscard]] std::uint64_t framesObserved() const { return frames_; }
    [[nodiscard]] const std::optional<FrameAnalysis>& latest() const { return latest_; }
    [[nodiscard]] const std::optional<FrameDiff>& lastDiff() const { return lastDiff_; }
    [[nodiscard]] std::optional<ChannelActivity> channelStats(int universe,
                                                                int channel) const;
    // Channels with the most total movement (then most changes), descending.
    [[nodiscard]] std::vector<ChannelActivity> topMovers(std::size_t n) const;
    // Non-zero channels unchanged for >= stuckSeconds at `nowSeconds`.
    [[nodiscard]] std::vector<ChannelActivity> stuckChannels(double nowSeconds) const;
    // Channels oscillating per the flicker thresholds in the options.
    [[nodiscard]] std::vector<ChannelActivity> flickeringChannels() const;
    // All current findings: frame-level (dark/saturated/rapid/suppressed)
    // plus stuck/flicker, blocker-first then by universe/channel.
    [[nodiscard]] std::vector<Issue> issues(double nowSeconds) const;
    [[nodiscard]] const MonitorOptions& options() const { return opts_; }

private:
    struct Cell {
        ChannelActivity stats;
        double m2 = 0.0;       // Welford sum of squared deviations
        int lastDeltaSign = 0;
        bool seen = false;
    };
    MonitorOptions opts_;
    std::map<int, std::array<Cell, core::kChannelsPerUniverse>> cells_;
    std::optional<core::FrameSnapshot> prev_;
    std::optional<FrameAnalysis> latest_;
    std::optional<FrameDiff> lastDiff_;
    std::uint64_t frames_ = 0;
};

}  // namespace lumen::diag2

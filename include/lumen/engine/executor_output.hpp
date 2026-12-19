#pragma once

#include <optional>

#include "lumen/core/fixture.hpp"
#include "lumen/playback2/playback2.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <span>
#include <utility>
#include <vector>

namespace lumen::engine {

// Renders arbitrated playback into deterministic virtual DMX frames.
// Standalone layer order: defaults < executor arbitration (HTP/LTP and
// priority) < programmer LTP < group masters < grand master/blackout.
// Demo mode only: this class has no transmission path. It uses the supplied
// virtual clock. Embedding layer mode omits defaults, programmer values,
// grand master and blackout so the embedding engine can own those layers.
class ExecutorOutput {
public:
    struct AttrValue {
        int fixtureId = 0;
        std::string attribute;
        double value = 0.0;
    };

    struct SlotIdentity {
        int fixtureId = 0;
        std::string attribute;
        playback2::AttrClass cls = playback2::AttrClass::Other;
    };

    struct OutputFrame {
        double time = 0.0;
        std::map<int, std::array<std::uint8_t, 512>> requested;
        std::map<int, std::array<std::uint8_t, 512>> effective;

        std::uint8_t channel(int universe, int ch1to512) const;
        std::uint8_t requestedChannel(int universe, int ch1to512) const;
        int activeChannels() const;
    };

    ExecutorOutput() = default;

    core::PatchManager& patch() { return patch_; }
    const core::PatchManager& patch() const { return patch_; }
    playback2::PlaybackEngine& playback() { return playback_; }
    const playback2::PlaybackEngine& playback() const { return playback_; }

    // Call after patch changes. ParamIds are stable until the next rebuild.
    // Stored cue values and in-flight executor transitions are remapped by
    // fixture and attribute.
    playback2::Status rebuild();

    // Read the identity of a slot by its current zero-based output index.
    bool slotIdentity(std::size_t index, SlotIdentity& out) const;

    playback2::Status makeValues(const std::vector<AttrValue>& values,
                                playback2::ValueMap& out) const;

    playback2::Status storeCue(int sequenceId, double cueNumber,
                               std::string name,
                               const std::vector<AttrValue>& values,
                               double fadeIn);
    playback2::Status storeCue(int sequenceId, double cueNumber,
                               std::string name,
                               const std::vector<AttrValue>& values,
                               playback2::CueTiming timing);
    playback2::Status assignExecutor(int page, int slot, int sequenceId,
                                     std::string name, int priority);
    playback2::Status assignExecutorConfig(playback2::ExecutorConfig config);
    [[nodiscard]] std::vector<playback2::ExecutorView> executorViews(
        double now) const;
    [[nodiscard]] std::optional<playback2::ExecutorView> executorView(
        int page, int slot, double now) const;

    playback2::Status setProgrammer(int fixtureId,
                                    const std::string& attribute, double v01);
    playback2::Status releaseProgrammer(int fixtureId,
                                        const std::string& attribute);
    void clearProgrammer();
    std::size_t programmerCount() const;
    playback2::Status storeProgrammerAsCue(int sequenceId, double cueNumber,
                                           std::string name, double fadeIn);

    void setGrandMaster(double v01);
    double grandMaster() const;
    void setBlackout(bool enabled, double now, double fadeSeconds = 0.0);
    bool blackout() const;

    playback2::Status setGroupMaster(int groupId, double v01);
    playback2::Status setGroupPositionMaster(int groupId, double v01);
    double groupMaster(int groupId) const;
    double groupPositionMaster(int groupId) const;

    // ---- persistence (show file) ----
    // Versioned text codec for the whole executor layer: pages (incl.
    // current page), sequences/cues/timing/chase, executor configs,
    // faders, on-state + current cue, global rate and group masters.
    // Cue values are stored by fixtureId+attribute identity, NOT by
    // slot index, so a patch reorder between save and load cannot
    // silently retarget values. On load, values whose fixture/attribute
    // no longer exists are dropped and counted in *droppedValues (when
    // non-null); group masters for unknown groups are dropped the same
    // way. Deserialize is atomic: on error nothing changes. Blackout
    // and flash/swap holds are never persisted (momentary/safety state).
    [[nodiscard]] std::string serializeState() const;
    playback2::Status deserializeState(const std::string& text,
                                       int* droppedValues = nullptr);

    OutputFrame render(double now);
    double slotValue01(int fixtureId, const std::string& attribute,
                       double now, bool effective = true);
    std::string explain(int fixtureId, const std::string& attribute,
                        double now) const;

    // Counts assigned executors, including those currently Off.
    std::size_t executorCount() const;
    // Counts executors whose state is not Off, including Releasing.
    std::size_t activeExecutorCount(double now) const;

    // Returns only arbitrated playback values, with group masters applied.
    // Defaults, programmer values, this bridge's grand master and blackout are
    // omitted so an embedding engine can own those layers. The playback
    // engine's grand master is set to 1 and its blackout is cleared before
    // evaluation. A GrandMaster-mode fader does not drive the embedding
    // engine's grand master. Calling this method changes playback master state;
    // standalone render(), slotValue01() and explain() are unchanged if layer
    // mode is never used.
    // Both spans must have slotCount() entries. On mismatch, present is zeroed
    // as far as possible and 0 is returned. Values and presence are indexed by
    // the current zero-based slot order.
    std::size_t evaluateExecutorLayer(double now, std::span<double> values,
                                      std::span<char> present);

    std::size_t slotCount() const;
    std::size_t universeCount() const;
    std::vector<std::string> validate() const;

private:
    struct Slot {
        int fixtureId = 0;
        std::string attribute;
        playback2::AttrClass cls = playback2::AttrClass::Other;
        int universe = 0;
        int channel = 0; // 1-based start
        int bits = 0;
        double defaultValue = 0.0;
        bool masterScaled = false;
    };

    int findSlotIndex(int fixtureId, const std::string& attribute) const;
    double blackoutLevel(double now) const;
    double intensityGroupFactor(int fixtureId) const;
    double positionGroupFactor(int fixtureId) const;
    void computeValues(double now, std::vector<double>& requested01,
                       std::vector<double>& effective01);

    core::PatchManager patch_;
    playback2::PlaybackEngine playback_;
    std::vector<Slot> slots_;
    std::map<playback2::ParamId, double> programmer_;
    std::map<int, double> groupMasters_;
    std::map<int, double> groupPositionMasters_;
    double grandMaster_ = 1.0;
    double blackoutStartLevel_ = 0.0;
    double blackoutStartTime_ = 0.0;
    double blackoutFadeSeconds_ = 0.0;
    bool blackoutTarget_ = false;
};

} // namespace lumen::engine

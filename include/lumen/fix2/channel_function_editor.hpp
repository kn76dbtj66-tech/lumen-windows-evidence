#pragma once
// Channel-function editor model: the DMX ranges ("capabilities") of one
// channel. Pure model (no UI): CRUD, split/merge, resize policies,
// coverage/gap/overlap analysis, physical-value interpolation, presets,
// validation, undo/redo. Operates on lumen::fixtures::Channel.
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "lumen/fix2/common.hpp"
#include "lumen/fixtures/fixture.hpp"

namespace lumen::fix2 {

using fixtures::Channel;
using fixtures::ChannelFunction;

struct Coverage {
    int coveredValues = 0;                 // distinct DMX values covered, 0..256
    double percent = 0.0;                  // coveredValues / 256 * 100
    std::vector<std::pair<int, int>> gaps;     // inclusive uncovered ranges
    std::vector<std::pair<int, int>> overlaps; // inclusive multiply-covered ranges
    [[nodiscard]] bool full() const { return coveredValues == 256; }
    [[nodiscard]] bool clean() const { return gaps.empty() && overlaps.empty(); }
};

// Physical quantities interpolated inside the function active at a DMX value.
// A field is present only when the function declares both endpoints.
struct PhysicalValue {
    std::optional<double> angleDeg;
    std::optional<double> speedHz;
    std::optional<double> brightnessPct;
    std::optional<double> colorTemperatureK;
    std::optional<double> distanceM;
};

[[nodiscard]] Coverage coverageOf(const std::vector<ChannelFunction>& fns);
[[nodiscard]] Issues validateFunctions(const std::vector<ChannelFunction>& fns,
                                       const std::string& path = "functions");
// "ColorIntensity Red 0-255", "WheelSlot Gobo #3 32-63", "ShutterStrobe Open 16-255"
[[nodiscard]] std::string describeFunction(const ChannelFunction& fn);
// Linear interpolation of the declared physical endpoints at `dmx`
// (clamped into the function's range). nullopt fields when undeclared.
[[nodiscard]] PhysicalValue physicalAt(const ChannelFunction& fn, int dmx);

enum class ResizePolicy {
    RejectOverlap,      // fail if the new range overlaps a neighbour
    ClampToNeighbours,  // shrink the new range to fit between neighbours
    PushNeighbours,     // trim neighbours so the new range fits exactly
};

class ChannelFunctionEditor {
public:
    explicit ChannelFunctionEditor(Channel channel);

    [[nodiscard]] const Channel& channel() const { return channel_; }
    [[nodiscard]] const std::vector<ChannelFunction>& functions() const {
        return channel_.functions;
    }
    [[nodiscard]] std::size_t size() const { return channel_.functions.size(); }
    [[nodiscard]] bool dirty() const { return dirty_; }
    void markSaved() { dirty_ = false; }

    // Generic undoable edit (also the AI-apply path: validated by caller,
    // always one labelled checkpoint). Returns false only if fn is empty.
    bool apply(const std::string& label, const std::function<void(Channel&)>& fn);

    // CRUD. index == size() appends; index > size() fails. All validate the
    // incoming function's range bounds (0<=lo<=hi<=255) and non-empty type.
    bool addFunction(ChannelFunction fn, std::size_t index, std::string* error = nullptr);
    bool addFunction(ChannelFunction fn, std::string* error = nullptr) {
        return addFunction(std::move(fn), size(), error);
    }
    bool updateFunction(std::size_t index, ChannelFunction fn, std::string* error = nullptr);
    bool removeFunction(std::size_t index);
    // Duplicate inserts a copy right after the original (ranges overlap until
    // the operator resizes — coverage()/validate() surface that immediately).
    bool duplicateFunction(std::size_t index);
    bool moveFunction(std::size_t from, std::size_t to);
    bool replaceAll(std::vector<ChannelFunction> fns, const std::string& label = "Replace functions",
                    std::string* error = nullptr);
    void clearFunctions();

    // Split function `index` at DMX value `at`: left keeps [lo,at-1], the new
    // right half (same type/fields) takes [at,hi]. `at` must be lo<at<=hi.
    bool splitFunction(std::size_t index, int at, std::string* error = nullptr);
    // Merge functions index and index+1: same type/color/wheel and contiguous
    // ranges (in either order). Physical endpoints span both halves.
    bool mergeAdjacent(std::size_t index, std::string* error = nullptr);
    bool resizeFunction(std::size_t index, int lo, int hi,
                        ResizePolicy policy = ResizePolicy::RejectOverlap,
                        std::string* error = nullptr);

    void sortByRange();
    // Clamp ranges into 0..255, drop inverted/empty, sort, trim overlaps
    // (earlier function wins). Optionally fill gaps with NoFunction ranges.
    // Returns human-readable list of fixes applied (empty = already clean).
    std::vector<std::string> normalize(bool fillGapsWithNoFunction = false);

    [[nodiscard]] Coverage coverage() const { return coverageOf(channel_.functions); }
    [[nodiscard]] std::optional<std::size_t> functionAt(int dmx) const;
    [[nodiscard]] std::optional<PhysicalValue> physicalAt(int dmx) const;
    [[nodiscard]] std::string labelAt(int dmx) const; // describeFunction or ""
    [[nodiscard]] Issues validate() const;
    [[nodiscard]] std::vector<std::size_t> search(const std::string& query) const;

    bool undo();
    bool redo();
    [[nodiscard]] bool canUndo() const { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const { return !redo_.empty(); }
    [[nodiscard]] std::string lastLabel() const { return lastLabel_; }

    // ---- presets (original, generic industry semantics) ----
    static ChannelFunction makeIntensity(int lo = 0, int hi = 255);
    static ChannelFunction makeColor(const std::string& color, int lo = 0, int hi = 255);
    static ChannelFunction makePan(double rangeDeg = 540.0, int lo = 0, int hi = 255);
    static ChannelFunction makeTilt(double rangeDeg = 270.0, int lo = 0, int hi = 255);
    static ChannelFunction makeZoom(double minDeg = 8.0, double maxDeg = 40.0);
    static ChannelFunction makeFocus();
    static ChannelFunction makeStrobeSpeed(double maxHz = 20.0, int lo = 0, int hi = 255);
    static ChannelFunction makeNoFunction(int lo, int hi);
    // Closed [0,15] / Open [16,239] / Strobe [240,255] style shutter set.
    static std::vector<ChannelFunction> makeShutterSet();
    // Equal partition of [lo,hi] into named wheel slots (slotNumber 1..N).
    static std::vector<ChannelFunction> makeWheelSlots(const std::string& wheel,
                                                       const std::vector<std::string>& slotNames,
                                                       int lo = 0, int hi = 255);

private:
    void checkpoint(const std::string& label);
    Channel channel_;
    std::vector<Channel> undo_, redo_;
    std::string lastLabel_;
    bool dirty_ = false;
    static constexpr std::size_t kMaxUndo = 100;
};

} // namespace lumen::fix2

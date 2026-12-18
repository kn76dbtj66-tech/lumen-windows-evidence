#pragma once
// LUMEN surface2 -- context-aware console mapping (depth over surface::SurfaceMapper).
//
// Adds what a real desk needs beyond one binding per slot: operator contexts
// (Live/Programmer/Playback/Setup/Blind), priorities, value ranges, deadband,
// smoothing, touch gating, encoder fine/coarse, button gestures (debounce,
// long-press, double-tap), profile merge/diff/coverage and learn inference.
// Pure model: consumes ControlEvents, emits MappedActions; executing them is
// the host's job. Caller-supplied clock, no threads, no hardware.
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "lumen/surface/mapping.hpp"
#include "lumen/surface/surface.hpp"
#include "lumen/surface2/layout.hpp"

namespace lumen::surface2 {

enum class ConsoleContext : std::uint8_t {
    Live = 0, Programmer = 1, Playback = 2, Setup = 3, Blind = 4,
};
[[nodiscard]] const char* contextName(ConsoleContext c);
[[nodiscard]] std::optional<ConsoleContext> contextFromName(const std::string& name);
inline constexpr std::uint32_t kAllContexts = 0x1Fu;
[[nodiscard]] std::uint32_t contextBit(ConsoleContext c);

enum class Gesture : std::uint8_t {
    None = 0, Press, Release, LongPress, DoubleTap, EncoderTurn, FaderMove,
};
[[nodiscard]] const char* gestureName(Gesture g);

struct ExtendedBinding {
    surface::Binding base;
    std::uint32_t contexts = kAllContexts;  // bitmask of ConsoleContext
    int priority = 0;            // higher wins when contexts overlap a slot
    double minValue = 0.0;       // output range for faders/encoders
    double maxValue = 1.0;
    double deadband = 0.0;       // fader moves smaller than this are noise
    double smoothing = 0.0;      // 0 = raw, ->1 = heavy exponential smoothing
    bool requireTouch = false;   // ignore fader moves without touch sense
    bool fineWhenPushed = true;  // encoder push held -> step / 10
    int debounceMs = 12;         // button contact bounce window
    int longPressMs = 0;         // 0 = long-press gesture disabled
    int doubleTapMs = 0;         // 0 = double-tap gesture disabled
    std::string label;           // scribble-strip / UI label
    bool operator==(const ExtendedBinding&) const = default;
    [[nodiscard]] bool activeIn(ConsoleContext c) const {
        return (contexts & contextBit(c)) != 0;
    }
};

struct RoutedAction {
    surface::MappedAction action;
    Gesture gesture = Gesture::None;
    ConsoleContext context = ConsoleContext::Live;
    std::string label;
};

struct ProfileIssue {
    std::string code;
    Severity severity = Severity::Warning;
    std::string message;
    ControlId controlId = surface::kInvalidControl;
};
[[nodiscard]] bool hasProfileErrors(const std::vector<ProfileIssue>& issues);

class MappingProfile {
public:
    std::string name = "Untitled";
    std::string author;
    std::vector<ExtendedBinding> bindings;

    // Same control+bank+shift with overlapping contexts and equal priority
    // is a conflict; different priority is an intentional override.
    [[nodiscard]] std::vector<ProfileIssue> validate(
        const SurfaceDescriptor* descriptor = nullptr) const;
    [[nodiscard]] std::vector<ControlId> unboundInputs(
        const SurfaceDescriptor& descriptor, ConsoleContext ctx) const;
    [[nodiscard]] double coverage(const SurfaceDescriptor& descriptor,
                                  ConsoleContext ctx) const;  // 0..1 of inputs bound

    enum class MergePolicy { KeepExisting, ReplaceConflicting, KeepHigherPriority };
    struct MergeResult { int added = 0; int replaced = 0; int skipped = 0; };
    MergeResult merge(const MappingProfile& other, MergePolicy policy);

    struct Diff {
        std::vector<std::string> added;    // "control target context" summaries
        std::vector<std::string> removed;
        std::vector<std::string> changed;
        [[nodiscard]] bool empty() const {
            return added.empty() && removed.empty() && changed.empty();
        }
    };
    [[nodiscard]] Diff diff(const MappingProfile& other) const;

    // Text persistence, all-or-nothing load:
    //   # LUMEN surface profile v2
    //   profile <name>
    //   bind <id> <target> [bank=N] [shift] [ctx=live,programmer] [prio=N]
    //        [range=min..max] [dead=0.002] [smooth=0.3] [touch] [label=text]
    //        [curve=name] [invert] [takeover=name] [step=0.01]
    //        [long=600] [double=350] [debounce=12]
    [[nodiscard]] std::string serialize() const;
    bool deserialize(const std::string& text, std::string* error = nullptr);

    // Project down to the v1 mapper for a context (highest priority wins).
    [[nodiscard]] surface::SurfaceMapper toSurfaceMapper(ConsoleContext ctx) const;
};

// Factory profiles for a descriptor (role-driven, works for every model).
[[nodiscard]] MappingProfile liveProfile(const SurfaceDescriptor& d);
[[nodiscard]] MappingProfile programmerProfile(const SurfaceDescriptor& d);
[[nodiscard]] MappingProfile playbackProfile(const SurfaceDescriptor& d);

// Learn-mode inference: what a touched control most plausibly should drive.
[[nodiscard]] std::optional<ExtendedBinding> suggestBinding(
    const surface::ControlEvent& e, const SurfaceDescriptor& d, int bank = 0);
[[nodiscard]] std::string explainBinding(const ExtendedBinding& b);

// ---------------------------------------------------------------------------
// Event router: profile + context/bank/shift state + gesture/shaping state.
// ---------------------------------------------------------------------------
class MappingRouter {
public:
    void setProfile(MappingProfile profile);
    [[nodiscard]] const MappingProfile& profile() const { return profile_; }
    void setContext(ConsoleContext c) { context_ = c; }
    [[nodiscard]] ConsoleContext context() const { return context_; }
    void setBank(int bank) { bank_ = bank < 0 ? 0 : bank; }
    [[nodiscard]] int bank() const { return bank_; }
    void setShift(bool on) { shift_ = on; }
    [[nodiscard]] bool shift() const { return shift_; }

    // Host value for takeover re-arming (bank change / cue recall).
    void setHostValue(const surface::Target& t, double value01);
    [[nodiscard]] const ExtendedBinding* bindingFor(ControlId id) const;

    std::vector<RoutedAction> process(const surface::ControlEvent& e,
                                      std::uint64_t nowMs, double dtMs = 0.0);
    // Time-driven gestures (long-press) fire from tick(), never from a thread.
    std::vector<RoutedAction> tick(std::uint64_t nowMs);
    void reset();

    struct Stats {
        std::uint64_t events = 0, actions = 0, debounced = 0,
                      deadbandDropped = 0, touchGated = 0, unbound = 0;
    };
    [[nodiscard]] const Stats& stats() const { return stats_; }

private:
    struct ControlState {
        bool pressed = false;
        bool touching = false;
        bool encoderPushed = false;
        std::uint64_t pressStartMs = 0;
        std::uint64_t lastReleaseMs = 0;
        std::uint64_t lastEdgeMs = 0;
        bool longPressFired = false;
        bool haveValue = false;
        double smoothed = 0.0;
        double lastEmitted = 0.0;
        surface::Takeover takeover;
    };
    MappingProfile profile_;
    ConsoleContext context_ = ConsoleContext::Live;
    int bank_ = 0;
    bool shift_ = false;
    std::map<ControlId, ControlState> state_;
    std::map<surface::Target, double> hostValues_;
    Stats stats_;
};

}  // namespace lumen::surface2

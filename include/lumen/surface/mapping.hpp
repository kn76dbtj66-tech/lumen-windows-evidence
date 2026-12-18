#pragma once
// LUMEN surface mapping: binds physical controls to console targets
// (executor faders/GO/FLASH, grand master, blackout, programmer attributes,
// pages), per bank and shift layer, with curves, invert, encoder step /
// acceleration and fader takeover — and generates the feedback (motor, LED,
// ring, scribble display) that keeps the surface in sync with the host.
//
// The mapper is transport- and UI-independent: it consumes ControlEvents and
// emits MappedActions + FeedbackCommands. Executing an action on the console
// is the host's job, so mapping can be unit-tested and previewed (AI hooks:
// read/suggest/preview) without touching show state.
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "lumen/surface/surface.hpp"

namespace lumen::surface {

enum class TargetKind : std::uint8_t {
    ExecutorFader = 1,   // index = executor number (1-based)
    ExecutorGo = 2,
    ExecutorFlash = 3,
    ExecutorSelect = 4,
    GrandMaster = 5,
    Blackout = 6,
    AttributeEncoder = 7, // attribute = e.g. "PAN", "DIMMER"
    CueGo = 8,
    CueBack = 9,
    PageNext = 10,
    PagePrev = 11,
    ProgrammerClear = 12,
    Custom = 13,          // attribute = free-form host action name
};
[[nodiscard]] const char* targetKindName(TargetKind k);

struct Target {
    TargetKind kind = TargetKind::Custom;
    int index = 0;            // executor number where applicable
    std::string attribute;    // attribute / custom action name
    bool operator==(const Target&) const = default;
    bool operator<(const Target& o) const;  // for map keys
    // Canonical text form, e.g. "executor.fader.3", "grandmaster",
    // "attribute.PAN", "custom.my_macro". Round-trips through parse().
    [[nodiscard]] std::string toString() const;
    [[nodiscard]] static std::optional<Target> parse(const std::string& text);
};

struct Binding {
    ControlId controlId = kInvalidControl;
    Target target;
    int bank = -1;                 // -1 = all banks
    bool shift = false;            // shift-layer binding
    Curve curve = Curve::Linear;   // faders / touch strips
    bool invert = false;
    TakeoverMode takeover = TakeoverMode::Pickup;
    double encoderStep = 0.01;     // value change per detent (encoders/jog)
    bool operator==(const Binding&) const = default;
};

struct MappedAction {
    Target target;
    ControlId controlId = kInvalidControl;
    double value01 = 0.0;   // absolute value (faders, buttons as 0/1)
    double delta = 0.0;     // relative change (encoders/jog, isDelta)
    bool pressed = false;   // button / flash state
    bool isDelta = false;
};

class SurfaceMapper {
public:
    // Bind a control. A second binding for the same control+bank+shift is a
    // conflict: rejected unless replace=true. Returns false on conflict or
    // an invalid control id.
    bool bind(Binding b, bool replace = false);
    bool unbind(ControlId id, int bank = -1, bool shift = false);
    [[nodiscard]] const std::vector<Binding>& bindings() const { return bindings_; }
    [[nodiscard]] const Binding* bindingFor(ControlId id) const;  // current bank/shift
    [[nodiscard]] std::vector<Binding> bindingsForTarget(const Target& t) const;
    // Human-readable conflicts (same slot bound twice, duplicate target on
    // momentary buttons is allowed and not reported).
    [[nodiscard]] std::vector<std::string> conflicts() const;

    void setBank(int bank) { bank_ = bank < 0 ? 0 : bank; }
    [[nodiscard]] int bank() const { return bank_; }
    void setShift(bool on) { shift_ = on; }
    [[nodiscard]] bool shift() const { return shift_; }

    // Host-side value of a target (executor level, grand master...). Drives
    // fader takeover re-arming and feedback generation.
    void setHostValue(const Target& t, double value01);
    [[nodiscard]] std::optional<double> hostValue(const Target& t) const;

    // Translate one surface event into zero or more host actions.
    // dtMs feeds encoder acceleration (time since previous turn).
    [[nodiscard]] std::vector<MappedAction> process(const ControlEvent& e,
                                                    double dtMs = 0.0);

    // Learn mode: the next input event binds its control to `target`
    // (in the current bank/shift layer) instead of producing an action.
    void startLearn(Target target) { learnTarget_ = std::move(target); }
    [[nodiscard]] bool learning() const { return learnTarget_.has_value(); }
    void cancelLearn() { learnTarget_.reset(); }

    // Feedback that mirrors host state onto every control bound to `target`:
    // motor move for motor faders, ring fill for encoders, LED for buttons,
    // scribble text when a label is given (strip display index = executor).
    [[nodiscard]] std::vector<FeedbackCommand> feedbackFor(
        const Target& t, double value01, const std::string& label = "") const;
    // Full feedback snapshot for every known host value (bank change, connect).
    [[nodiscard]] std::vector<FeedbackCommand> feedbackSnapshot() const;

    // Line-based persistence (one binding per line, '#' comments):
    //   bind <controlId> <target> [bank=N] [shift] [curve=name] [invert]
    //        [takeover=name] [step=0.01]
    [[nodiscard]] std::string serialize() const;
    bool deserialize(const std::string& text, std::string* error = nullptr);

private:
    struct SlotKey {
        ControlId id; int bank; bool shift;
        bool operator<(const SlotKey& o) const {
            if (id != o.id) return id < o.id;
            if (bank != o.bank) return bank < o.bank;
            return shift < o.shift;
        }
    };
    const Binding* findBinding(ControlId id) const;
    std::vector<Binding> bindings_;
    std::map<Target, double> hostValues_;
    std::map<SlotKey, Takeover> takeovers_;
    std::optional<Target> learnTarget_;
    int bank_ = 0;
    bool shift_ = false;
};

// Sensible factory mapping for the reference console layout: executor
// faders/GO/FLASH 1..8 (bank-aware: bank b -> executors b*8+1..b*8+8 for
// banks 0..3), grand master, blackout, transport, page keys, clear, and
// encoders 1..8 on DIMMER/PAN/TILT/ZOOM/FOCUS/IRIS/COLORWHEEL/GOBO.
[[nodiscard]] SurfaceMapper defaultMapper(const SurfaceDescriptor& descriptor);

}  // namespace lumen::surface

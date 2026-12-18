#pragma once
// LUMEN control-surface abstraction: the hardware-independent model of a
// physical LUMEN console (encoders, faders, motorised faders, buttons,
// displays, LED rings) plus the events it emits and the feedback it accepts.
//
// SAFETY (AGENTS.md / SAFETY.md): demo mode. This slice is a model, a wire
// codec and a simulator. There is no USB, HID, socket or hardware access
// anywhere in lumen::surface; transports are in-memory byte sinks. A real
// surface link is future work gated on Antonio's explicit decision.
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::surface {

using Bytes = std::vector<std::uint8_t>;
using ControlId = std::uint16_t;
inline constexpr ControlId kInvalidControl = 0;

[[nodiscard]] double clamp01(double v);

// ---------------------------------------------------------------------------
// Controls
// ---------------------------------------------------------------------------
enum class ControlKind : std::uint8_t {
    Encoder = 1,     // endless rotary, detents, optional push
    Fader = 2,       // linear, absolute position
    MotorFader = 3,  // linear + motor + touch sense
    Button = 4,      // momentary / toggle, optional LED
    Display = 5,     // text/graphic strip or main display (feedback only)
    Led = 6,         // standalone indicator (feedback only)
    TouchStrip = 7,  // absolute touch ribbon
    JogWheel = 8,    // large endless wheel, fine detents
};
[[nodiscard]] const char* controlKindName(ControlKind k);
[[nodiscard]] bool isInputKind(ControlKind k);    // can emit events
[[nodiscard]] bool isFeedbackKind(ControlKind k); // accepts feedback

enum class ButtonBehavior : std::uint8_t { Momentary = 0, Toggle = 1, Latching = 2 };

struct ControlDescriptor {
    ControlId id = kInvalidControl;
    ControlKind kind = ControlKind::Button;
    std::string name;        // e.g. "Fader 1", "Encoder 3", "GO"
    int index = 0;           // 1-based position within its group (0 = n/a)
    int bank = -1;           // -1 = present in every bank/page
    bool hasPush = false;    // encoder push switch
    bool hasTouch = false;   // fader/encoder touch sense
    bool hasLed = false;
    bool hasRing = false;    // LED ring around an encoder
    bool motorized = false;
    ButtonBehavior buttonBehavior = ButtonBehavior::Momentary;
    int resolutionBits = 10; // fader/encoder ADC or detent resolution
    int detentsPerRev = 0;   // encoders/jog (0 = n/a)
    int displayCols = 0;     // displays: character columns
    int displayRows = 0;     // displays: character rows
    bool operator==(const ControlDescriptor&) const = default;
};

struct SurfaceCapabilities {
    bool usbHid = true;
    bool ethernet = false;
    bool motorFaders = false;
    bool displays = false;
    bool ledRings = false;
    bool touchSense = false;
    bool backlightRgb = false;
    int maxBanks = 1;
    bool operator==(const SurfaceCapabilities&) const = default;
};

// A whole surface: identity + capability flags + every control it exposes.
// The descriptor is what a future physical console reports at handshake, what
// the mapper binds against, and what the simulator instantiates.
struct SurfaceDescriptor {
    std::string vendor = "LUMEN";
    std::string model;          // e.g. "LUMEN One"
    std::string serial;
    std::string firmware;       // e.g. "1.0.0"
    std::uint16_t vid = 0;      // USB vendor id (0 until assigned)
    std::uint16_t pid = 0;      // USB product id
    SurfaceCapabilities capabilities;
    std::vector<ControlDescriptor> controls;

    [[nodiscard]] const ControlDescriptor* find(ControlId id) const;
    [[nodiscard]] std::vector<ControlDescriptor> byKind(ControlKind k) const;
    [[nodiscard]] std::size_t countKind(ControlKind k) const;
    // Unique non-zero ids, sane per-kind fields, capability flags consistent
    // with the control list. Returns false + reason on the first problem.
    [[nodiscard]] bool validate(std::string* error = nullptr) const;
    bool operator==(const SurfaceDescriptor&) const = default;
};

// Reference layout of the future physical console: 8 motorised executor
// faders + grand-master motor fader, 8 push encoders with LED rings and
// scribble-strip displays, per-executor GO/FLASH buttons, transport cluster,
// jog wheel and a main display. Also the simulator's default surface.
[[nodiscard]] SurfaceDescriptor defaultConsoleDescriptor();

// Well-known control ids of the reference layout (see defaultConsoleDescriptor).
namespace ids {
inline constexpr ControlId kExecutorFaderFirst = 101;  // 101..108
inline constexpr ControlId kGrandMasterFader = 109;
inline constexpr ControlId kEncoderFirst = 201;        // 201..208
inline constexpr ControlId kExecutorGoFirst = 301;     // 301..308
inline constexpr ControlId kExecutorFlashFirst = 311;  // 311..318
inline constexpr ControlId kGo = 401;
inline constexpr ControlId kBack = 402;
inline constexpr ControlId kPause = 403;
inline constexpr ControlId kBlackout = 404;
inline constexpr ControlId kPagePrev = 405;
inline constexpr ControlId kPageNext = 406;
inline constexpr ControlId kClear = 407;
inline constexpr ControlId kShift = 408;
inline constexpr ControlId kJogWheel = 501;
inline constexpr ControlId kMainDisplay = 601;
inline constexpr ControlId kStripDisplayFirst = 611;   // 611..618
}  // namespace ids

// ---------------------------------------------------------------------------
// Events (surface -> host) and feedback (host -> surface)
// ---------------------------------------------------------------------------
enum class EventKind : std::uint8_t {
    EncoderTurn = 1,   // delta = signed detents
    EncoderPush = 2,   // pressed
    FaderMove = 3,     // value01 = absolute position
    FaderTouch = 4,    // pressed = touching
    ButtonPress = 5,
    ButtonRelease = 6,
    JogTurn = 7,       // delta = signed detents
    TouchStripMove = 8 // value01 = absolute position
};
[[nodiscard]] const char* eventKindName(EventKind k);

struct ControlEvent {
    ControlId controlId = kInvalidControl;
    EventKind kind = EventKind::ButtonPress;
    std::int32_t delta = 0;      // encoder/jog detents (signed)
    double value01 = 0.0;        // fader/touch-strip absolute position
    bool pressed = false;        // push / touch state
    std::uint64_t timestampUs = 0;
    bool operator==(const ControlEvent&) const = default;
};

enum class FeedbackKind : std::uint8_t {
    LedSet = 1,       // on + RGB colour
    LedRingSet = 2,   // value01 = ring fill 0..1
    DisplayText = 3,  // text on `line`
    DisplayClear = 4,
    MotorMove = 5,    // value01 = target fader position
    BacklightSet = 6, // value01 = brightness, RGB colour
};
[[nodiscard]] const char* feedbackKindName(FeedbackKind k);

struct FeedbackCommand {
    ControlId controlId = kInvalidControl;
    FeedbackKind kind = FeedbackKind::LedSet;
    double value01 = 0.0;
    bool on = false;
    std::uint8_t red = 0, green = 0, blue = 0;
    int line = 0;
    std::string text;
    bool operator==(const FeedbackCommand&) const = default;

    static FeedbackCommand led(ControlId id, bool on,
                               std::uint8_t r = 255, std::uint8_t g = 255,
                               std::uint8_t b = 255);
    static FeedbackCommand ring(ControlId id, double value01);
    static FeedbackCommand display(ControlId id, std::string text, int line = 0);
    static FeedbackCommand motor(ControlId id, double value01);
};

// ---------------------------------------------------------------------------
// Value shaping shared by mapper / MIDI / OSC layers
// ---------------------------------------------------------------------------
enum class Curve : std::uint8_t { Linear = 0, Audio = 1, Logarithmic = 2, SCurve = 3 };
[[nodiscard]] const char* curveName(Curve c);
[[nodiscard]] std::optional<Curve> curveFromName(const std::string& name);
// Maps 0..1 -> 0..1 through the curve (endpoints pinned, monotonic).
[[nodiscard]] double applyCurve(Curve c, double v01);

// Encoder acceleration: slow turns stay 1 detent = 1 step, fast spins scale
// up so a flick crosses the range. dtMs = time since the previous detent
// batch (<=0 = unknown -> no acceleration).
[[nodiscard]] double encoderAcceleration(std::int32_t delta, double dtMs);

// Fader takeover when the physical position and the host value disagree
// (bank change, cue recall): Jump applies immediately, Pickup waits until
// the fader crosses the host value, Scale rescales the remaining travel.
enum class TakeoverMode : std::uint8_t { Jump = 0, Pickup = 1, Scale = 2 };
[[nodiscard]] const char* takeoverName(TakeoverMode m);
[[nodiscard]] std::optional<TakeoverMode> takeoverFromName(const std::string& name);

class Takeover {
public:
    explicit Takeover(TakeoverMode mode = TakeoverMode::Pickup) : mode_(mode) {}
    void setMode(TakeoverMode m) { mode_ = m; }
    [[nodiscard]] TakeoverMode mode() const { return mode_; }
    // Host value changed externally (bank/cue): re-arm pickup/scale.
    void hostValueChanged(double host01);
    // Feed a physical position; returns the value to apply, or nullopt while
    // a pickup fader has not yet caught the host value.
    [[nodiscard]] std::optional<double> update(double physical01);
    [[nodiscard]] bool engaged() const { return engaged_; }
    void reset() { engaged_ = true; }
private:
    TakeoverMode mode_;
    bool engaged_ = true;
    double host_ = 0.0;
    double anchorPhysical_ = 0.0; // scale mode: physical pos when re-armed
    double anchorHost_ = 0.0;
    double lastPhysical_ = 0.0;
    bool haveLast_ = false;
};

}  // namespace lumen::surface

#pragma once
// MIDI / OSC surface mapping: lets generic MIDI controllers and OSC apps
// (touch surfaces, show-control software) drive LUMEN as if they were a
// LUMEN console, and sends feedback (LEDs, motorised faders) back.
//
// Built on the existing lumen::show MIDI/OSC codecs — this layer only
// translates between wire messages and surface ControlEvents /
// FeedbackCommands, so one SurfaceMapper serves every surface kind.
// Encode/decode only: no MIDI ports, no sockets (demo mode, SAFETY.md).
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lumen/show/protocols.hpp"
#include "lumen/surface/surface.hpp"

namespace lumen::surface {

// ---------------------------------------------------------------------------
// MIDI
// ---------------------------------------------------------------------------
enum class MidiControlKind : std::uint8_t {
    NoteButton = 1,    // note on/off -> press/release, LED = note velocity
    CcAbsolute = 2,    // CC 0..127 -> fader position (7-bit)
    CcRelative = 3,    // CC relative encoder (see RelativeMode)
    PitchBendFader = 4 // pitch bend 0..16383 -> fader position (14-bit)
};
enum class RelativeMode : std::uint8_t {
    TwosComplement = 0, // 1..63 = +n, 65..127 = -(128-n)  (most encoders)
    BinaryOffset = 1,   // 64 = 0, value-64 = delta
    SignMagnitude = 2,  // bit6 = sign, low 6 bits = magnitude
};
[[nodiscard]] std::int32_t decodeRelativeCc(int value, RelativeMode mode);
[[nodiscard]] int encodeRelativeCc(std::int32_t delta, RelativeMode mode);

struct MidiSurfaceBinding {
    ControlId controlId = kInvalidControl;
    MidiControlKind kind = MidiControlKind::CcAbsolute;
    int channel = 1;      // 1..16
    int number = 0;       // note / CC number (unused for pitch bend)
    RelativeMode relativeMode = RelativeMode::TwosComplement;
    bool ledFeedback = true;
    bool operator==(const MidiSurfaceBinding&) const = default;
};

class MidiSurfaceMap {
public:
    bool add(MidiSurfaceBinding b);  // false on duplicate channel+kind+number
    bool remove(ControlId id);
    [[nodiscard]] const std::vector<MidiSurfaceBinding>& bindings() const { return bindings_; }

    // Inbound MIDI -> surface event (nullopt = unmapped / ignored).
    [[nodiscard]] std::optional<ControlEvent> process(const show::MidiMessage& m) const;
    // Outbound feedback -> MIDI messages (LED note, motor pitch-bend/CC,
    // ring CC). Empty when the control is unmapped or feedback is disabled.
    [[nodiscard]] std::vector<show::MidiMessage> feedback(const FeedbackCommand& f) const;

    // Learn: next note/CC/pitch-bend message becomes a binding for `id`,
    // kind inferred from the message (note->button, CC->absolute fader,
    // pitch bend->14-bit fader). Returns true when a binding was learned.
    void startLearn(ControlId id) { learnId_ = id; }
    [[nodiscard]] bool learning() const { return learnId_ != kInvalidControl; }
    void cancelLearn() { learnId_ = kInvalidControl; }
    bool learnFrom(const show::MidiMessage& m);

private:
    std::vector<MidiSurfaceBinding> bindings_;
    ControlId learnId_ = kInvalidControl;
};

// 7-bit / 14-bit value helpers (round-trip stable at the endpoints).
[[nodiscard]] double midi7To01(int v);
[[nodiscard]] int midi01To7(double v01);
[[nodiscard]] double midi14To01(int v);
[[nodiscard]] int midi01To14(double v01);

// ---------------------------------------------------------------------------
// OSC
// Address scheme (documented in docs/SURFACE_PROTOCOL.md):
//   /lumen/surface/fader/<n>        float 0..1     (absolute)
//   /lumen/surface/encoder/<n>      int detents    (relative)
//   /lumen/surface/button/<name>    int 0/1        (go, back, blackout...)
//   /lumen/surface/executor/<n>/fader|go|flash
//   /lumen/surface/grandmaster      float 0..1
//   /lumen/surface/feedback/...     host -> surface mirror of the above
// ---------------------------------------------------------------------------
[[nodiscard]] std::string oscAddressFor(const ControlDescriptor& c);
[[nodiscard]] std::optional<show::OscMessage> eventToOsc(const ControlEvent& e,
                                                         const SurfaceDescriptor& d);
[[nodiscard]] std::optional<ControlEvent> oscToEvent(const show::OscMessage& m,
                                                     const SurfaceDescriptor& d);
[[nodiscard]] std::optional<show::OscMessage> feedbackToOsc(const FeedbackCommand& f,
                                                            const SurfaceDescriptor& d);
// True when `address` matches a subscription pattern ('*', '?', '[a-z]').
[[nodiscard]] bool oscSubscriptionMatches(const std::string& pattern,
                                          const std::string& address);

}  // namespace lumen::surface

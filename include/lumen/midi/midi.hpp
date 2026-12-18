// LUMEN MIDI learn, feedback & control surfaces (S24.04).
// MIDI 1.0 byte-stream parser + virtual control-surface model + learn +
// LED/value feedback generation + JSON mapping persistence. This is the
// abstraction a future physical LUMEN console (and any generic MIDI
// surface) plugs into: bytes in, bytes out. NO OS MIDI backend, NO device
// enumeration, NO hardware claim: callers inject/consume byte streams
// (virtual/demo here; a platform backend is a later, separately tested
// slice). Nothing here transmits DMX/network anything.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace lumen::midi {
// F1 loader cap: a surface map is controls+bindings JSON (KBs in practice);
// 4 MiB is generous headroom yet bounds a crafted multi-GB file.
inline constexpr std::uintmax_t kMaxSurfaceFileBytes = 4u * 1024 * 1024;

// ---- MIDI 1.0 parser -------------------------------------------------------
enum class MsgType {
  NoteOff, NoteOn, PolyPressure, ControlChange, ProgramChange,
  ChannelPressure, PitchBend,           // channel voice (channel 0..15)
  SysEx,                                // skipped safely; data1 = byte count
  MtcQuarterFrame, SongPosition, SongSelect, TuneRequest,  // system common
  Realtime                              // 0xF8..0xFF except undefined 0xFD
};
struct Message {
  MsgType type = MsgType::Realtime;
  int channel = -1;   // 0..15 channel voice, else -1
  int data1 = 0;      // note / cc / program / pressure / sysex length / rt byte
  int data2 = 0;      // velocity / value / pitch-bend MSB
  int value14() const {  // pitch bend / song position: 0..16383, centre 8192
    return (data2 << 7) | data1;
  }
};
struct ParserStats {
  uint64_t messages = 0, realtime = 0, sysexBytes = 0, sysexAborted = 0;
  uint64_t droppedData = 0;    // data bytes with no running status (resync)
  uint64_t droppedPartial = 0; // incomplete message interrupted by a status
  uint64_t undefinedStatus = 0;  // 0xF4/0xF5/0xFD
};

// Incremental parser: feed arbitrary chunks (even 1 byte at a time).
// Running status, realtime bytes interleaved anywhere (incl. inside SysEx
// and between data bytes), SysEx skipped to 0xF7 (aborted by any other
// status), malformed input resynchronises at the next status byte.
// NoteOn with velocity 0 is reported as NoteOff. System-common messages
// clear running status (per spec); realtime does not.
class Parser {
 public:
  std::vector<Message> feed(const uint8_t* bytes, size_t n);
  std::vector<Message> feed(const std::vector<uint8_t>& bytes) {
    return feed(bytes.data(), bytes.size());
  }
  void reset();
  const ParserStats& stats() const { return stats_; }
  bool inSysEx() const { return inSysex_; }

 private:
  uint8_t running_ = 0;   // running channel-voice status, 0 = none
  uint8_t status_ = 0;    // status of the message being assembled
  int need_ = 0, have_ = 0, d_[2] = {0, 0};
  bool inSysex_ = false;
  int sysexLen_ = 0;
  ParserStats stats_{};
};

// 14-bit CC assembly: MSB on CC 0..31, LSB on CC 32..63. Emits the combined
// 0..16383 value when the LSB arrives (the usual surface order); an MSB
// alone updates the coarse value without emitting.
struct Cc14 {
  int msb[16][32];
  Cc14() { for (auto& c : msb) for (int& v : c) v = -1; }
  // Returns combined value 0..16383 on LSB, else -1. ccOut = base CC.
  int feed(const Message& m, int& ccOut);
};

// Encoders (validating; empty vector on out-of-range input).
std::vector<uint8_t> encodeCc(int channel, int cc, int value7);
std::vector<uint8_t> encodeCc14(int channel, int cc, int value14);
std::vector<uint8_t> encodeNote(int channel, int note, int velocity);
std::vector<uint8_t> encodePitchBend(int channel, int value14);
std::string toHex(const std::vector<uint8_t>& bytes);  // "B0 07 60"

// ---- Virtual control surface ------------------------------------------------
enum class ControlKind { Fader, Encoder, Button };
enum class Takeover { Jump, Pickup, Scale };  // soft-takeover modes
enum class BindType { Cc, Cc14, Note, PitchBend };

struct Control {
  std::string id, name;
  ControlKind kind = ControlKind::Fader;
  double min = 0.0, max = 1.0;   // value range (value is in these units)
  double value = 0.0;
  Takeover takeover = Takeover::Jump;
  bool toggle = false;           // Button: toggle on press vs momentary
  bool relative = false;         // Encoder: relative CC (offset-binary steps)
  double norm() const {          // 0..1
    return max > min ? (value - min) / (max - min) : 0.0;
  }
};
struct Binding {
  std::string controlId;
  BindType type = BindType::Cc;
  int channel = 0;   // 0..15
  int number = 0;    // CC / note number (unused for PitchBend)
  bool invert = false;
};
enum class FeedResult {
  Applied,        // bound control moved
  Learned,        // learn completed, binding created
  Conflict,       // learn target already bound elsewhere (still armed)
  SuppressedEcho, // matched our own recent feedback (anti-loop)
  Ignored,        // unbound / not learnable / realtime / sysex
  LearnExpired    // learn timed out before this message (then Ignored path)
};
struct SurfaceStats {
  uint64_t applied = 0, learned = 0, conflicts = 0, suppressedEcho = 0;
  uint64_t ignored = 0, learnTimeouts = 0, feedbackSent = 0;
};

// One virtual surface: controls + bindings + learn state + feedback.
// Time is injected (milliseconds, monotonic) so behaviour is deterministic
// and testable; no wall clock, no threads, no device I/O.
class Surface {
 public:
  bool addControl(Control c);                 // false: dup id / bad range
  const Control* control(const std::string& id) const;
  const std::vector<Control>& controls() const { return controls_; }
  const std::vector<Binding>& bindings() const { return bindings_; }
  const Binding* bindingFor(const std::string& controlId) const;

  // Direct (console-side) value set, e.g. cue recall moving a motorised
  // fader: clamps, marks pickup un-caught, returns feedback bytes to send
  // to the surface (empty if unbound or unchanged quantised value).
  std::vector<uint8_t> setValue(const std::string& id, double value,
                                int64_t nowMs);
  // Bind manually (validated; false on conflict/unknown/bad fields).
  bool bind(Binding b);
  bool unbind(const std::string& controlId);

  // MIDI learn: arm a target; the next learnable message (CC / note /
  // pitch bend; CC<32 on a fader learns as 14-bit when fourteenBit=true)
  // binds it. Conflict keeps the learn armed. tick() enforces the timeout.
  bool armLearn(const std::string& controlId, int64_t nowMs,
                int64_t timeoutMs = 10000, bool fourteenBit = false);
  void cancelLearn() { learnId_.clear(); }
  bool learnArmed() const { return !learnId_.empty(); }
  const std::string& learnTarget() const { return learnId_; }
  bool tick(int64_t nowMs);  // true if a learn just expired

  // Feed one parsed message. On Applied/Learned, feedbackOut (if given)
  // receives LED/value feedback bytes for the affected control.
  FeedResult feed(const Message& m, int64_t nowMs,
                  std::vector<uint8_t>* feedbackOut = nullptr);
  // Feedback bytes for a control's current value (LED / motor echo).
  // Records the echo expectation used by anti-loop suppression.
  std::vector<uint8_t> feedback(const std::string& controlId, int64_t nowMs);
  std::vector<uint8_t> feedbackAll(int64_t nowMs);  // full resync dump
  void setEchoWindowMs(int64_t ms) { echoWindowMs_ = ms; }
  const SurfaceStats& stats() const { return stats_; }
  const std::string& lastError() const { return lastError_; }

  // Mapping persistence: JSON (controls + bindings). Load is atomic:
  // fully parsed+validated into a temp surface first; on any error this
  // surface is untouched and lastError explains why.
  std::string toJson() const;
  bool fromJson(const std::string& json);
  bool saveFile(const std::string& path) const;  // tmp + rename (atomic)
  bool loadFile(const std::string& path);

 private:
  struct PhysState {  // per-control physical-side tracking for takeover
    double lastPhys = -1;   // last physical norm seen (-1 = unknown)
    bool caught = true;     // pickup: physical has caught the value
    double anchorPhys = 0, anchorVal = 0;  // scale-mode anchor
    bool anchored = false;
    int lastFeedbackQ = -1;  // last quantised feedback value sent
    int64_t lastFeedbackMs = -1;
  };
  Control* find(const std::string& id);
  PhysState& phys(const std::string& id) { return phys_[id]; }
  bool applyNorm(Control& c, double physNorm, int64_t nowMs);
  std::vector<uint8_t> feedbackFor(const Control& c, int64_t nowMs,
                                   bool force);
  std::vector<Control> controls_;
  std::vector<Binding> bindings_;
  std::map<std::string, PhysState> phys_;
  Cc14 cc14_;
  std::string learnId_;
  int64_t learnDeadlineMs_ = 0;
  bool learn14_ = false;
  int64_t echoWindowMs_ = 250;
  SurfaceStats stats_{};
  std::string lastError_;
};

}  // namespace lumen::midi

// ---- C ABI (bridge / future console firmware host) ---------------------------
// Opaque handle = parser + surface + last feedback/message readout.
// All strings UTF-8; JSON state is the bridge contract.
extern "C" {
void* lumen_midi_create();
void lumen_midi_destroy(void* h);
// kind: 0 fader, 1 encoder, 2 button. takeover: 0 jump, 1 pickup, 2 scale.
int lumen_midi_add_control(void* h, const char* id, const char* name,
                           int kind, double minV, double maxV, double value,
                           int takeover, int toggle, int relative);
int lumen_midi_arm_learn(void* h, const char* controlId, int64_t nowMs,
                         int fourteenBit);
int lumen_midi_unbind(void* h, const char* controlId);
// Feed raw bytes; returns number of messages parsed. Feedback generated
// during the feed is readable via state JSON (lastFeedbackHex).
int lumen_midi_feed(void* h, const uint8_t* bytes, int n, int64_t nowMs);
// Console-side set (motorised echo): returns feedback byte count.
int lumen_midi_set_value(void* h, const char* controlId, double norm,
                         int64_t nowMs);
int lumen_midi_feedback_all(void* h, int64_t nowMs);
// Mapping JSON round-trip (atomic load). Returns 1 on success.
int lumen_midi_load_json(void* h, const char* json);
// Writes state JSON into buf (NUL-terminated); returns bytes needed.
int lumen_midi_state_json(void* h, char* buf, int cap);
int lumen_midi_mapping_json(void* h, char* buf, int cap);
}

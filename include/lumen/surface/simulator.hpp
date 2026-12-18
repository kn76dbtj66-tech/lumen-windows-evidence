#pragma once
// Virtual surface simulator: a software LUMEN console with the same
// descriptor, events and feedback as the future physical one. It is how the
// mapping/protocol layers are tested today, how the UI can preview a surface
// before hardware exists, and how AI hooks can dry-run a surface layout.
//
// Motorised faders slew toward their target at a realistic speed and never
// fight a touching hand; displays/LEDs/rings hold state; every injected
// event and applied feedback command is logged for diagnostics.
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "lumen/surface/mapping.hpp"
#include "lumen/surface/protocol.hpp"
#include "lumen/surface/surface.hpp"

namespace lumen::surface {

struct ControlState {
    double value01 = 0.0;       // fader / touch-strip position
    double motorTarget01 = 0.0; // where the motor is driving the fader
    bool motorActive = false;
    bool pressed = false;       // button / encoder push
    bool touched = false;       // fader touch sense
    bool ledOn = false;
    std::uint8_t ledR = 0, ledG = 0, ledB = 0;
    double ring01 = 0.0;
    double backlight01 = 1.0;
    std::vector<std::string> displayLines;
};

class VirtualSurface {
public:
    explicit VirtualSurface(SurfaceDescriptor descriptor = defaultConsoleDescriptor());

    [[nodiscard]] const SurfaceDescriptor& descriptor() const { return descriptor_; }
    [[nodiscard]] const ControlState* state(ControlId id) const;
    void reset();

    // --- inject operator actions (queue events for pollEvents) -------------
    bool turnEncoder(ControlId id, std::int32_t detents);
    bool pushEncoder(ControlId id, bool pressed);
    bool moveFader(ControlId id, double value01);   // hand move (touch implied)
    bool touchFader(ControlId id, bool touching);
    bool pressButton(ControlId id, bool pressed);
    bool turnJog(std::int32_t detents);
    bool moveTouchStrip(ControlId id, double value01);

    [[nodiscard]] std::vector<ControlEvent> pollEvents();
    [[nodiscard]] std::size_t pendingEvents() const { return queue_.size(); }

    // --- host feedback ------------------------------------------------------
    // False for unknown controls / feedback the control cannot show
    // (e.g. MotorMove on a non-motorised fader, text on a button).
    bool applyFeedback(const FeedbackCommand& f);
    std::size_t applyFeedback(const std::vector<FeedbackCommand>& cmds);

    // Advance simulated time: motors slew (full travel in kMotorTravelSec),
    // stopping at the target; a touched fader's motor holds off until the
    // hand lifts, then resumes toward the last commanded target.
    static constexpr double kMotorTravelSec = 0.35;
    void tick(double dtSeconds);

    // Diagnostics: full event/feedback history + an ASCII rendering of the
    // surface (fader positions, LEDs, displays) for previews and tests.
    [[nodiscard]] const std::vector<ControlEvent>& eventLog() const { return eventLog_; }
    [[nodiscard]] const std::vector<FeedbackCommand>& feedbackLog() const { return feedbackLog_; }
    [[nodiscard]] std::string render() const;

private:
    void emit(ControlEvent e);
    SurfaceDescriptor descriptor_;
    std::map<ControlId, ControlState> states_;
    std::vector<ControlEvent> queue_;
    std::vector<ControlEvent> eventLog_;
    std::vector<FeedbackCommand> feedbackLog_;
    std::uint64_t clockUs_ = 0;
};

// ---------------------------------------------------------------------------
// Loopback: VirtualSurface <-> LMSP wire codec <-> SurfaceMapper, i.e. the
// whole future hardware path with the cable replaced by memory. Handshake,
// descriptor exchange, event frames and feedback frames all go through
// encode -> (optional HID fragmentation) -> stream-parse -> decode, with
// fault injection for robustness tests.
// ---------------------------------------------------------------------------
enum class LoopbackLink { RawStream, HidReports };

class SurfaceLoopback {
public:
    explicit SurfaceLoopback(LoopbackLink link = LoopbackLink::RawStream);

    [[nodiscard]] VirtualSurface& surface() { return surface_; }
    [[nodiscard]] SurfaceMapper& mapper() { return mapper_; }
    [[nodiscard]] bool connected() const;
    [[nodiscard]] std::optional<protocol::Version> negotiatedVersion() const {
        return hostSession_.negotiatedVersion();
    }

    // Full handshake + descriptor request/response over the wire codec.
    bool connect(std::uint64_t nowMs = 0);
    void disconnect();

    // Move everything pending: surface events -> mapped host actions, then
    // host feedback for changed targets -> surface. Returns the actions.
    std::vector<MappedAction> pump(double dtMs = 0.0);

    // Fault injection: drop or corrupt the next surface->host frame.
    void dropNextFrame() { dropNext_ = true; }
    void corruptNextFrame() { corruptNext_ = true; }

    struct Stats {
        std::uint64_t framesToHost = 0;
        std::uint64_t framesToSurface = 0;
        std::uint64_t bytesOnWire = 0;
        std::uint64_t droppedFrames = 0;
        std::uint64_t corruptedFrames = 0;
    };
    [[nodiscard]] const Stats& stats() const { return stats_; }
    [[nodiscard]] const protocol::StreamParser::Stats& hostParserStats() const {
        return hostParser_.stats();
    }

private:
    // Encode + transport + parse one frame in each direction.
    std::vector<protocol::Frame> sendToHost(const protocol::Frame& f);
    std::vector<protocol::Frame> sendToSurface(const protocol::Frame& f);

    LoopbackLink link_;
    VirtualSurface surface_;
    SurfaceMapper mapper_;
    protocol::SurfaceSession hostSession_;
    protocol::SurfaceSession surfaceSession_;
    protocol::StreamParser hostParser_;
    protocol::StreamParser surfaceParser_;
    protocol::HidReassembler hostHid_;
    protocol::HidReassembler surfaceHid_;
    bool dropNext_ = false;
    bool corruptNext_ = false;
    Stats stats_;
};

}  // namespace lumen::surface

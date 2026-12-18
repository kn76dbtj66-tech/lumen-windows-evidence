#pragma once
// LUMEN surface2 -- encoder/fader feedback engine (depth over FeedbackCommand).
//
// LED-ring rendering, blink patterns, scribble-strip formatting, motor-fader
// trajectory planning with touch hold-off, a coalescing/prioritised/rate-
// limited feedback scheduler with a byte budget, and a shadow-state differ
// so reconnect/bank-change resync sends only what actually changed.
// Pure model, caller-supplied clock; nothing drives real hardware.
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "lumen/surface/surface.hpp"

namespace lumen::surface2 {

struct Rgb {
    std::uint8_t r = 0, g = 0, b = 0;
    bool operator==(const Rgb&) const = default;
};
// Photon palette (original LUMEN identity, AGENTS.md).
namespace palette {
inline constexpr Rgb kIndigo{0x63, 0x66, 0xF1};
inline constexpr Rgb kCyan{0x22, 0xD3, 0xEE};
inline constexpr Rgb kGraphite{0x1A, 0x1D, 0x26};
inline constexpr Rgb kAmber{0xF5, 0x9E, 0x0B};
inline constexpr Rgb kRed{0xEF, 0x44, 0x44};
inline constexpr Rgb kGreen{0x22, 0xC5, 0x5E};
inline constexpr Rgb kWhite{0xFF, 0xFF, 0xFF};
inline constexpr Rgb kOff{0, 0, 0};
}  // namespace palette

[[nodiscard]] Rgb scaleRgb(Rgb c, double brightness01);
[[nodiscard]] Rgb blendRgb(Rgb a, Rgb b, double t01);
// Scale a set of colours so estimated LED power stays within budget.
[[nodiscard]] std::vector<Rgb> limitLedPower(const std::vector<Rgb>& colours,
                                             double maxWatts, double wattsPerLedFull = 0.06);

// ---------------------------------------------------------------------------
// Encoder LED rings
// ---------------------------------------------------------------------------
enum class RingMode : std::uint8_t { Fill = 0, Point = 1, Bipolar = 2, Spread = 3 };
[[nodiscard]] const char* ringModeName(RingMode m);
// Brightness 0..255 per LED, clockwise from 7 o'clock (typical encoder ring
// arc; value 0 = first LED, 1 = last). Bipolar centres at 0.5 (pan/tilt).
[[nodiscard]] std::vector<std::uint8_t> renderRing(double value01, int ledCount = 15,
                                                   RingMode mode = RingMode::Fill,
                                                   double brightness01 = 1.0);

// ---------------------------------------------------------------------------
// Blink patterns (deterministic function of time; no timers)
// ---------------------------------------------------------------------------
struct BlinkPattern {
    int onMs = 500;
    int offMs = 500;
    int phaseMs = 0;
    [[nodiscard]] bool stateAt(std::uint64_t nowMs) const;
    [[nodiscard]] double dutyCycle() const;
    bool operator==(const BlinkPattern&) const = default;
};
[[nodiscard]] BlinkPattern blinkForState(bool active, bool flashing, bool selected);

// ---------------------------------------------------------------------------
// Scribble strips
// ---------------------------------------------------------------------------
struct Scribble {
    std::string line1;  // label
    std::string line2;  // value / state
    bool operator==(const Scribble&) const = default;
};
// Fit label + percent/bar into cols x 2; long labels truncate with '~'.
[[nodiscard]] Scribble formatScribble(const std::string& label, double value01,
                                      int cols = 16, bool showBar = true);
[[nodiscard]] std::string fitText(const std::string& text, int cols);
[[nodiscard]] std::string percentText(double value01);  // " 42%"

// ---------------------------------------------------------------------------
// Motor fader trajectory: trapezoidal velocity profile, touch hold-off,
// settle deadband so the motor never hunts around the target.
// ---------------------------------------------------------------------------
struct MotorLimits {
    double maxVelocityPerSec = 2.8;    // full travel in ~0.35 s class
    double maxAccelPerSec2 = 14.0;
    double settleDeadband = 0.0015;    // ~1.5 counts of a 10-bit fader
    int touchHoldoffMs = 120;          // pause after hand release
};
struct TrajectorySample { double tSec = 0.0; double position01 = 0.0; double velocity = 0.0; };
[[nodiscard]] std::vector<TrajectorySample> planTrajectory(
    double from01, double to01, const MotorLimits& limits = {}, double dtSec = 0.01);
[[nodiscard]] double trajectoryDuration(double from01, double to01,
                                        const MotorLimits& limits = {});

class MotorController {
public:
    explicit MotorController(MotorLimits limits = {}) : limits_(limits) {}
    void setTarget(double value01);
    [[nodiscard]] double target() const { return target_; }
    [[nodiscard]] double position() const { return position_; }
    [[nodiscard]] double velocity() const { return velocity_; }
    [[nodiscard]] bool settled() const;
    // Hand on the fader: motor yields instantly; position follows the hand.
    void setTouching(bool touching, std::uint64_t nowMs, double handPosition01 = -1.0);
    [[nodiscard]] bool touching() const { return touching_; }
    // Advance physics; returns the position to command (nullopt = hold still,
    // touched / in hold-off / settled: send nothing, save the bus).
    std::optional<double> tick(std::uint64_t nowMs);
    void snapTo(double value01);  // simulator/test seeding
private:
    MotorLimits limits_;
    double target_ = 0.0, position_ = 0.0, velocity_ = 0.0;
    bool touching_ = false;
    std::uint64_t lastTickMs_ = 0, releaseMs_ = 0;
    bool haveTick_ = false;
};

// ---------------------------------------------------------------------------
// Feedback scheduler: coalesce, prioritise, rate-limit, budget bytes.
// Blackout/motor feedback must never queue behind scribble text.
// ---------------------------------------------------------------------------
enum class FeedbackPriority : std::uint8_t {
    Display = 0, Ring = 1, Led = 2, Motor = 3, Safety = 4,  // blackout LED etc.
};
[[nodiscard]] FeedbackPriority defaultPriority(const surface::FeedbackCommand& c);
[[nodiscard]] std::size_t feedbackWireBytes(const surface::FeedbackCommand& c);

class FeedbackScheduler {
public:
    struct Config {
        int minIntervalMsPerControl = 8;    // ~120 Hz cap per control
        int displayMinIntervalMs = 100;     // text is slow + bulky
        std::size_t maxPending = 512;
    };
    FeedbackScheduler() = default;
    explicit FeedbackScheduler(Config cfg) : cfg_(cfg) {}

    // Latest command per (control,kind,line) wins; returns false if dropped
    // because the queue is full of higher-priority work.
    bool submit(surface::FeedbackCommand cmd, std::uint64_t nowMs,
                std::optional<FeedbackPriority> priority = std::nullopt);
    // Drain due commands, highest priority first, within count/byte budgets.
    std::vector<surface::FeedbackCommand> flush(std::uint64_t nowMs,
                                                std::size_t maxCount = 64,
                                                std::size_t maxBytes = 4096);
    [[nodiscard]] std::size_t pending() const { return queue_.size(); }
    void clear() { queue_.clear(); }

    struct Stats {
        std::uint64_t submitted = 0, coalesced = 0, dropped = 0,
                      flushed = 0, bytesFlushed = 0, rateLimited = 0;
    };
    [[nodiscard]] const Stats& stats() const { return stats_; }

private:
    struct Entry {
        surface::FeedbackCommand cmd;
        FeedbackPriority priority = FeedbackPriority::Led;
        std::uint64_t submittedMs = 0;
        std::uint64_t sequence = 0;
    };
    Config cfg_;
    std::vector<Entry> queue_;
    std::map<std::uint32_t, std::uint64_t> lastSentMs_;  // control<<8|kind
    std::uint64_t nextSeq_ = 0;
    Stats stats_;
};

// ---------------------------------------------------------------------------
// Shadow state + differ: remember what the surface was last told, emit only
// the delta to reach a desired state (reconnect / bank change / resync).
// ---------------------------------------------------------------------------
class FeedbackShadow {
public:
    void apply(const surface::FeedbackCommand& c);       // surface was told this
    void applyAll(const std::vector<surface::FeedbackCommand>& cs);
    [[nodiscard]] std::vector<surface::FeedbackCommand> diff(
        const std::vector<surface::FeedbackCommand>& desired) const;
    [[nodiscard]] std::optional<surface::FeedbackCommand> lastFor(
        surface::ControlId id, surface::FeedbackKind kind, int line = 0) const;
    void invalidate() { state_.clear(); }  // reconnect: force full resync
    [[nodiscard]] std::size_t tracked() const { return state_.size(); }
private:
    std::map<std::uint64_t, surface::FeedbackCommand> state_;
};

// Host-state -> feedback bundles (executor column / encoder / transport).
struct ExecutorFeedbackState {
    std::string label;
    double level01 = 0.0;
    bool active = false, flashing = false, selected = false, empty = false;
};
[[nodiscard]] std::vector<surface::FeedbackCommand> executorFeedback(
    const surface::SurfaceDescriptor& d, int column, const ExecutorFeedbackState& s);
[[nodiscard]] std::vector<surface::FeedbackCommand> encoderFeedback(
    surface::ControlId encoderId, const std::string& attribute, double value01,
    surface::ControlId stripDisplayId = surface::kInvalidControl);
[[nodiscard]] surface::FeedbackCommand blackoutFeedback(bool blackoutOn);
// Descriptor-aware variant (extended-id consoles: blackout is not 404).
[[nodiscard]] surface::FeedbackCommand blackoutFeedback(
    const surface::SurfaceDescriptor& d, bool blackoutOn);

}  // namespace lumen::surface2

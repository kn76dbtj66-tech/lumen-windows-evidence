#pragma once
// LUMEN core10 — signal gates: debouncer + hysteresis (Schmitt) gate.
// The substrates under fader/encoder chatter suppression, search-box and
// autosave coalescing, audio-level trigger thresholds and the Director's
// beat/energy gate: "only act when it settles" and "don't flap around a
// threshold". Caller-supplied virtual microseconds (core4 style), never
// wall clock, so a recorded session replays identically. Pure logic, no
// I/O, no threads, no physical output (demo mode).
//
// Debouncer semantics (deterministic, frame-loop friendly):
//   * trailing (default): inputs replace the pending payload; poll(now)
//     emits it once now >= min(lastInput + wait, firstPending + maxWait).
//     Inputs arriving after the due time but before a poll still merge —
//     the caller polls each frame; nothing is emitted behind its back.
//   * leading: the first input of a burst emits immediately from submit();
//     inputs inside the wait window after an emission are suppressed
//     (leading-only, counted) or become the trailing pending payload
//     (leading+trailing). A lone leading input never re-emits trailing.
//   * maxWait caps how long a continuous burst can defer the trailing
//     emission, measured from the first pending input.
//   * flush(now) emits pending immediately; cancel() drops it (counted).
// HysteresisGate: off -> on at value >= high, on -> off at value <= low
// (low < high), optionally requiring the crossing to hold continuously
// for dwellUs before flipping; a candidate that reverts is counted as
// aborted, never silently forgotten.
// Honesty rules: invalid config / non-finite values throw, backwards
// virtual time throws, suppressed/cancelled/aborted events are counted.
#include <cstdint>
#include <optional>
#include <string>

#include "lumen/core/json.hpp"

namespace lumen::core10 {

// ---------------------------------------------------------------- debouncer
struct DebouncerConfig {
    std::int64_t waitUs = 250'000;                 // > 0
    std::optional<std::int64_t> maxWaitUs;         // > 0 when set
    bool leading = false;
    bool trailing = true;                          // not both false
};

enum class EmitReason { Leading, Trailing, MaxWait, Flush };

struct Emission {
    core::json::Value payload;
    std::int64_t atUs = 0;        // due time (trailing) or submit/flush time
    std::uint64_t inputs = 0;     // inputs folded into this emission
    EmitReason reason = EmitReason::Trailing;
};

struct DebouncerStats {
    std::uint64_t submitted = 0, emitted = 0, coalesced = 0;
    std::uint64_t suppressed = 0, cancelled = 0, flushed = 0;
};

class Debouncer {
public:
    explicit Debouncer(DebouncerConfig config, std::int64_t startUs = 0);

    // Returns an Emission only for a leading-edge fire; otherwise the
    // input becomes/replaces the pending payload (or is suppressed).
    std::optional<Emission> submit(core::json::Value payload, std::int64_t nowUs);
    // Emits the pending payload iff it is due at nowUs.
    std::optional<Emission> poll(std::int64_t nowUs);
    // Emits pending immediately regardless of due time; nullopt if none.
    std::optional<Emission> flush(std::int64_t nowUs);
    bool cancel();  // drops pending; false if none

    [[nodiscard]] bool pending() const { return hasPending_; }
    [[nodiscard]] std::optional<std::int64_t> pendingDueUs() const;
    [[nodiscard]] std::uint64_t pendingInputs() const {
        return hasPending_ ? pendingInputs_ : 0;
    }
    [[nodiscard]] const DebouncerConfig& config() const { return config_; }
    [[nodiscard]] const DebouncerStats& stats() const { return stats_; }
    [[nodiscard]] std::int64_t lastUs() const { return lastUs_; }
    [[nodiscard]] std::string explain(std::int64_t nowUs) const;

    [[nodiscard]] core::json::Value toJson() const;  // lumen-core10-debouncer/1
    static Debouncer fromJson(const core::json::Value& v);  // strict, atomic

private:
    Debouncer() = default;
    static void validateConfig(const DebouncerConfig& c);
    void checkClock(std::int64_t nowUs);
    void checkClockConst(std::int64_t nowUs) const;
    [[nodiscard]] bool leadingEligible(std::int64_t nowUs) const;
    Emission emitPending(std::int64_t atUs, EmitReason reason);

    DebouncerConfig config_{};
    std::int64_t lastUs_ = 0;
    bool hasPending_ = false;
    core::json::Value pendingPayload_;
    std::int64_t firstPendingUs_ = 0, lastInputUs_ = 0;
    std::uint64_t pendingInputs_ = 0;
    std::optional<std::int64_t> lastEmitUs_;
    DebouncerStats stats_;
};

// ------------------------------------------------------------ hysteresis
struct HysteresisConfig {
    double low = 0.2;              // finite, low < high
    double high = 0.8;             // finite
    std::int64_t dwellUs = 0;      // >= 0; crossing must hold this long
    bool initial = false;
};

struct HysteresisStats {
    std::uint64_t updates = 0, flips = 0, abortedCandidates = 0;
};

class HysteresisGate {
public:
    explicit HysteresisGate(HysteresisConfig config, std::int64_t startUs = 0);

    // Feeds one sample; returns the new state iff this sample flips it.
    std::optional<bool> update(double value, std::int64_t nowUs);

    [[nodiscard]] bool state() const { return state_; }
    [[nodiscard]] bool candidatePending() const { return candidateSinceUs_.has_value(); }
    // Microseconds until a pending candidate flips if the value holds;
    // nullopt when no candidate is pending.
    [[nodiscard]] std::optional<std::int64_t> timeToFlipUs(std::int64_t nowUs) const;
    [[nodiscard]] std::optional<double> lastValue() const { return lastValue_; }
    [[nodiscard]] const HysteresisConfig& config() const { return config_; }
    [[nodiscard]] const HysteresisStats& stats() const { return stats_; }
    [[nodiscard]] std::int64_t lastUs() const { return lastUs_; }
    [[nodiscard]] std::string explain(std::int64_t nowUs) const;

    [[nodiscard]] core::json::Value toJson() const;  // lumen-core10-hysteresis/1
    static HysteresisGate fromJson(const core::json::Value& v);  // strict, atomic

private:
    HysteresisGate() = default;
    static void validateConfig(const HysteresisConfig& c);
    void checkClock(std::int64_t nowUs);
    void checkClockConst(std::int64_t nowUs) const;

    HysteresisConfig config_{};
    bool state_ = false;
    std::optional<std::int64_t> candidateSinceUs_;
    std::optional<double> lastValue_;
    std::int64_t lastUs_ = 0;
    HysteresisStats stats_;
};

}  // namespace lumen::core10

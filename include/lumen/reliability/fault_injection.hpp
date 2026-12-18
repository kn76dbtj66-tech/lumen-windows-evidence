#pragma once
// Fault-injection harness: named fault points in production code, armed only
// by tests/chaos drills. DISABLED BY DEFAULT and inert until enable(true) —
// a shipped build that never enables it behaves exactly as without it.
//
// Faults are deterministic: count-based arms fire exactly N times; rate-based
// arms use a seeded splitmix64 per point, so a failing run replays bit-for-bit
// from its seed. Kinds: Fail (checkpoint returns true), Throw (FaultError),
// Corrupt/Truncate/Drop (applied to buffers via applyToBuffer), Delay
// (reported, never actually slept — callers/tests decide).
#include "lumen/reliability/common.hpp"
#include <optional>
#include <stdexcept>

namespace lumen::reliability {

enum class FaultKind { Fail, Throw, Corrupt, Truncate, Drop, Delay };

struct FaultError : std::runtime_error {
    explicit FaultError(const std::string& point)
        : std::runtime_error("injected fault at " + point), point(point) {}
    std::string point;
};

struct FiredFault {
    std::string point;
    FaultKind kind;
    std::int64_t delayMs = 0; // for Delay
};

class FaultInjector {
public:
    void enable(bool on) { enabled_ = on; }
    [[nodiscard]] bool enabled() const { return enabled_; }

    // Fire `kind` at `point` for the next `times` hits (times<0 = forever).
    void arm(const std::string& point, FaultKind kind, int times = 1,
              std::int64_t delayMs = 0);
    // Fire with probability ratePermille/1000, deterministic from seed.
    void armRate(const std::string& point, FaultKind kind, int ratePermille,
                 std::uint64_t seed);
    void disarm(const std::string& point);
    void reset(); // disarm all + zero counters (keeps enabled flag)

    // Production hook. Returns the fault to act on, or nullopt to proceed.
    // Throws FaultError when the armed kind is Throw.
    std::optional<FiredFault> checkpoint(const std::string& point);
    // Buffer hook: Corrupt flips bytes, Truncate cuts to half, Drop empties.
    // Returns true if the buffer was mutated.
    bool applyToBuffer(const std::string& point, std::string& buffer);

    [[nodiscard]] std::uint64_t hits(const std::string& point) const;
    [[nodiscard]] std::uint64_t fired(const std::string& point) const;
    [[nodiscard]] std::uint64_t totalFired() const;
    [[nodiscard]] std::vector<std::string> armedPoints() const;

private:
    struct Arm {
        FaultKind kind;
        int remaining = 0;      // count mode; -1 = forever
        int ratePermille = -1;  // >=0 => rate mode
        std::uint64_t rngState = 0;
        std::int64_t delayMs = 0;
    };
    bool enabled_ = false;
    std::map<std::string, Arm> arms_;
    std::map<std::string, std::uint64_t> hits_, fired_;
    std::optional<FiredFault> decide(const std::string& point);
};

// RAII: enable for a scope, restore previous state (tests/chaos drills).
class ScopedFaults {
public:
    explicit ScopedFaults(FaultInjector& inj) : inj_(inj), was_(inj.enabled()) {
        inj_.enable(true);
    }
    ~ScopedFaults() { inj_.enable(was_); }
    ScopedFaults(const ScopedFaults&) = delete;
    ScopedFaults& operator=(const ScopedFaults&) = delete;
private:
    FaultInjector& inj_;
    bool was_;
};

// Process-wide injector for production fault points.
FaultInjector& globalFaults();

} // namespace lumen::reliability

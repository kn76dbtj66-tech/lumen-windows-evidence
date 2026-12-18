#pragma once
// Watchdog: heartbeat supervision of subsystems (render, audio, AI, network,
// autosave...) with late/dead detection, restart budget and circuit breaker.
//
// Fully deterministic: callers pass `nowMs` (monotonic). tick() is O(n) over
// registered subsystems and allocation-light; events are returned, not pushed
// through callbacks, so the caller decides policy (restart, blackout-safe
// state, operator banner). The watchdog itself never touches output.
#include "lumen/reliability/common.hpp"
#include <optional>

namespace lumen::reliability {

enum class Health { Unknown, Ok, Late, Dead, CircuitOpen };
enum class WatchdogEventKind { BecameLate, BecameDead, Recovered, CircuitOpened, CircuitClosed };

struct WatchdogEvent {
    std::string subsystem;
    WatchdogEventKind kind;
    std::int64_t atMs = 0;
    std::int64_t silenceMs = 0; // time since last heartbeat when it fired
};

struct SubsystemStatus {
    std::string name;
    Health health = Health::Unknown;
    std::int64_t lastHeartbeatMs = 0;
    std::int64_t periodMs = 0;
    int restartsInWindow = 0;
    std::int64_t circuitOpenUntilMs = 0;
};

class Watchdog {
public:
    // periodMs: expected heartbeat interval. lateAfter = period*graceFactor,
    // deadAfter = period*deadFactor (defaults 2x / 5x).
    void registerSubsystem(const std::string& name, std::int64_t periodMs,
                           double graceFactor = 2.0, double deadFactor = 5.0);
    void unregisterSubsystem(const std::string& name);
    // Returns false for unknown subsystems (typos must not pass silently).
    bool heartbeat(const std::string& name, std::int64_t nowMsValue);
    std::vector<WatchdogEvent> tick(std::int64_t nowMsValue);
    [[nodiscard]] std::optional<SubsystemStatus> status(const std::string& name,
                                                        std::int64_t nowMsValue) const;
    [[nodiscard]] std::vector<SubsystemStatus> statuses(std::int64_t nowMsValue) const;
    [[nodiscard]] bool allHealthy(std::int64_t nowMsValue) const;

    // Restart budget / circuit breaker: after maxRestarts restarts inside
    // windowMs the circuit opens for cooldownMs; mayRestart() is then false
    // and backoffMs() gives the exponential delay for the next attempt.
    void setRestartPolicy(int maxRestarts, std::int64_t windowMs,
                          std::int64_t cooldownMs, std::int64_t baseBackoffMs);
    bool recordRestart(const std::string& name, std::int64_t nowMsValue); // false if circuit open
    [[nodiscard]] bool mayRestart(const std::string& name, std::int64_t nowMsValue) const;
    [[nodiscard]] std::int64_t backoffMs(const std::string& name) const;
    void reset(const std::string& name); // clear health + restart history

private:
    struct Sub {
        std::int64_t periodMs = 1000;
        double graceFactor = 2.0, deadFactor = 5.0;
        std::int64_t lastHeartbeatMs = 0;
        bool seen = false;
        Health health = Health::Unknown;
        std::vector<std::int64_t> restarts;
        std::int64_t circuitOpenUntilMs = 0;
        int totalRestarts = 0;
    };
    std::map<std::string, Sub> subs_;
    int maxRestarts_ = 3;
    std::int64_t windowMs_ = 60000, cooldownMs_ = 30000, baseBackoffMs_ = 500;
    Health evaluate(const Sub& s, std::int64_t nowMsValue) const;
};

const char* healthName(Health h);

} // namespace lumen::reliability

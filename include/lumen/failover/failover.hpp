// S39.21 multi-adapter sync & redundant output (A/B failover).
// DEMO/VIRTUAL ONLY: adapters are simulated registry entries. There is
// NO physical DMX / Art-Net / sACN / network / hardware output path in
// this module; "output enable" gates only the virtual frame model and
// defaults OFF per adapter. Fail-safe model: total loss (or a switch
// deferred by anti-flap hold-off) => blackout, never stale output.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::failover {

enum class Role { Primary, Backup, Standby };
enum class Fault { None, HeartbeatLoss, FrameStall, ChecksumCorrupt };
enum class State { Normal, FailedOver, Blackout, HoldOff };

struct Config {
    double framePeriodMs = 25.0;        // 40 Hz virtual frame clock
    double heartbeatTimeoutMs = 250.0;
    double frameStallMs = 100.0;
    double holdOffMs = 2000.0;          // anti-flap: min time between auto switches
    double failbackStableMs = 5000.0;   // primary healthy this long before failback
    int checksumAlarmThreshold = 3;     // consecutive mismatches -> alarm
    bool autoFailover = true;
    bool autoFailback = false;          // policy: manual failback by default
};

struct Adapter {
    std::string id, name;
    Role role = Role::Standby;
    std::vector<int> universes;         // mapped universes (virtual)
    bool outputEnabled = false;         // explicit per adapter, default OFF
    // health / stats (model, caller/simulator supplied)
    bool healthy = false;
    double lastHeartbeatMs = -1, lastFrameMs = -1, lastSourceTsMs = -1;
    double heartbeatAgeMs = 1e9, frameAgeMs = 1e9;
    double latencyAvgMs = 0, latencyMinMs = 1e9, latencyMaxMs = 0, jitterMs = 0;
    long heartbeats = 0, frames = 0;
    long lastSeq = -1;
    std::uint64_t lastChecksum = 0;
    double driftPpm = 0;                // estimated vs frame clock (EMA)
    double phaseMs = 0;                 // genlock-style phase error, wrapped
    Fault fault = Fault::None;          // SIMULATED fault injection only
    // simulator parameters (labelled simulated; no real sync hardware)
    double simLatencyMs = 2.0, simDriftPpm = 0, simPhaseMs = 0;
};

struct Event { double tMs = 0; std::string kind, message; };

class Failover {
  public:
    Failover() = default;
    static Failover demo();  // virtual A (U1-4) + B (U1-4), outputs OFF

    const std::vector<Adapter>& adapters() const { return adapters_; }
    const Config& config() const { return cfg_; }
    const std::vector<Event>& events() const { return events_; }
    const std::string& lastError() const { return error_; }
    double nowMs() const { return nowMs_; }
    State state() const { return state_; }
    bool blackout() const { return state_ == State::Blackout || state_ == State::HoldOff; }
    std::string activeId() const { return activeId_; }
    std::string primaryId() const { return primaryId_; }
    std::string backupId() const { return backupId_; }
    long switchCount() const { return switchCount_; }
    double lastSwitchMs() const { return lastSwitchMs_; }
    bool checksumAlarm() const { return checksumAlarm_; }
    long checksumMatches() const { return matches_; }
    long checksumMismatches() const { return mismatches_; }
    int consecutiveMismatches() const { return consecMismatch_; }
    // Sync model between primary and backup.
    double frameAlignmentMs() const;    // |phaseA-phaseB| wrapped to period/2
    double driftDeltaPpm() const;
    bool syncLocked() const;
    // Effective virtual output: blackout or disabled => no frame (0).
    std::uint64_t outputChecksum() const;
    bool outputLive() const;

    bool registerAdapter(const std::string& id, const std::string& name,
                         std::vector<int> universes);
    bool setRoles(const std::string& primary, const std::string& backup);
    bool setOutputEnabled(const std::string& id, bool on);  // explicit only
    bool setConfig(const Config& cfg);                      // validated
    bool setSimParams(const std::string& id, double latencyMs,
                      double driftPpm, double phaseMs);
    // Live-model inputs (in demo these come from tickSimulation).
    bool heartbeat(const std::string& id, double nowMs, double latencyMs);
    bool submitFrame(const std::string& id, long seq, std::uint64_t checksum,
                     double nowMs, double sourceTsMs);
    void evaluate(double nowMs);        // health + failover state machine
    bool manualSwitch(const std::string& id, double nowMs);
    // Simulated fault injection (labelled; drives the virtual adapters).
    bool injectFault(const std::string& id, Fault fault);
    bool recover(const std::string& id);
    void tickSimulation(double dtMs);   // advance sim clock, emit hb+frames
    static std::uint64_t frameChecksum(long seq);  // deterministic demo frame

    std::string stateJson() const;
    std::string saveJson() const;
    bool loadJson(const std::string& json);  // atomic: validate, then commit

  private:
    Adapter* find(const std::string& id);
    const Adapter* find(const std::string& id) const;
    void log(double t, std::string kind, std::string msg);
    void doSwitch(const std::string& to, double nowMs, const char* why);
    bool fail(const std::string& e) { error_ = e; return false; }

    Config cfg_;
    std::vector<Adapter> adapters_;
    std::vector<Event> events_;
    std::string primaryId_, backupId_, activeId_, error_;
    State state_ = State::Blackout;     // nothing proven healthy yet
    double nowMs_ = 0, lastSwitchMs_ = -1e18, primaryHealthySinceMs_ = -1;
    long switchCount_ = 0, matches_ = 0, mismatches_ = 0;
    int consecMismatch_ = 0;
    long lastComparedSeq_ = -1;
    bool checksumAlarm_ = false;
};

const char* toString(Role r);
const char* toString(Fault f);
const char* toString(State s);

}  // namespace lumen::failover

extern "C" {
void* lumen_failover_create_demo();
void lumen_failover_destroy(void* h);
const char* lumen_failover_state_json(void* h);
const char* lumen_failover_last_error(void* h);
const char* lumen_failover_save(void* h);
int lumen_failover_load(void* h, const char* json);
int lumen_failover_tick(void* h, double dtMs);
int lumen_failover_inject_fault(void* h, const char* id, int fault);  // 0..3
int lumen_failover_recover(void* h, const char* id);
int lumen_failover_manual_switch(void* h, const char* id);
int lumen_failover_set_output(void* h, const char* id, int on);
int lumen_failover_set_policy(void* h, int autoFailover, int autoFailback);
int lumen_failover_set_holdoff(void* h, double holdOffMs);
}

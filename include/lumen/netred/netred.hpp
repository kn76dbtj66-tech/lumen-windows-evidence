// S24.06 network redundancy & failover — dual-network model.
// DEMO/VIRTUAL ONLY: both paths (A/B) are in-memory simulations with a
// seeded RNG. There is NO socket, NIC, switch, Art-Net or sACN transmit
// path in this module; "frames" are sequence-tagged model records and
// fault injection is labelled SIM. Distinct from S39.21 (adapter A/B
// failover): here the same frame travels both network paths and the
// receiver accepts first-arrival, suppressing duplicates by sequence.
#pragma once
#include <cstdint>
#include <deque>
#include <random>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace lumen::netred {

enum class Fault { None, LinkDown, LossBurst, LatencySpike, Loop, Flap };
enum class RouteMode { Redundant, OnlyA, OnlyB };

struct Config {
    double frameRateHz = 40.0;
    int frameBytes = 530;               // model payload+header bytes
    std::uint64_t seed = 20261217ULL;   // seeded simulation
    double hysteresisPts = 10.0;        // health margin to prefer other
    double holdoffMs = 2000.0;          // anti-flap min time between switches
    double stableMs = 500.0;            // candidate must lead this long
    bool autoPreference = true;
};

struct Path {
    std::string id, name;
    double baseLatencyMs = 2.0, jitterMs = 0.5, lossPct = 0.0;
    double capacityMbps = 1000.0;
    Fault fault = Fault::None;          // SIMULATED fault injection only
    std::vector<std::string> nodes;     // model topology chain
    bool quarantined = false;           // loop detected: excluded
    // stats (model)
    long sent = 0, delivered = 0, lost = 0, duplicates = 0;
    double latencyAvgMs = 0, latencyMinMs = 1e9, latencyMaxMs = 0;
    double jitterEmaMs = 0, lossEma = 0, health = 100.0;
    double mbps = 0, utilPct = 0;
};

struct Route { int universe = 1; RouteMode mode = RouteMode::Redundant; };
struct Event { double tMs = 0; std::string kind, message; };

class NetRed {
  public:
    NetRed();
    static NetRed demo();  // A/B paths, U1+U2 redundant, U3 onlyA, U4 onlyB

    const std::vector<Path>& paths() const { return paths_; }
    const std::vector<Route>& routes() const { return routes_; }
    const std::vector<Event>& events() const { return events_; }
    const Config& config() const { return cfg_; }
    const std::string& lastError() const { return error_; }
    double nowMs() const { return nowMs_; }
    std::string preferredId() const { return paths_[pref_].id; }
    bool linkUp(int idx) const;
    std::string linkState(int idx) const;  // up|degraded|down|quarantined
    double effectiveLossPct(int idx) const;
    long accepted() const { return accepted_; }
    long duplicatesSuppressed() const { return dup_; }
    long lostFrames() const { return lostFrames_; }
    long gaps() const { return gaps_; }
    long switches() const { return switches_; }
    long failovers() const { return failovers_; }
    long loopDetected() const { return loopDetected_; }
    bool loopAlarm() const { return loopAlarm_; }
    double lastSwitchMs() const { return lastSwitchMs_; }

    bool setPathParams(const std::string& id, double latencyMs,
                       double jitterMs, double lossPct, double capacityMbps);
    bool setFault(const std::string& id, Fault f);   // SIM only
    bool recover(const std::string& id);             // clear fault+quarantine
    bool setRoute(int universe, RouteMode mode);
    bool removeRoute(int universe);
    bool setPolicy(bool autoPref, double hysteresis, double holdoffMs,
                   double stableMs);
    bool setConfig(const Config& cfg);               // validated, reseeds
    bool setPathNodes(const std::string& id,
                      const std::vector<std::string>& nodes);  // loop check
    bool setPreferred(const std::string& id);        // manual, validated
    bool sendFrame(int universe);                    // one model frame now
    void tick(double dtMs);  // generate routed frames, deliver, evaluate

    std::string stateJson() const;
    std::string saveJson() const;
    bool loadJson(const std::string& json);  // atomic: validate, then commit

  private:
    struct Flight {
        double arrivalMs, sentMs; int path, universe, bytes;
        std::uint64_t seq; bool loopCopy = false;
    };
    int idxOf(const std::string& id) const;
    bool fail(const std::string& e) { error_ = e; return false; }
    void log(std::string kind, std::string msg);
    void emitFrame(const Route& r);
    void deliver(const Flight& f);
    void updateHealth(int i);
    void evaluatePreference();
    void doSwitch(int to, const char* why, bool hardFailover);
    double uniform();  // [0,1) from seeded RNG

    Config cfg_;
    std::vector<Path> paths_;
    std::vector<Route> routes_;
    std::vector<Event> events_;
    std::vector<Flight> flights_;
    std::mt19937_64 rng_;
    std::string error_;
    double nowMs_ = 0, genAccMs_ = 0, lastSwitchMs_ = -1e18;
    double candidateSinceMs_ = -1;
    int pref_ = 0, candidate_ = -1;
    long accepted_ = 0, dup_ = 0, lostFrames_ = 0, gaps_ = 0;
    long switches_ = 0, failovers_ = 0, loopDetected_ = 0;
    bool loopAlarm_ = false;
    std::unordered_map<int, std::uint64_t> nextSeq_, lastAccepted_;
    std::unordered_set<std::uint64_t> seen_;       // (universe<<32)|seq
    std::deque<std::uint64_t> seenOrder_;
    std::deque<std::pair<double, int>> bw_[2];     // (tMs, bytes) sent
};

const char* toString(Fault f);
const char* toString(RouteMode m);

}  // namespace lumen::netred

extern "C" {
void* lumen_netred_create_demo();
void lumen_netred_destroy(void* h);
const char* lumen_netred_state_json(void* h);
const char* lumen_netred_last_error(void* h);
const char* lumen_netred_save(void* h);
int lumen_netred_load(void* h, const char* json);
int lumen_netred_tick(void* h, double dtMs);
int lumen_netred_set_fault(void* h, const char* id, int fault);  // 0..5
int lumen_netred_recover(void* h, const char* id);
int lumen_netred_set_preferred(void* h, const char* id);
int lumen_netred_set_route(void* h, int universe, int mode);     // 0..2
int lumen_netred_set_policy(void* h, int autoPref);
int lumen_netred_send_frame(void* h, int universe);
}

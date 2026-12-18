// LUMEN M10.07 redundant/backup show sync — SIMULATED, in-memory only.
// Primary/backup replication of show state (cue stack position, executor
// levels, programmer snapshot, grand master/blackout) over a virtual
// loopback link with deterministic virtual time: heartbeat + sequence +
// checksum, snapshot/delta sync, takeover on primary loss holding the
// last look (no blackout glitch in the VIRTUAL output), epoch fencing /
// split-brain guard, resync after partition, simulated link loss /
// latency / corruption. NO sockets, NO LAN, NO physical output: the
// "link" is a packet queue inside this process. Demo mode only.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace lumen::showsync {

struct ProgEntry { int fixture = 0; int attr = 0; int value = 0; };  // permille

struct ShowState {
    int cueListId = 1;
    int cueIndex = 0;          // position in cue stack
    int cueNumberX100 = 100;   // e.g. 250 = cue 2.50
    int cueProgress = 0;       // permille through current cue fade
    int nextCueIndex = 1;
    int executors[8] = {800, 0, 0, 0, 0, 0, 0, 0};  // permille levels
    int flashMask = 0;
    std::vector<ProgEntry> programmer;  // sorted by (fixture, attr)
    int grandMaster = 1000;    // permille
    bool blackout = false;
    bool operator==(const ShowState& o) const;
    std::string canonical() const;
    uint32_t checksum() const;
    uint32_t lookHash() const;  // virtual-output look (blackout => 0)
};

// Field-level diff between two show states (delta sync payload).
struct Delta {
    bool cue = false, executors = false, programmer = false, master = false;
    ShowState values;                       // new values for flagged groups
    std::vector<int> execChanged;           // executor indices changed
    std::vector<ProgEntry> progUpserts;
    std::vector<ProgEntry> progRemoves;     // fixture/attr keys removed
    int fieldCount = 0;
    bool empty() const { return fieldCount == 0; }
};
Delta diffStates(const ShowState& from, const ShowState& to);
void applyDelta(ShowState& s, const Delta& d);

enum class LinkFault { Up = 0, Down = 1, Loss = 2, Latency = 3, Corrupt = 4 };

struct NodeState {
    std::string id;            // "primary" / "backup" (fixed identities)
    std::string role;          // active / standby / fenced / crashed
    bool alive = true;
    int epoch = 1;
    ShowState show;
    long lastSyncSeq = 0;      // last applied sync sequence (standby)
    long edits = 0;
};

class ShowSyncSim {
public:
    ShowSyncSim();
    // Virtual time only; deterministic. dt clamped to [0, 60000] ms.
    bool tick(double dtMs);
    // Edits apply to the ACTIVE node (rejected when none/crashed).
    bool goNextCue();
    bool setCue(int index, int numberX100);
    bool setExecutor(int idx, int permille);
    bool setGrandMaster(int permille);
    bool setBlackout(bool on);
    bool programmerSet(int fixture, int attr, int permille);  // -1 clears
    bool undoEdit();           // undo last active-node edit (syncs as delta)
    // Edit a specific node if it believes it is active (split-brain tests:
    // a partitioned old primary still accepts local edits, fenced later).
    bool editNodeExecutor(const std::string& id, int idx, int permille);
    // Simulated link / node faults (labelled SIM; no real network).
    bool injectFault(LinkFault f);
    bool healLink();
    bool crashPrimary();       // active node dies (whichever holds epoch)
    bool restartCrashed();     // crashed node returns as standby, resyncs
    bool manualTakeover();     // standby promotes (epoch+1), old fenced
    // Persistence of the active show state + epoch/seq (scene save/load).
    std::string save() const;
    bool load(const std::string& json);
    std::string stateJson() const;
    std::string lastError() const { return error_; }
    // Accessors for tests.
    const NodeState& node(int i) const { return nodes_[i]; }
    double nowMs() const { return now_; }
    bool inSync() const;
    int divergenceFields() const;
    std::string activeId() const;
    long stat(const std::string& key) const;
    uint32_t virtualLookHash() const { return lookHash_; }
    bool heldLook() const { return held_; }
    std::string explain() const;  // AI-hook style explainability line

private:
    struct Packet {
        int from = 0, to = 1;
        int kind = 0;          // 0 heartbeat, 1 snapshot, 2 delta
        int epoch = 1;
        long seq = 0;          // sync sequence (snapshot/delta)
        long baseSeq = 0;      // delta base
        ShowState snapshot;
        Delta delta;
        uint32_t checksum = 0;
        double deliverAt = 0;
    };
    NodeState nodes_[2];
    std::vector<Packet> queue_;
    std::map<long, Packet> reorder_;   // standby out-of-order buffer
    double now_ = 0, lastHeartbeatSent_ = -1e9, lastSyncSent_ = -1e9;
    double lastActiveHeartbeatRx_ = 0, gapSince_ = -1;
    long syncSeq_ = 0;                 // active node's sync sequence
    ShowState lastSent_;               // delta base on active node
    bool dirty_ = true, standbyNeedsSnapshot_ = true;
    LinkFault fault_ = LinkFault::Up;
    long packetCounter_ = 0;
    uint32_t lookHash_ = 0, heldLookHash_ = 0;
    bool held_ = false;
    std::vector<ShowState> undo_;
    std::vector<std::string> events_;
    std::map<std::string, long> stats_;
    std::string error_;
    int activeIdx() const;
    int standbyIdx() const { return 1 - activeIdx(); }
    void log(const std::string& kind, const std::string& msg);
    void bump(const std::string& k, long n = 1) { stats_[k] += n; }
    bool editActive(ShowState next);
    void sendPacket(Packet p);
    void deliver(const Packet& p);
    void applySyncPacket(NodeState& n, const Packet& p);
    void promote(int idx, const std::string& why);
    void stepDown(int idx, int newEpoch, const std::string& why);
    void refreshLook();
};

}  // namespace lumen::showsync

extern "C" {
void* lumen_showsync_create_demo();
void lumen_showsync_destroy(void* h);
const char* lumen_showsync_state_json(void* h);
const char* lumen_showsync_last_error(void* h);
const char* lumen_showsync_save(void* h);
int lumen_showsync_load(void* h, const char* json);
int lumen_showsync_tick(void* h, double dtMs);
int lumen_showsync_go_next(void* h);
int lumen_showsync_set_executor(void* h, int idx, int permille);
int lumen_showsync_set_grand_master(void* h, int permille);
int lumen_showsync_set_blackout(void* h, int on);
int lumen_showsync_programmer_demo(void* h);
int lumen_showsync_undo(void* h);
int lumen_showsync_inject_fault(void* h, int fault);  // LinkFault code
int lumen_showsync_heal(void* h);
int lumen_showsync_crash_primary(void* h);
int lumen_showsync_restart(void* h);
int lumen_showsync_manual_takeover(void* h);
}

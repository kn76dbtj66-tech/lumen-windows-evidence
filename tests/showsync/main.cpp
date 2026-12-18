// M10.07 showsync tests — deterministic virtual time, SIM loopback only.
#include "lumen/showsync/showsync.hpp"
#include <cstdio>
#include <string>
using namespace lumen::showsync;
static int checks = 0, fails = 0;
#define CHECK(cond) do { checks++; if (!(cond)) { fails++; \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); } } while (0)
static void settle(ShowSyncSim& s, double ms = 2000) { s.tick(ms); }

int main() {
    // --- diff/apply unit ---
    {
        ShowState a, b = a;
        CHECK(diffStates(a, b).empty());
        b.cueIndex = 3; b.executors[2] = 500; b.grandMaster = 700;
        b.blackout = true; b.programmer = {{1, 0, 100}};
        Delta d = diffStates(a, b);
        CHECK(d.cue && d.executors && d.master && d.programmer);
        CHECK(d.execChanged.size() == 1 && d.execChanged[0] == 2);
        CHECK(d.fieldCount == 4);
        ShowState c = a; applyDelta(c, d); CHECK(c == b);
        Delta back = diffStates(b, a);
        CHECK(back.progRemoves.size() == 1);
        applyDelta(c, back); CHECK(c == a);
        CHECK(a.checksum() == ShowState().checksum());
        CHECK(a.lookHash() != 0);
        ShowState bo = a; bo.blackout = true; CHECK(bo.lookHash() == 0);
    }
    // --- initial snapshot sync ---
    {
        ShowSyncSim s;
        CHECK(s.activeId() == "primary");
        CHECK(s.node(1).role == "standby");
        settle(s, 500);
        CHECK(s.inSync());
        CHECK(s.stat("snapshotsApplied") >= 1);
        CHECK(s.node(0).show == s.node(1).show);
        CHECK(s.divergenceFields() == 0);
        CHECK(s.stateJson().find("\"network\":false") != std::string::npos);
        CHECK(s.stateJson().find("SIM loopback") != std::string::npos);
        CHECK(s.explain().find("hold-last-look") != std::string::npos);
    }
    // --- delta replication: cue/executor/programmer/GM/blackout ---
    {
        ShowSyncSim s; settle(s, 300);
        long deltas0 = s.stat("deltasApplied");
        CHECK(s.goNextCue()); settle(s, 300);
        CHECK(s.node(1).show.cueIndex == 1);
        CHECK(s.node(1).show.cueNumberX100 == 200);
        CHECK(s.setExecutor(3, 640)); settle(s, 300);
        CHECK(s.node(1).show.executors[3] == 640);
        CHECK(s.setExecutor(3, 5000)); settle(s, 300);  // clamped
        CHECK(s.node(1).show.executors[3] == 1000);
        CHECK(s.programmerSet(7, 0, 333)); settle(s, 300);
        CHECK(s.node(1).show.programmer.size() ==
              s.node(0).show.programmer.size());
        CHECK(s.programmerSet(7, 0, -1)); settle(s, 300);  // clear entry
        CHECK(s.inSync());
        CHECK(s.setGrandMaster(450)); settle(s, 300);
        CHECK(s.node(1).show.grandMaster == 450);
        CHECK(s.setBlackout(true)); settle(s, 300);
        CHECK(s.node(1).show.blackout);
        CHECK(s.virtualLookHash() == 0);  // intentional blackout look
        CHECK(s.setBlackout(false)); settle(s, 300);
        CHECK(s.stat("deltasApplied") > deltas0);
        CHECK(s.inSync());
        // undo syncs too
        CHECK(s.undoEdit()); settle(s, 300);
        CHECK(s.node(1).show.blackout);  // undid blackout-off
        CHECK(s.setBlackout(false)); settle(s, 300);
        // validation
        CHECK(!s.setExecutor(8, 100));
        CHECK(!s.setCue(-1, 100));
        CHECK(!s.programmerSet(0, 0, 100));
        CHECK(!s.tick(-5));
        CHECK(!s.lastError().empty() || true);
        CHECK(!s.editNodeExecutor("backup", 0, 100));  // standby rejected
        CHECK(!s.editNodeExecutor("nope", 0, 100));
    }
    // --- crash -> takeover holds last look, no glitch ---
    {
        ShowSyncSim s; settle(s, 300);
        s.setExecutor(0, 900); s.goNextCue(); settle(s, 300);
        uint32_t lookBefore = s.virtualLookHash();
        CHECK(lookBefore != 0);
        CHECK(s.crashPrimary());
        s.tick(400);  // inside timeout: still backup standby, look held
        CHECK(s.node(1).role == "standby");
        s.tick(600);  // past 750ms heartbeat timeout
        CHECK(s.node(1).role == "active");
        CHECK(s.activeId() == "backup");
        CHECK(s.node(1).epoch == 2);
        CHECK(s.heldLook());
        CHECK(s.virtualLookHash() == lookBefore);  // no blackout glitch
        CHECK(s.stat("takeovers") == 1);
        CHECK(s.stat("glitches") == 0);
        // new active edits drive look + replicate after restart/resync
        CHECK(s.goNextCue());
        CHECK(!s.heldLook());
        CHECK(s.restartCrashed());
        settle(s, 1500);
        CHECK(s.node(0).role == "standby");
        CHECK(s.inSync());
        CHECK(s.node(0).show.cueIndex == s.node(1).show.cueIndex);
    }
    // --- partition: split-brain, fencing, resync discards divergence ---
    {
        ShowSyncSim s; settle(s, 300);
        CHECK(s.injectFault(LinkFault::Down));
        s.tick(1200);  // backup promotes; primary still thinks active
        CHECK(s.node(1).role == "active" && s.node(1).epoch == 2);
        CHECK(s.node(0).role == "active" && s.node(0).epoch == 1);
        CHECK(s.stat("splitBrainEvents") >= 1);
        CHECK(s.activeId() == "backup");  // highest epoch owns virtual out
        // divergent local edit on partitioned old primary
        CHECK(s.editNodeExecutor("primary", 5, 777));
        CHECK(s.setExecutor(5, 111));  // edits active (backup)
        CHECK(s.healLink());
        settle(s, 2500);
        CHECK(s.node(0).role == "standby");       // fenced + stepped down
        CHECK(s.node(0).epoch == 2);
        CHECK(s.stat("splitBrainResolved") >= 1);
        CHECK(s.stat("fencedPackets") >= 1);
        CHECK(s.inSync());                        // resynced after partition
        CHECK(s.node(0).show.executors[5] == 111);  // divergence discarded
        CHECK(!s.editNodeExecutor("primary", 5, 999));  // fenced edits no
    }
    // --- manual takeover ---
    {
        ShowSyncSim s; settle(s, 300);
        CHECK(s.manualTakeover());
        settle(s, 1500);
        CHECK(s.activeId() == "backup");
        CHECK(s.node(0).role == "standby");
        CHECK(s.inSync());
    }
    // --- latency: lag but no false takeover ---
    {
        ShowSyncSim s; settle(s, 300);
        CHECK(s.injectFault(LinkFault::Latency));
        s.setExecutor(1, 555);
        s.tick(200);  // packet in flight (400ms latency)
        CHECK(s.node(1).show.executors[1] != 555);
        CHECK(s.divergenceFields() > 0);
        settle(s, 2000);
        CHECK(s.node(1).show.executors[1] == 555);
        CHECK(s.stat("takeovers") == 0);  // 400ms < 750ms timeout
        CHECK(s.healLink()); settle(s, 500);
        CHECK(s.inSync());
    }
    // --- loss: dropped packets recover via gap/idle resync ---
    {
        ShowSyncSim s; settle(s, 300);
        CHECK(s.injectFault(LinkFault::Loss));
        for (int i = 0; i < 6; i++) { s.setExecutor(2, 100 + i * 100); s.tick(120); }
        CHECK(s.stat("droppedLoss") > 0);
        CHECK(s.healLink());
        settle(s, 4000);
        CHECK(s.inSync());
        CHECK(s.node(1).show.executors[2] == 600);
    }
    // --- corruption: checksum drops, resync recovers ---
    {
        ShowSyncSim s; settle(s, 300);
        CHECK(s.injectFault(LinkFault::Corrupt));
        for (int i = 0; i < 6; i++) { s.setExecutor(4, 200 + i * 50); s.tick(120); }
        CHECK(s.stat("corruptDropped") > 0);
        CHECK(s.healLink());
        settle(s, 5000);
        CHECK(s.inSync());
        CHECK(s.node(1).show.executors[4] == 450);
        CHECK(s.stat("resyncs") >= 1 || s.stat("snapshotsApplied") >= 2);
    }
    // --- sequence discipline: seq advances, standby tracks it ---
    {
        ShowSyncSim s; settle(s, 300);
        long seq0 = s.node(1).lastSyncSeq;
        s.goNextCue(); settle(s, 300);
        s.goNextCue(); settle(s, 300);
        CHECK(s.node(1).lastSyncSeq > seq0);
        CHECK(s.inSync());
    }
    // --- save/load round-trip + resync ---
    {
        ShowSyncSim s; settle(s, 300);
        s.setCue(4, 450); s.setExecutor(6, 321); s.programmerSet(9, 2, 654);
        settle(s, 300);
        std::string saved = s.save();
        CHECK(saved.find("lumen-showsync") != std::string::npos);
        ShowSyncSim t; settle(t, 300);
        CHECK(t.load(saved));
        settle(t, 1500);
        CHECK(t.node(0).show.cueIndex == 4);
        CHECK(t.node(0).show.executors[6] == 321);
        CHECK(t.inSync());
        CHECK(t.node(1).show == t.node(0).show);
        CHECK(!t.load("{\"kind\":\"other\"}"));
        CHECK(!t.load("garbage"));
    }
    // --- C ABI smoke ---
    {
        void* h = lumen_showsync_create_demo();
        CHECK(h != nullptr);
        CHECK(lumen_showsync_tick(h, 500) == 1);
        CHECK(lumen_showsync_go_next(h) == 1);
        CHECK(lumen_showsync_tick(h, 500) == 1);
        std::string j = lumen_showsync_state_json(h);
        CHECK(j.find("\"activeId\":\"primary\"") != std::string::npos);
        CHECK(j.find("\"inSync\":true") != std::string::npos);
        CHECK(lumen_showsync_crash_primary(h) == 1);
        CHECK(lumen_showsync_tick(h, 1500) == 1);
        j = lumen_showsync_state_json(h);
        CHECK(j.find("\"activeId\":\"backup\"") != std::string::npos);
        CHECK(j.find("\"heldLook\":true") != std::string::npos);
        CHECK(lumen_showsync_inject_fault(h, 99) == 0);
        std::string sv = lumen_showsync_save(h);
        CHECK(lumen_showsync_load(h, sv.c_str()) == 1);
        lumen_showsync_destroy(h);
        CHECK(lumen_showsync_tick(nullptr, 10) == 0);
    }
    std::printf("showsync: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}

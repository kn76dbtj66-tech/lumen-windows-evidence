// S39.21 failover tests — virtual adapters only, deterministic sim clock.
#include "lumen/failover/failover.hpp"
#include <cmath>
#include <cstdio>
#include <string>
using namespace lumen::failover;
static int checks = 0, fails = 0;
#define CHECK(cond) do { ++checks; if (!(cond)) { ++fails; \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); } } while (0)
static bool near(double a, double b, double eps) { return std::abs(a - b) < eps; }

int main() {
    // Registry, roles, output default OFF.
    auto f = Failover::demo();
    CHECK(f.adapters().size() == 2);
    CHECK(f.primaryId() == "A" && f.backupId() == "B" && f.activeId() == "A");
    CHECK(!f.adapters()[0].outputEnabled && !f.adapters()[1].outputEnabled);
    CHECK(!f.outputLive() && f.outputChecksum() == 0);  // OFF until explicit
    CHECK(f.adapters()[0].universes.size() == 4);
    CHECK(!f.registerAdapter("A", "dup", {1}));
    CHECK(!f.registerAdapter("C", "bad", {0}));
    CHECK(!f.registerAdapter("C", "bad", {1, 1}));
    CHECK(f.registerAdapter("C", "Virtual C", {5}));
    CHECK(!f.setRoles("A", "A"));
    CHECK(!f.setOutputEnabled("ZZ", true));
    CHECK(f.state() == State::Normal && f.adapters()[0].healthy);

    // Sync model: drift estimation + phase/alignment + lock.
    Failover s;
    s.registerAdapter("A", "A", {1}); s.registerAdapter("B", "B", {1});
    s.setRoles("A", "B");
    s.setSimParams("A", 2, 1000, 0);    // +1000 ppm simulated
    s.setSimParams("B", 2, -1000, 1.0);
    for (int i = 0; i < 40; ++i) s.tickSimulation(25);
    CHECK(near(s.adapters()[0].driftPpm, 1000, 60));
    CHECK(near(s.adapters()[1].driftPpm, -1000, 60));
    CHECK(near(s.driftDeltaPpm(), 2000, 120));
    CHECK(s.frameAlignmentMs() > 2.0 && s.frameAlignmentMs() < 4.0);  // drift walks phase
    CHECK(!s.syncLocked());  // drift delta too large
    Failover s2 = Failover::demo();
    for (int i = 0; i < 20; ++i) s2.tickSimulation(25);
    CHECK(s2.syncLocked());
    CHECK(s2.checksumMatches() > 10 && s2.checksumMismatches() == 0);
    CHECK(s2.adapters()[0].latencyAvgMs > 0 && s2.adapters()[0].frames > 10);

    // Automatic failover timing on heartbeat loss (timeout 250 ms).
    auto g = Failover::demo();
    g.setOutputEnabled("A", true); g.setOutputEnabled("B", true);
    g.tickSimulation(500);
    CHECK(g.outputLive() && g.outputChecksum() != 0);
    double t0 = g.nowMs();
    g.injectFault("A", Fault::HeartbeatLoss);
    g.tickSimulation(75);
    CHECK(g.activeId() == "A");           // frame age 75 <= stall 100
    g.tickSimulation(50);                 // frame age 125 > stall 100
    CHECK(g.activeId() == "B" && g.state() == State::FailedOver);
    CHECK(g.nowMs() - t0 <= 150);
    CHECK(g.switchCount() == 1 && g.outputLive());
    bool logged = false;
    for (auto& e : g.events()) if (e.kind == "failover") logged = true;
    CHECK(logged);

    // Frame stall alone also fails over.
    auto h = Failover::demo();
    h.tickSimulation(500);
    h.injectFault("A", Fault::FrameStall);
    h.tickSimulation(150);
    CHECK(h.activeId() == "B");

    // Anti-flap hold-off: B faults right after failover, A recovered,
    // but auto switch back is deferred (blackout) until hold-off ends.
    auto k = Failover::demo();
    k.setOutputEnabled("A", true); k.setOutputEnabled("B", true);
    k.tickSimulation(500);
    k.injectFault("A", Fault::HeartbeatLoss);
    k.tickSimulation(300);
    CHECK(k.activeId() == "B" && k.switchCount() == 1);
    k.recover("A");
    k.injectFault("B", Fault::HeartbeatLoss);
    k.tickSimulation(300);                // B dead, A healthy, hold-off 2000
    CHECK(k.activeId() == "B" && k.state() == State::HoldOff);
    CHECK(k.blackout() && !k.outputLive() && k.outputChecksum() == 0);
    CHECK(k.switchCount() == 1);          // no flap
    for (int i = 0; i < 8; ++i) k.tickSimulation(250);  // pass hold-off
    CHECK(k.activeId() == "A" && k.state() == State::Normal);
    CHECK(k.switchCount() == 2);

    // Manual switch overrides hold-off; unhealthy target refused.
    auto m = Failover::demo();
    m.tickSimulation(500);
    CHECK(m.manualSwitch("B", m.nowMs()));
    CHECK(m.activeId() == "B" && m.state() == State::FailedOver);
    CHECK(!m.manualSwitch("B", m.nowMs()));  // already active
    m.injectFault("A", Fault::HeartbeatLoss);
    m.tickSimulation(300);
    CHECK(!m.manualSwitch("A", m.nowMs()));  // unhealthy refused
    CHECK(m.activeId() == "B");

    // Failback policy: manual by default, auto only after stable period.
    auto fb = Failover::demo();
    fb.tickSimulation(500);
    fb.injectFault("A", Fault::HeartbeatLoss);
    fb.tickSimulation(300);
    CHECK(fb.activeId() == "B");
    fb.recover("A");
    for (int i = 0; i < 24; ++i) fb.tickSimulation(250);  // 6 s healthy
    CHECK(fb.activeId() == "B");          // auto-failback OFF by default
    Config c = fb.config(); c.autoFailback = true; c.failbackStableMs = 1000;
    CHECK(fb.setConfig(c));
    fb.tickSimulation(250);
    CHECK(fb.activeId() == "A" && fb.state() == State::Normal);

    // Total loss => fail-safe blackout; recovery clears it.
    auto bl = Failover::demo();
    bl.setOutputEnabled("A", true); bl.setOutputEnabled("B", true);
    bl.tickSimulation(500);
    bl.injectFault("A", Fault::HeartbeatLoss);
    bl.injectFault("B", Fault::HeartbeatLoss);
    bl.tickSimulation(300);
    CHECK(bl.state() == State::Blackout && bl.blackout());
    CHECK(!bl.outputLive() && bl.outputChecksum() == 0);
    bl.recover("B");
    bl.tickSimulation(250);
    CHECK(bl.activeId() == "B" && !bl.blackout());

    // autoFailover OFF: no switch, blackout until manual.
    auto nf = Failover::demo();
    Config nc = nf.config(); nc.autoFailover = false; nf.setConfig(nc);
    nf.tickSimulation(500);
    nf.injectFault("A", Fault::HeartbeatLoss);
    nf.tickSimulation(300);
    CHECK(nf.activeId() == "A" && nf.blackout());
    CHECK(nf.manualSwitch("B", nf.nowMs()) && !nf.blackout());

    // Checksum mismatch alarm after threshold, clears on match.
    auto cs = Failover::demo();
    cs.tickSimulation(500);
    cs.injectFault("B", Fault::ChecksumCorrupt);
    cs.tickSimulation(25); cs.tickSimulation(25);
    CHECK(cs.checksumMismatches() == 2 && !cs.checksumAlarm());
    cs.tickSimulation(25);
    CHECK(cs.checksumAlarm() && cs.consecutiveMismatches() == 3);
    cs.recover("B");
    cs.tickSimulation(25);
    CHECK(!cs.checksumAlarm() && cs.consecutiveMismatches() == 0);

    // Config validation.
    Config bad = cs.config(); bad.holdOffMs = -1;
    CHECK(!cs.setConfig(bad));
    bad = cs.config(); bad.frameStallMs = 1;
    CHECK(!cs.setConfig(bad));

    // Persistence: JSON round-trip, atomic rejection, outputs OFF on load.
    auto p = Failover::demo();
    p.setOutputEnabled("A", true);
    Config pc = p.config(); pc.holdOffMs = 3500; pc.autoFailback = true;
    p.setConfig(pc);
    std::string json = p.saveJson();
    Failover q;
    CHECK(q.loadJson(json));
    CHECK(q.adapters().size() == 2 && q.primaryId() == "A");
    CHECK(near(q.config().holdOffMs, 3500, 0.01) && q.config().autoFailback);
    CHECK(!q.adapters()[0].outputEnabled);  // never restored ON
    std::string before = q.saveJson();
    CHECK(!q.loadJson("{broken"));
    CHECK(!q.loadJson("{\"version\":2}"));
    CHECK(!q.loadJson(json.substr(0, json.size() / 2)));
    CHECK(q.saveJson() == before);          // atomic: untouched on failure
    std::string tampered = json;
    auto pos = tampered.find("\"holdOffMs\":3500");
    CHECK(pos != std::string::npos);
    tampered.replace(pos, 16, "\"holdOffMs\":-99");
    CHECK(!q.loadJson(tampered) && q.saveJson() == before);

    // State JSON shape + C ABI.
    CHECK(p.stateJson().find("\"virtualOnly\":true") != std::string::npos);
    CHECK(p.stateJson().find("\"events\"") != std::string::npos);
    void* box = lumen_failover_create_demo();
    CHECK(box != nullptr);
    CHECK(lumen_failover_tick(box, 500) == 1);
    CHECK(lumen_failover_set_output(box, "A", 1) == 1);
    CHECK(lumen_failover_inject_fault(box, "A", 1) == 1);
    CHECK(lumen_failover_tick(box, 300) == 1);
    std::string st = lumen_failover_state_json(box);
    CHECK(st.find("\"activeId\":\"B\"") != std::string::npos);
    CHECK(lumen_failover_inject_fault(box, "A", 99) == 0);
    std::string saved = lumen_failover_save(box);
    CHECK(lumen_failover_load(box, saved.c_str()) == 1);
    lumen_failover_destroy(box);

    std::printf("failover tests: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}

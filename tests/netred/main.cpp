// S24.06 netred tests — dual-network SIM model only, seeded/deterministic.
#include "lumen/netred/netred.hpp"
#include <cmath>
#include <cstdio>
#include <string>
using namespace lumen::netred;
static int checks = 0, fails = 0;
#define CHECK(cond) do { ++checks; if (!(cond)) { ++fails; \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); } } while (0)

int main() {
    // Demo topology: A/B paths, split-universe routing table.
    auto m = NetRed::demo();
    CHECK(m.paths().size() == 2 && m.preferredId() == "A");
    CHECK(m.routes().size() == 4);
    CHECK(m.routes()[0].mode == RouteMode::Redundant);
    CHECK(m.routes()[2].mode == RouteMode::OnlyA);
    CHECK(m.routes()[3].mode == RouteMode::OnlyB);
    CHECK(m.linkState(0) == "up" && m.linkState(1) == "up");
    CHECK(m.stateJson().find("\"virtualOnly\":true") != std::string::npos);
    CHECK(m.stateJson().find("\"network\":false") != std::string::npos);

    // Redundant transmission: first arrival wins, duplicates suppressed.
    // Zero loss on both paths -> every redundant frame yields 1 accepted
    // + 1 duplicate; split universes yield accepted only.
    auto d = NetRed::demo();
    d.setPathParams("A", 1.0, 0.0, 0.0, 1000);
    d.setPathParams("B", 5.0, 0.0, 0.0, 1000);
    d.tick(1000); d.tick(10);  // 40 frames/universe + flush
    CHECK(d.accepted() == 160);
    CHECK(d.duplicatesSuppressed() == 80);       // U1+U2 second copies
    CHECK(d.lostFrames() == 0 && d.gaps() == 0);
    CHECK(d.paths()[0].delivered == 120);        // U1,U2,U3
    CHECK(d.paths()[1].delivered == 120);        // U1,U2,U4
    CHECK(d.paths()[0].latencyAvgMs < d.paths()[1].latencyAvgMs);
    CHECK(d.paths()[0].mbps > 0 && d.paths()[0].utilPct > 0);
    CHECK(d.paths()[0].utilPct < 1.0);           // 530B*40Hz*3U << 1Gbps

    // Determinism: same seed -> identical outcome.
    auto d2 = NetRed::demo();
    d2.setPathParams("A", 1.0, 0.0, 0.0, 1000);
    d2.setPathParams("B", 5.0, 0.0, 0.0, 1000);
    d2.tick(1000); d2.tick(10);
    CHECK(d2.accepted() == d.accepted() &&
          d2.duplicatesSuppressed() == d.duplicatesSuppressed());

    // Loss recovery: A loses everything (link down), B still delivers
    // redundant universes with zero accepted-frame loss; only-A U3 gaps.
    auto l = NetRed::demo();
    l.setPathParams("A", 1.0, 0.0, 0.0, 1000);
    l.setPathParams("B", 5.0, 0.0, 0.0, 1000);
    l.tick(500); l.tick(10);
    long acc0 = l.accepted();
    CHECK(l.setFault("A", Fault::LinkDown));
    l.tick(1000);
    CHECK(l.preferredId() == "B" && l.failovers() == 1);
    CHECK(l.accepted() - acc0 == 120);           // U1,U2 via B + U4; U3 lost
    CHECK(l.lostFrames() == 40);                 // only U3 frames
    CHECK(l.linkState(0) == "down" && l.paths()[0].health == 0);
    CHECK(l.recover("A"));
    l.tick(500);
    CHECK(l.linkState(0) != "down");

    // Failover timing: hard failure switches within one frame period.
    auto f = NetRed::demo();
    f.tick(500);
    double t0 = f.nowMs();
    f.setFault("A", Fault::LinkDown);
    f.tick(25);
    CHECK(f.preferredId() == "B" && f.nowMs() - t0 <= 25);
    bool logged = false;
    for (auto& e : f.events()) if (e.kind == "failover") logged = true;
    CHECK(logged);

    // Anti-flap: flapping A must not bounce preference back and forth.
    auto fl = NetRed::demo();
    fl.tick(500);
    fl.setFault("A", Fault::Flap);
    fl.tick(10000);
    CHECK(fl.preferredId() == "B");
    CHECK(fl.switches() <= 2);                   // holdoff+hysteresis+stable
    CHECK(fl.accepted() > 0);                    // B keeps delivering

    // Health preference: sustained latency spike on A (not down) moves
    // preference to B only after stable+holdoff, not instantly.
    auto h = NetRed::demo();
    h.setPathParams("A", 1.0, 0.0, 0.0, 1000);
    h.setPathParams("B", 3.0, 0.0, 0.0, 1000);
    h.tick(500);
    h.setFault("A", Fault::LatencySpike);
    h.tick(100);
    CHECK(h.preferredId() == "A");               // stable window not met
    h.tick(3000);
    CHECK(h.preferredId() == "B" && h.failovers() == 0);  // soft switch
    CHECK(h.paths()[0].health < h.paths()[1].health);

    // Loss burst degrades health but redundant path covers delivery.
    auto lb = NetRed::demo();
    lb.setPathParams("B", 3.0, 0.0, 0.0, 1000);
    lb.tick(250);
    lb.setFault("A", Fault::LossBurst);
    long acc1 = lb.accepted();
    lb.tick(2000);
    CHECK(lb.paths()[0].health <= 45);
    CHECK(lb.accepted() - acc1 >= 200);          // U1,U2,U4 keep flowing

    // Loop detection: looped copies quarantined, alarm, recover clears.
    auto lp = NetRed::demo();
    lp.setPathParams("A", 1.0, 0.0, 0.0, 1000);
    lp.setPathParams("B", 5.0, 0.0, 0.0, 1000);
    lp.setFault("A", Fault::Loop);
    lp.tick(1000);
    CHECK(lp.loopDetected() > 0 && lp.loopAlarm());
    CHECK(lp.paths()[0].quarantined);
    CHECK(lp.preferredId() == "B");
    CHECK(lp.recover("A") && !lp.paths()[0].quarantined && !lp.loopAlarm());
    // Static topology loop rejected, old chain kept.
    CHECK(!lp.setPathNodes("A", {"console", "sw1", "sw1", "node"}));
    CHECK(lp.paths()[0].nodes.size() == 3);
    CHECK(lp.setPathNodes("A", {"console", "sw1", "sw2", "node"}));

    // Manual preference validation.
    auto mp = NetRed::demo();
    mp.tick(250);
    CHECK(mp.setPreferred("B") && mp.preferredId() == "B");
    mp.setFault("A", Fault::LinkDown);
    CHECK(!mp.setPreferred("A"));
    CHECK(!mp.setPreferred("ZZ"));
    CHECK(!mp.setFault("ZZ", Fault::LinkDown));
    CHECK(!mp.setPathParams("A", -1, 0, 0, 1000));
    CHECK(!mp.setPathParams("A", 1, 0, 101, 1000));
    CHECK(!mp.setRoute(0, RouteMode::Redundant));
    CHECK(mp.setRoute(5, RouteMode::OnlyB) && mp.routes().size() == 5);
    CHECK(mp.removeRoute(5) && !mp.removeRoute(5));
    CHECK(!mp.sendFrame(99));

    // Total loss: both down -> frames lost, gaps on recovery.
    auto tl = NetRed::demo();
    tl.setPathParams("A", 1.0, 0.0, 0.0, 1000);
    tl.setPathParams("B", 5.0, 0.0, 0.0, 1000);
    tl.tick(250);
    tl.setFault("A", Fault::LinkDown);
    tl.setFault("B", Fault::LinkDown);
    long lost0 = tl.lostFrames();
    tl.tick(500);
    CHECK(tl.lostFrames() - lost0 == 80);        // 4 universes * 20 frames
    tl.recover("A"); tl.recover("B");
    tl.tick(250);
    CHECK(tl.gaps() > 0);

    // Persistence: JSON round-trip + atomic rejection of bad input.
    auto p = NetRed::demo();
    p.setPathParams("A", 2.5, 0.3, 0.5, 100);
    p.setRoute(7, RouteMode::OnlyA);
    p.setPreferred("B");
    std::string saved = p.saveJson();
    auto q = NetRed::demo();
    CHECK(q.loadJson(saved));
    CHECK(q.preferredId() == "B" && q.routes().size() == 5);
    CHECK(std::abs(q.paths()[0].baseLatencyMs - 2.5) < 1e-9);
    CHECK(q.paths()[0].capacityMbps == 100);
    CHECK(q.saveJson() == saved);
    std::string before = q.saveJson();
    CHECK(!q.loadJson("{not json"));
    CHECK(!q.loadJson("{\"version\":2}"));
    CHECK(!q.loadJson(saved + "junk"));
    CHECK(!q.loadJson("{\"version\":1,\"paths\":[],\"routes\":[]}"));
    CHECK(q.saveJson() == before);               // atomic: untouched
    // Loaded model still runs.
    q.tick(500);
    CHECK(q.accepted() > 0);

    // C ABI smoke.
    void* hnd = lumen_netred_create_demo();
    CHECK(hnd != nullptr);
    CHECK(lumen_netred_tick(hnd, 500) == 1);
    CHECK(std::string(lumen_netred_state_json(hnd)).find("preferred") !=
          std::string::npos);
    CHECK(lumen_netred_set_fault(hnd, "A", 1) == 1);
    CHECK(lumen_netred_tick(hnd, 100) == 1);
    CHECK(std::string(lumen_netred_state_json(hnd)).find("\"preferred\":\"B\"") !=
          std::string::npos);
    CHECK(lumen_netred_recover(hnd, "A") == 1);
    CHECK(lumen_netred_set_route(hnd, 9, 0) == 1);
    CHECK(lumen_netred_set_fault(hnd, "A", 99) == 0);
    std::string sv = lumen_netred_save(hnd);
    CHECK(lumen_netred_load(hnd, sv.c_str()) == 1);
    lumen_netred_destroy(hnd);

    std::printf("netred tests: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}

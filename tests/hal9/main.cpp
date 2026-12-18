// LUMEN hal9 tests: power planning, bandwidth planning, cable planning.
// Planning/arithmetic data only -- no device, socket, relay, cable test,
// transmit, or output enabling.
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "lumen/hal9/hal9.hpp"

using namespace lumen::hal9;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::fabs((a) - (b)) < (eps))

static bool hasIssue(const std::vector<lumen::hal2::Issue>& v, const char* code) {
    for (const auto& i : v) if (i.code == code) return true;
    return false;
}

// ---------------- power ----------------
static PowerLoad load(const char* id, const char* circuit, double watts) {
    PowerLoad l;
    l.id = id;
    l.circuitId = circuit;
    l.watts = watts;
    l.powerFactor = 1.0;
    return l;
}

static void testPowerArithmetic() {
    CHECK_NEAR(apparentPowerVA(950.0, 0.95), 1000.0, 1e-9);
    CHECK(apparentPowerVA(0.0, 0.9) == 0.0);
    CHECK(apparentPowerVA(-5.0, 0.9) == 0.0);
    CHECK_NEAR(apparentPowerVA(100.0, 2.0), 100.0, 1e-9);   // pf clamped to 1
    CHECK_NEAR(currentA(2300.0, 1.0, 230.0), 10.0, 1e-9);
    CHECK(currentA(2300.0, 1.0, 0.0) == 0.0);
    CHECK_NEAR(voltageDropV(10.0, 25.0, 2.5), 3.5, 1e-9);
    CHECK(voltageDropV(10.0, 25.0, 0.0) == 0.0);
    CHECK_NEAR(requiredSectionMm2(10.0, 25.0, 230.0, 3.0), 1.5, 1e-9);
    CHECK_NEAR(requiredSectionMm2(10.0, 25.0, 230.0, 1.0), 4.0, 1e-9);
    CHECK(requiredSectionMm2(500.0, 500.0, 230.0, 1.0) == 0.0);
    CHECK(std::string(loadKindName(LoadKind::Console)) == "console");
    CHECK(std::string(circuitVerdictName(CircuitVerdict::TripRisk)) == "trip-risk");
}

static void testCircuitEvaluation() {
    Circuit c;
    c.id = "c1";  // 16 A, 230 V, derate 0.8 -> 2944 VA
    auto two = load("wash", "c1", 1000.0);
    two.quantity = 2;
    const auto ok = evaluateCircuit(c, {two});
    CHECK_NEAR(ok.capacityVA, 2944.0, 1e-9);
    CHECK_NEAR(ok.peakWatts, 2000.0, 1e-9);
    CHECK_NEAR(ok.currentAmps, 2000.0 / 230.0, 1e-9);
    CHECK(ok.verdict == CircuitVerdict::Comfortable);
    CHECK(ok.issues.empty());
    CHECK(ok.headroomVA > 900.0);

    auto dimmed = load("dim", "c1", 1000.0);
    dimmed.dutyCycle = 0.25;
    const auto avg = evaluateCircuit(c, {dimmed});
    CHECK_NEAR(avg.averageWatts, 250.0, 1e-9);
    CHECK_NEAR(avg.peakWatts, 1000.0, 1e-9);  // peak ignores duty

    const auto tight = evaluateCircuit(c, {load("t", "c1", 2600.0)});
    CHECK(tight.verdict == CircuitVerdict::Tight);
    CHECK(hasIssue(tight.issues, "power.circuit-tight"));

    const auto over = evaluateCircuit(c, {load("o", "c1", 3200.0)});
    CHECK(over.verdict == CircuitVerdict::Overloaded);
    CHECK(hasIssue(over.issues, "power.circuit-overloaded"));
    CHECK(over.headroomVA < 0.0);

    auto surge = load("led-wall", "c1", 1000.0);
    surge.inrushMultiplier = 15.0;
    const auto trip = evaluateCircuit(c, {surge});
    CHECK(trip.verdict == CircuitVerdict::TripRisk);
    CHECK(hasIssue(trip.issues, "power.inrush-trip-risk"));
    CHECK_NEAR(trip.inrushFraction, 15000.0 / 230.0 / 16.0, 1e-9);

    auto surge2 = load("s2", "c1", 1000.0);
    surge2.inrushMultiplier = 8.0;  // 2.17x breaker: warning, not trip-risk
    const auto warn = evaluateCircuit(c, {surge2});
    CHECK(hasIssue(warn.issues, "power.inrush-high"));
    CHECK(warn.verdict == CircuitVerdict::Comfortable);

    Circuit longRun = c;
    longRun.cableLengthM = 100.0;
    longRun.cableMm2 = 1.5;
    const auto drop = evaluateCircuit(longRun, {load("d", "c1", 2300.0)});  // 10 A
    CHECK_NEAR(drop.dropV, 2.0 * 100.0 * 0.0175 * 10.0 / 1.5, 1e-9);
    CHECK(hasIssue(drop.issues, "power.voltage-drop-high"));
    CHECK(drop.verdict == CircuitVerdict::Tight);

    Circuit three = c;
    three.phases = 3;
    three.breakerAmps = 32.0;
    const auto tp = evaluateCircuit(three, {load("x", "c1", 6900.0)});
    CHECK_NEAR(tp.capacityVA, 230.0 * 32.0 * 3.0 * 0.8, 1e-9);
    CHECK_NEAR(tp.currentAmps, 10.0, 1e-9);

    Circuit bad = c;
    bad.phases = 2;
    CHECK(hasIssue(evaluateCircuit(bad, {}).issues, "power.bad-phases"));
    Circuit dead = c;
    dead.breakerAmps = 0.0;
    CHECK(hasIssue(evaluateCircuit(dead, {}).issues, "power.bad-circuit"));
    const auto empty = evaluateCircuit(c, {});
    CHECK(empty.verdict == CircuitVerdict::Comfortable);
    CHECK(empty.loadFraction == 0.0);
}

static void testPhaseBalance() {
    std::vector<PowerLoad> loads;
    for (int i = 0; i < 6; ++i) loads.push_back(load(("l" + std::to_string(i)).c_str(), "c", 300.0));
    const auto even = balancePhases(loads);
    CHECK_NEAR(even.imbalancePercent, 0.0, 1e-9);
    for (double w : even.phaseWatts) CHECK_NEAR(w, 600.0, 1e-9);
    CHECK(even.assignments.size() == 6);

    const auto skew = balancePhases({load("a", "c", 900.0), load("b", "c", 600.0),
                                     load("c1", "c", 300.0), load("d", "c", 300.0)});
    CHECK_NEAR(skew.phaseWatts[0], 900.0, 1e-9);
    CHECK_NEAR(skew.phaseWatts[1], 600.0, 1e-9);
    CHECK_NEAR(skew.phaseWatts[2], 600.0, 1e-9);
    CHECK_NEAR(skew.imbalancePercent, 100.0 * 300.0 / 700.0, 1e-9);
    // Input order preserved in assignments.
    CHECK(skew.assignments[0].loadId == "a" && skew.assignments[0].phase == 1);

    const auto none = balancePhases({});
    CHECK(none.imbalancePercent == 0.0);
    CHECK(none.assignments.empty());
    // Quantity counts as one indivisible group.
    auto group = load("g", "c", 500.0);
    group.quantity = 2;
    const auto g = balancePhases({group, load("h", "c", 500.0)});
    CHECK_NEAR(g.phaseWatts[0], 1000.0, 1e-9);
}

static void testUps() {
    UpsSpec ups;  // 1500 VA, 500 Wh, eff .9, DoD .8, aging .9
    auto console = load("console", "c1", 162.0);
    console.quantity = 2;
    console.critical = true;
    console.onUps = true;
    const auto e = evaluateUps(ups, {console});
    CHECK_NEAR(e.loadWatts, 324.0, 1e-9);
    CHECK_NEAR(e.usableWh, 324.0, 1e-9);
    CHECK_NEAR(e.runtimeMinutes, 60.0, 1e-9);
    CHECK(e.meetsTarget);
    CHECK_NEAR(requiredBatteryWh(324.0, 60.0, ups), 500.0, 1e-9);
    CHECK(requiredBatteryWh(0.0, 60.0, ups) == 0.0);
    CHECK_NEAR(e.requiredBatteryWh, 324.0 * (10.0 / 60.0) / 0.648, 1e-9);

    UpsSpec small = ups;
    small.ratingVA = 300.0;
    small.batteryWh = 50.0;
    small.targetMinutes = 30.0;
    const auto bad = evaluateUps(small, {console});
    CHECK(hasIssue(bad.issues, "power.ups-overloaded"));
    CHECK(hasIssue(bad.issues, "power.ups-runtime-short"));
    CHECK(!bad.meetsTarget);

    auto decor = load("decor", "c1", 50.0);
    decor.onUps = true;  // not critical
    CHECK(hasIssue(evaluateUps(ups, {decor}).issues, "power.noncritical-on-ups"));
    const auto idle = evaluateUps(ups, {});
    CHECK(idle.loadWatts == 0.0);
    CHECK(idle.meetsTarget);
    UpsSpec noBatt = ups;
    noBatt.batteryWh = 0.0;
    CHECK(hasIssue(evaluateUps(noBatt, {console}).issues, "power.ups-no-battery"));
}

static void testPowerPlan() {
    PowerPlan plan;
    std::string err;
    Circuit c1; c1.id = "c1";
    Circuit c2; c2.id = "c2";
    CHECK(plan.addCircuit(c1, &err));
    CHECK(plan.addCircuit(c2));
    CHECK(!plan.addCircuit(c1, &err));
    CHECK(!err.empty());
    Circuit badId; badId.id = "Bad Id!";
    CHECK(!plan.addCircuit(badId));
    auto crit = load("console", "c1", 300.0);
    crit.critical = true;
    CHECK(plan.addLoad(crit));
    CHECK(!plan.addLoad(crit));
    CHECK(plan.addLoad(load("wash", "c2", 2000.0)));
    CHECK(plan.addLoad(load("ghost", "nowhere", 100.0)));
    CHECK_NEAR(plan.totalPeakWatts(), 2400.0, 1e-9);
    CHECK_NEAR(plan.criticalPeakWatts(), 300.0, 1e-9);
    CHECK(plan.worstCircuitId().value_or("") == "c2");
    CHECK(plan.loadsOn("c1").size() == 1);
    CHECK(plan.findCircuit("c1") != nullptr);
    CHECK(plan.findCircuit("nope") == nullptr);

    const auto issues = plan.validate();
    CHECK(hasIssue(issues, "power.unknown-circuit"));
    CHECK(hasIssue(issues, "power.critical-single-circuit"));
    UpsSpec ups;
    CHECK(hasIssue(plan.validate(&ups), "power.critical-not-on-ups"));

    PowerPlan empty;
    CHECK(!empty.worstCircuitId().has_value());
    CHECK(empty.summary().find("0 circuits") != std::string::npos);
    CHECK(plan.summary(&ups).find("UPS:") != std::string::npos);
    CHECK(plan.toCsv().find("circuit,breaker_a") == 0);
    CHECK(plan.removeLoad("ghost"));
    CHECK(!plan.removeLoad("ghost"));
    CHECK(plan.removeCircuit("c2"));
    CHECK(hasIssue(plan.validate(), "power.unknown-circuit"));  // wash now dangling

    PowerPlan invalid;
    Circuit c; c.id = "c1";
    CHECK(invalid.addCircuit(c));
    auto weird = load("w", "c1", -10.0);
    weird.quantity = 0;
    weird.powerFactor = 1.5;
    weird.dutyCycle = 2.0;
    weird.inrushMultiplier = 0.5;
    CHECK(invalid.addLoad(weird));
    const auto wi = invalid.validate();
    CHECK(hasIssue(wi, "power.bad-quantity"));
    CHECK(hasIssue(wi, "power.bad-watts"));
    CHECK(hasIssue(wi, "power.bad-power-factor"));
    CHECK(hasIssue(wi, "power.bad-duty"));
    CHECK(hasIssue(wi, "power.inrush-below-one"));
}

// ---------------- bandwidth ----------------
static UniverseStream stream(const char* id, const char* link) {
    UniverseStream s;
    s.id = id;
    s.linkId = link;
    return s;  // sACN, 512 slots, 40 Hz, multicast
}

static void testBandwidthArithmetic() {
    CHECK(frameBytes(StreamProtocol::ArtNet, 512) == 596);
    CHECK(frameBytes(StreamProtocol::Sacn, 512) == 704);
    CHECK(frameBytes(StreamProtocol::Sacn, 512, true) == 708);
    CHECK(frameBytes(StreamProtocol::GenericUdp, 0) == 66);
    CHECK(frameBytes(StreamProtocol::Sacn, 999) == 704);   // slots clamped
    CHECK(frameBytes(StreamProtocol::Sacn, -5) == 192);
    CHECK_NEAR(streamBitsPerSecond(StreamProtocol::Sacn, 512, 40.0), 225280.0, 1e-9);
    CHECK(streamBitsPerSecond(StreamProtocol::Sacn, 512, 0.0) == 0.0);
    CHECK(std::string(streamProtocolName(StreamProtocol::ArtNet)) == "art-net");
    CHECK(std::string(linkVerdictName(LinkVerdict::Saturated)) == "saturated");

    NetworkLink link;
    link.id = "foh";
    link.capacityMbps = 100.0;
    CHECK(effectiveCopies(stream("u1", "foh"), link) == 1);
    NetworkLink noSnoop = link;
    noSnoop.igmpSnooping = false;
    CHECK(effectiveCopies(stream("u1", "foh"), noSnoop) == 8);  // floodPorts
    auto uni = stream("u2", "foh");
    uni.multicast = false;
    uni.destinations = 4;
    CHECK(effectiveCopies(uni, link) == 4);
    CHECK_NEAR(streamMbpsOnLink(stream("u1", "foh"), link), 0.22528, 1e-9);
    CHECK_NEAR(streamMbpsOnLink(uni, link), 4.0 * 0.22528, 1e-9);
    CHECK(maxUniverses(link, StreamProtocol::Sacn, 512, 40.0) == 310);
    NetworkLink gig = link;
    gig.capacityMbps = 1000.0;
    CHECK(maxUniverses(gig, StreamProtocol::Sacn, 512, 40.0) == 3107);
    CHECK(maxUniverses(link, StreamProtocol::Sacn, 512, 0.0) == 0);
    // Inversion sanity: 310 fit under target, 311 do not.
    std::vector<UniverseStream> many;
    for (int i = 0; i < 310; ++i) many.push_back(stream(("u" + std::to_string(i)).c_str(), "foh"));
    CHECK(evaluateLink(link, many).utilisation <= 0.7);
    many.push_back(stream("u310", "foh"));
    CHECK(evaluateLink(link, many).utilisation > 0.7);
}

static void testLinkEvaluation() {
    NetworkLink link;
    link.id = "foh";
    link.capacityMbps = 100.0;
    auto make = [](int n) {
        std::vector<UniverseStream> v;
        for (int i = 0; i < n; ++i) v.push_back(stream(("u" + std::to_string(i)).c_str(), "foh"));
        return v;
    };
    const auto comfy = evaluateLink(link, make(10));
    CHECK(comfy.verdict == LinkVerdict::Comfortable);
    CHECK(comfy.issues.empty());
    CHECK_NEAR(comfy.packetsPerSecond, 400.0, 1e-9);
    CHECK(comfy.headroomMbps > 60.0);

    const auto tight = evaluateLink(link, make(350));  // 78.8 Mbps
    CHECK(tight.verdict == LinkVerdict::Tight);
    CHECK(hasIssue(tight.issues, "bw.link-over-target"));
    const auto saturated = evaluateLink(link, make(420));  // 94.6 Mbps
    CHECK(saturated.verdict == LinkVerdict::Saturated);
    const auto over = evaluateLink(link, make(500));  // 112.6 Mbps
    CHECK(over.verdict == LinkVerdict::OverCapacity);
    CHECK(hasIssue(over.issues, "bw.link-over-capacity"));

    NetworkLink noSnoop = link;
    noSnoop.igmpSnooping = false;
    const auto flooded = evaluateLink(noSnoop, make(10));
    CHECK(hasIssue(flooded.issues, "bw.multicast-flooding"));
    CHECK_NEAR(flooded.totalMbps, 8.0 * comfy.totalMbps, 1e-9);

    NetworkLink smallMtu = link;
    smallMtu.mtuBytes = 500;
    CHECK(hasIssue(evaluateLink(smallMtu, make(1)).issues, "bw.mtu-fragmentation"));
    CHECK(!hasIssue(evaluateLink(link, make(1)).issues, "bw.mtu-fragmentation"));

    auto bad = stream("bad", "foh");
    bad.slots = 600;
    bad.refreshHz = 120.0;
    const auto bi = evaluateLink(link, {bad}).issues;
    CHECK(hasIssue(bi, "bw.bad-slots"));
    CHECK(hasIssue(bi, "bw.refresh-very-high"));
    auto noDest = stream("nd", "foh");
    noDest.multicast = false;
    noDest.destinations = 0;
    CHECK(hasIssue(evaluateLink(link, {noDest}).issues, "bw.no-destinations"));
    auto fanout = stream("fan", "foh");
    fanout.multicast = false;
    fanout.destinations = 6;
    CHECK(hasIssue(evaluateLink(link, {fanout}).issues, "bw.consider-multicast"));
    NetworkLink dead = link;
    dead.capacityMbps = 0.0;
    CHECK(hasIssue(evaluateLink(dead, make(1)).issues, "bw.bad-capacity"));
}

static void testBandwidthPlan() {
    BandwidthPlan plan;
    std::string err;
    NetworkLink a; a.id = "a"; a.capacityMbps = 100.0;
    NetworkLink b; b.id = "b"; b.capacityMbps = 1000.0;
    CHECK(plan.addLink(a, &err));
    CHECK(plan.addLink(b));
    CHECK(!plan.addLink(a, &err));
    CHECK(plan.addStream(stream("u1", "a")));
    CHECK(!plan.addStream(stream("u1", "a")));
    CHECK(plan.addStream(stream("u2", "b")));
    CHECK(plan.addStream(stream("ghost", "nowhere")));
    CHECK_NEAR(plan.totalMbps(), 2.0 * 0.22528, 1e-9);
    CHECK(plan.worstLinkId().value_or("") == "a");
    CHECK(plan.streamsOn("a").size() == 1);
    CHECK(hasIssue(plan.validate(), "bw.unknown-link"));

    SwitchFabric fabric;
    fabric.backplaneGbps = 1.5;  // links sum to 1.1 Gbps
    const auto fe = plan.evaluateFabric(fabric);
    CHECK_NEAR(fe.summedLinkGbps, 1.1, 1e-9);
    CHECK(fe.withinTarget);
    fabric.backplaneGbps = 1.0;
    const auto fe2 = plan.evaluateFabric(fabric);
    CHECK(!fe2.withinTarget);
    CHECK(hasIssue(fe2.issues, "bw.fabric-oversubscribed"));
    fabric.backplaneGbps = 0.0001;
    CHECK(hasIssue(plan.evaluateFabric(fabric).issues, "bw.fabric-load-over-backplane"));

    const auto doubled = plan.withRefreshScale(2.0);
    CHECK_NEAR(doubled.totalMbps(), 2.0 * plan.totalMbps(), 1e-9);
    CHECK_NEAR(plan.withRefreshScale(-1.0).totalMbps(), plan.totalMbps(), 1e-9);
    CHECK(plan.summary().find("Bandwidth plan") == 0);
    CHECK(plan.toCsv().find("link,capacity_mbps") == 0);
    CHECK(plan.removeStream("ghost"));
    CHECK(!plan.removeStream("ghost"));
    CHECK(plan.removeLink("b"));
    CHECK(hasIssue(plan.validate(), "bw.unknown-link"));  // u2 dangling
    BandwidthPlan empty;
    CHECK(!empty.worstLinkId().has_value());
    CHECK(empty.totalMbps() == 0.0);
}

// ---------------- cable ----------------
static CableStock stock(const char* id, double lengthM, int qty) {
    CableStock s;
    s.id = id;
    s.lengthM = lengthM;
    s.quantity = qty;
    return s;  // DMX XLR5/XLR5, good, tested
}
static CableDemand demand(const char* id, double minLengthM, int qty, bool critical = false) {
    CableDemand d;
    d.id = id;
    d.minLengthM = minLengthM;
    d.quantity = qty;
    d.critical = critical;
    return d;
}

static void testCableBasics() {
    CHECK(adapterExists(Connector::Xlr5, Connector::Xlr5));
    CHECK(adapterExists(Connector::Xlr5, Connector::Xlr3));
    CHECK(adapterExists(Connector::Ethercon, Connector::Rj45));
    CHECK(adapterExists(Connector::FibreLc, Connector::FibreSc));
    CHECK(!adapterExists(Connector::Xlr5, Connector::Rj45));
    CHECK(!adapterExists(Connector::UsbC, Connector::Xlr3));
    CHECK_NEAR(runLimitM(CableKind::Ethernet), 100.0, 1e-9);
    CHECK(runLimitM(CableKind::Power) == 0.0);
    CHECK(std::string(connectorName(Connector::Ethercon)) == "ethercon");
    CHECK(std::string(cableConditionName(CableCondition::Worn)) == "worn");

    CableStock mixed = stock("m", 10.0, 1);
    mixed.endB = Connector::Xlr3;
    CableDemand swapped = demand("d", 5.0, 1);
    swapped.endA = Connector::Xlr3;  // unordered ends
    int adapters = -1;
    CHECK(connectorsMatch(mixed, swapped, false, &adapters));
    CHECK(adapters == 0);

    CableStock xlr3 = stock("x3", 10.0, 1);
    xlr3.endA = xlr3.endB = Connector::Xlr3;
    CHECK(connectorsMatch(xlr3, demand("d", 5.0, 1), true, &adapters));
    CHECK(adapters == 2);
    CHECK(!connectorsMatch(xlr3, demand("d", 5.0, 1), false));

    const auto eth = evaluateRun(CableKind::Ethernet, 150.0);
    CHECK(!eth.withinLimit);
    CHECK(eth.repeatersNeeded == 1);
    CHECK(hasIssue(eth.issues, "cable.run-too-long"));
    CHECK(evaluateRun(CableKind::Ethernet, 250.0).repeatersNeeded == 2);
    CHECK(evaluateRun(CableKind::Usb, 6.0).repeatersNeeded == 1);
    CHECK(evaluateRun(CableKind::Dmx, 300.0).withinLimit);
    CHECK(evaluateRun(CableKind::Dmx, 301.0).repeatersNeeded == 1);
    CHECK(evaluateRun(CableKind::Power, 1000.0).withinLimit);
    CHECK(hasIssue(evaluateRun(CableKind::Ethernet, 95.0).issues, "cable.run-near-limit"));
    CHECK(hasIssue(evaluateRun(CableKind::Dmx, -1.0).issues, "cable.bad-length"));
}

static void testCutPlan() {
    const auto perfect = planCuts({60, 40, 60, 40}, 100.0);
    CHECK(perfect.reels.size() == 2);
    CHECK_NEAR(perfect.wasteM, 0.0, 1e-9);
    CHECK_NEAR(perfect.utilisation, 1.0, 1e-9);
    CHECK(perfect.unplaced.empty());

    const auto ffd = planCuts({70, 70, 30}, 100.0);
    CHECK(ffd.reels.size() == 2);
    CHECK_NEAR(ffd.wasteM, 30.0, 1e-9);
    CHECK_NEAR(ffd.utilisation, 0.85, 1e-9);

    const auto kerf = planCuts({5, 5}, 10.0, 0.1);
    CHECK(kerf.reels.size() == 2);  // 5.1 + 5.1 > 10
    const auto noKerf = planCuts({5, 5}, 10.0);
    CHECK(noKerf.reels.size() == 1);

    const auto bad = planCuts({150, -1, 0, 50}, 100.0);
    CHECK(bad.unplaced.size() == 3);
    CHECK(bad.reels.size() == 1);
    const auto noReel = planCuts({10, 20}, 0.0);
    CHECK(noReel.unplaced.size() == 2);
    CHECK(noReel.reels.empty());
    const auto empty = planCuts({}, 100.0);
    CHECK(empty.reels.empty());
    CHECK(empty.utilisation == 0.0);
}

static void testCableAllocation() {
    CablePlan plan;
    std::string err;
    CHECK(plan.addStock(stock("dmx10", 10.0, 2), &err));
    CHECK(plan.addStock(stock("dmx20", 20.0, 2)));
    CHECK(!plan.addStock(stock("dmx10", 10.0, 1), &err));
    CHECK(plan.addDemand(demand("short", 8.0, 2, true)));
    CHECK(plan.addDemand(demand("long", 15.0, 1)));
    CHECK(!plan.addDemand(demand("long", 15.0, 1)));
    const auto alloc = plan.allocate();
    CHECK(alloc.fullyMet());
    CHECK(alloc.allocatedCables == 3);
    CHECK(alloc.demandedCables == 3);
    CHECK_NEAR(alloc.totalSlackM, 2.0 * 2.0 + 5.0, 1e-9);  // best fit: 10s then 20
    CHECK(alloc.lines.size() == 2);
    CHECK(alloc.lines[0].stockId == "dmx10");  // critical demand first
    CHECK(plan.usableCables(CableKind::Dmx) == 4);
    CHECK(plan.usableCables(CableKind::Ethernet) == 0);
    const auto ratio = plan.spareRatio(CableKind::Dmx);
    CHECK(ratio.has_value());
    CHECK_NEAR(*ratio, 1.0 / 3.0, 1e-9);  // 1 spare / 3 allocated
    CHECK(!plan.spareRatio(CableKind::Fibre).has_value());
    // Allocation does not mutate.
    CHECK(plan.allocate().allocatedCables == 3);
    CHECK(plan.applyAllocation(alloc) == 3);
    CHECK(!plan.allocate().fullyMet());  // only one 20 m left

    // Critical beats alphabetical; damaged/worn rules.
    CablePlan scarce;
    CHECK(scarce.addStock(stock("only", 10.0, 1)));
    CHECK(scarce.addDemand(demand("a-decor", 5.0, 1)));
    CHECK(scarce.addDemand(demand("z-show", 5.0, 1, true)));
    const auto scarceAlloc = scarce.allocate();
    CHECK(scarceAlloc.allocatedCables == 1);
    CHECK(scarceAlloc.lines[0].demandId == "z-show");
    CHECK(scarceAlloc.unmetDemandIds.size() == 1);
    CHECK(scarceAlloc.unmetDemandIds[0] == "a-decor");

    CablePlan worn;
    auto wornStock = stock("worn10", 10.0, 1);
    wornStock.condition = CableCondition::Worn;
    auto deadStock = stock("dead10", 10.0, 5);
    deadStock.condition = CableCondition::Damaged;
    CHECK(worn.addStock(wornStock));
    CHECK(worn.addStock(deadStock));
    CHECK(worn.addDemand(demand("crit", 5.0, 1, true)));
    CHECK(!worn.allocate().fullyMet());  // worn kept off critical, damaged excluded
    CablePlan wornOk;
    CHECK(wornOk.addStock(wornStock));
    CHECK(wornOk.addDemand(demand("decor", 5.0, 1)));
    const auto wornAlloc = wornOk.allocate();
    CHECK(wornAlloc.fullyMet());
    CHECK(wornAlloc.lines[0].wornStock);
    CHECK(hasIssue(wornOk.validate(), "cable.worn-allocated"));

    // Adapters counted; disallowing them makes the demand unmet.
    CablePlan adapt;
    auto xlr3 = stock("x3", 10.0, 2);
    xlr3.endA = xlr3.endB = Connector::Xlr3;
    CHECK(adapt.addStock(xlr3));
    CHECK(adapt.addDemand(demand("need5", 5.0, 2)));
    const auto adaptAlloc = adapt.allocate(true);
    CHECK(adaptAlloc.fullyMet());
    CHECK(adaptAlloc.adaptersTotal == 4);
    CHECK(hasIssue(adapt.validate(true), "cable.adapter-needed"));
    CHECK(!adapt.allocate(false).fullyMet());
    CHECK(hasIssue(adapt.validate(false), "cable.demand-unmet"));

    // Kind mismatch never allocates.
    CablePlan kinds;
    auto eth = stock("cat6", 10.0, 4);
    eth.kind = CableKind::Ethernet;
    eth.endA = eth.endB = Connector::Ethercon;
    CHECK(kinds.addStock(eth));
    CHECK(kinds.addDemand(demand("dmx-need", 5.0, 1)));
    CHECK(!kinds.allocate().fullyMet());
}

static void testCableValidate() {
    CablePlan plan;
    auto damaged = stock("dead", 10.0, 2);
    damaged.condition = CableCondition::Damaged;
    damaged.tested = false;
    CHECK(plan.addStock(damaged));
    CHECK(plan.addStock(stock("good", 10.0, 2)));
    CHECK(plan.addDemand(demand("need", 5.0, 2)));
    const auto issues = plan.validate();
    CHECK(hasIssue(issues, "cable.damaged-in-stock"));
    CHECK(hasIssue(issues, "cable.untested-stock"));
    CHECK(hasIssue(issues, "cable.low-spares"));  // 0 spares after allocation
    CHECK(!hasIssue(issues, "cable.demand-unmet"));
    CHECK(plan.summary().find("all demands met") != std::string::npos);
    CHECK(plan.toCsv().find("stock,kind") == 0);
    CHECK(plan.removeDemand("need"));
    CHECK(!plan.removeDemand("need"));
    CHECK(plan.removeStock("dead"));
    CHECK(!plan.removeStock("dead"));

    CablePlan invalid;
    auto badStock = stock("bad", -5.0, -1);
    CHECK(invalid.addStock(badStock));
    CHECK(invalid.addDemand(demand("bad-demand", 0.0, 0)));
    const auto bi = invalid.validate();
    CHECK(hasIssue(bi, "cable.bad-quantity"));
    CHECK(hasIssue(bi, "cable.bad-length"));
    CHECK(hasIssue(bi, "cable.bad-demand-quantity"));
    CHECK(hasIssue(bi, "cable.bad-demand-length"));
    CablePlan empty;
    CHECK(empty.allocate().fullyMet());
    CHECK(empty.summary().find("0 stock lines") != std::string::npos);
}

int main() {
    testPowerArithmetic();
    testCircuitEvaluation();
    testPhaseBalance();
    testUps();
    testPowerPlan();
    testBandwidthArithmetic();
    testLinkEvaluation();
    testBandwidthPlan();
    testCableBasics();
    testCutPlan();
    testCableAllocation();
    testCableValidate();
    std::printf("hal9: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}

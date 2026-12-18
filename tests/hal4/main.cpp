// LUMEN hal4 tests: adapter diagnostics monitors, failover state machine,
// fleet report/support bundle. Mock data only -- no hardware, no transmit,
// no output enabling (failover decisions are advisory step lists).
#include <cmath>
#include <cstdio>
#include <algorithm>
#include <map>
#include <string>

#include "lumen/hal4/hal4.hpp"

using namespace lumen::hal4;
using lumen::hal::AdapterKind;
using lumen::hal2::RouteRole;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::fabs((a) - (b)) < (eps))

static AdapterSample sample(const std::string& id, std::int64_t atMs,
                            std::uint64_t frames, bool connected = true,
                            bool enabled = true) {
    AdapterSample s;
    s.adapterId = id;
    s.atMs = atMs;
    s.connected = connected;
    s.outputEnabled = enabled;
    s.framesSent = frames;
    s.bytesSent = frames * 513;
    s.lastFrameMs = enabled && connected ? atMs : -1;
    return s;
}
static CandidateObservation obs(const std::string& id, double score = 100.0,
                                bool connected = true, bool enabled = true) {
    CandidateObservation o;
    o.adapterId = id;
    o.connected = connected;
    o.outputEnabled = enabled;
    o.healthScore = score;
    o.health = !connected ? HealthState::Offline
               : score >= 90 ? HealthState::Healthy
               : score >= 50 ? HealthState::Degraded : HealthState::Critical;
    return o;
}
static std::map<std::string, CandidateObservation> obsMap(
    std::initializer_list<CandidateObservation> list) {
    std::map<std::string, CandidateObservation> m;
    for (const auto& o : list) m[o.adapterId] = o;
    return m;
}
static bool hasStep(const FailoverDecision& d, PlanStepKind k) {
    for (const auto& s : d.steps) if (s.kind == k) return true;
    return false;
}
static bool hasIssue(const std::vector<lumen::hal2::Issue>& v, const char* code) {
    for (const auto& i : v) if (i.code == code) return true;
    return false;
}

// --- Diagnostics ------------------------------------------------------------

static void testMonitorWindow() {
    AdapterMonitor m("a");
    CHECK(m.ingest(sample("a", 0, 0)));
    CHECK(m.ingest(sample("a", 1000, 40)));
    auto s = sample("a", 2000, 80);
    s.framesDropped = 20;
    s.transportErrors = 1;
    CHECK(m.ingest(s));
    const auto w = m.windowStats(2000, 30000);
    CHECK(w.samples == 3 && w.framesDelta == 80 && w.droppedDelta == 20);
    CHECK(w.errorsDelta == 1 && w.counterResets == 0);
    CHECK(w.framesPerSecond && std::fabs(*w.framesPerSecond - 40.0) < 0.01);
    CHECK(w.dropRatio && std::fabs(*w.dropRatio - 0.2) < 0.001);
    CHECK(w.bytesPerFrame && std::fabs(*w.bytesPerFrame - 513.0) < 0.01);
    // Narrow window anchors on the pre-window sample: traffic not lost.
    const auto w2 = m.windowStats(2000, 1000);
    CHECK(w2.framesDelta == 40 && w2.droppedDelta == 20);
    // Out-of-order and foreign samples rejected; equal tick replaces.
    CHECK(!m.ingest(sample("a", 1500, 90)));
    CHECK(!m.ingest(sample("b", 3000, 90)));
    CHECK(m.rejectedCount() == 2);
    CHECK(m.ingest(sample("a", 2000, 81)));
    CHECK(m.latest()->framesSent == 81);
    // Capacity eviction counted.
    AdapterMonitor small("x", {}, 2);
    small.ingest(sample("x", 0, 0));
    small.ingest(sample("x", 1, 1));
    small.ingest(sample("x", 2, 2));
    CHECK(small.size() == 2 && small.evictedCount() == 1);
}

static void testMonitorCounterResetAndTransitions() {
    AdapterMonitor m("a");
    m.ingest(sample("a", 0, 1000));
    m.ingest(sample("a", 1000, 1040, false, false));   // disconnect
    m.ingest(sample("a", 2000, 10));                    // reset + reconnect
    const auto w = m.windowStats(2000, 30000);
    CHECK(w.counterResets == 1);
    CHECK(w.framesDelta == 50);  // 40 pre-reset + 10 post-reset, never negative
    CHECK(w.disconnects == 1 && w.reconnects == 1 && w.enableTransitions == 2);
    const auto a = m.assess(2000);
    CHECK(a.hasReason("counter-reset"));
    CHECK(a.hasReason("disconnects-in-window"));
}

static void testAssessStates() {
    AdapterMonitor empty("e");
    CHECK(empty.assess(0).state == HealthState::Unknown);
    CHECK(empty.assess(0).hasReason("no-samples"));

    AdapterMonitor healthy("h");
    healthy.ingest(sample("h", 0, 0));
    healthy.ingest(sample("h", 1000, 40));
    const auto ha = healthy.assess(1000);
    CHECK(ha.state == HealthState::Healthy && ha.score == 100.0);
    // Stale samples => Unknown, not a fabricated healthy.
    CHECK(healthy.assess(100000).state == HealthState::Unknown);
    CHECK(healthy.assess(100000).hasReason("samples-stale"));

    AdapterMonitor off("o");
    off.ingest(sample("o", 0, 500, false, false));
    const auto oa = off.assess(0);
    CHECK(oa.state == HealthState::Offline && oa.score == 0.0);

    // Output OFF is the safe default: connected + OFF + no frames = healthy.
    AdapterMonitor idle("i");
    idle.ingest(sample("i", 0, 0, true, false));
    idle.ingest(sample("i", 10000, 0, true, false));
    CHECK(idle.assess(10000).state == HealthState::Healthy);

    // Enabled but frame stale => critical with reason.
    AdapterMonitor stale("s");
    auto s0 = sample("s", 0, 40);
    stale.ingest(s0);
    auto s1 = sample("s", 20000, 40);
    s1.lastFrameMs = 0;
    stale.ingest(s1);
    const auto sa = stale.assess(20000);
    CHECK(sa.state == HealthState::Critical);
    CHECK(sa.hasReason("frame-stale-critical") && sa.frameAgeMs == 20000);

    // Error burst + drops degrade/critical with explainable reasons.
    AdapterMonitor bad("b");
    bad.ingest(sample("b", 0, 0));
    auto bs = sample("b", 1000, 40);
    bs.transportErrors = 12;
    bs.framesDropped = 40;
    bs.lastError = "permission denied";
    bad.ingest(bs);
    const auto ba = bad.assess(1000);
    CHECK(ba.state == HealthState::Critical);
    CHECK(ba.hasReason("error-burst-critical"));
    CHECK(ba.hasReason("drop-ratio-critical"));
    CHECK(ba.reasons.front().deduction >= ba.reasons.back().deduction);
}

static void testStaticChecksAndErrors() {
    CHECK(isPlausibleIpv4("192.168.1.10"));
    CHECK(!isPlausibleIpv4("192.168.1.256"));
    CHECK(!isPlausibleIpv4("192.168.1"));
    CHECK(!isPlausibleIpv4("a.b.c.d"));
    CHECK(!isPlausibleIpv4(""));

    lumen::hal::DeviceDescriptor d;
    d.id = "pro1"; d.kind = AdapterKind::EnttecPro; d.name = "Pro";
    d.vid = 0x0403; d.pid = 0x6001; d.serial = "EN1";
    d.portPath = "/dev/ttyUSB0"; d.supportsRdm = true;
    CHECK(!lumen::hal2::hasErrors(checkDescriptor(d)));

    d = {};
    d.kind = AdapterKind::EnttecProMk2; d.universeCount = 1; d.supportsRdm = true;
    const auto issues = checkDescriptor(d);
    CHECK(hasIssue(issues, "descriptor-id"));
    CHECK(hasIssue(issues, "descriptor-mk2-ports"));
    CHECK(hasIssue(issues, "descriptor-vidpid"));

    d = {};
    d.id = "art1"; d.kind = AdapterKind::ArtNet; d.name = "Art";
    d.ipAddress = "999.1.1.1";
    CHECK(hasIssue(checkDescriptor(d), "descriptor-ip"));
    d.ipAddress = "";  // broadcast is legitimate
    CHECK(!lumen::hal2::hasErrors(checkDescriptor(d)));

    d = {};
    d.id = "udmx1"; d.kind = AdapterKind::Udmx; d.name = "u";
    d.vid = 0x16C0; d.pid = 0x05DC; d.portPath = "usb"; d.supportsRdm = true;
    CHECK(hasIssue(checkDescriptor(d), "descriptor-rdm"));

    AdapterSample s = sample("a", 1000, 10, false, true);  // enabled+disconnected
    CHECK(hasIssue(checkSnapshot(s, 1000), "snapshot-enabled-disconnected"));
    s = sample("a", 1000, 10);
    s.lastFrameMs = 5000;
    CHECK(hasIssue(checkSnapshot(s, 1000), "snapshot-frame-future"));

    CHECK(classifyError("") == ErrorCategory::None);
    CHECK(classifyError("Permission denied") == ErrorCategory::Permission);
    CHECK(classifyError("No such device") == ErrorCategory::DeviceGone);
    CHECK(classifyError("device busy") == ErrorCategory::Busy);
    CHECK(classifyError("write timed out") == ErrorCategory::Timeout);
    CHECK(classifyError("invalid argument") == ErrorCategory::InvalidConfig);
    CHECK(classifyError("network unreachable") == ErrorCategory::Network);
    CHECK(classifyError("something odd") == ErrorCategory::Unknown);
    CHECK(std::string(errorRemediation(ErrorCategory::DeviceGone)).size() > 10);

    DiagThresholds t;
    CHECK(validateThresholds(t).empty());
    t.dropRatioWarn = 0.5; t.dropRatioCrit = 0.1;
    CHECK(hasIssue(validateThresholds(t), "threshold-drop-ratio"));
    CHECK(worstHealth(HealthState::Healthy, HealthState::Offline) ==
          HealthState::Offline);
    CHECK(worstHealth(HealthState::Healthy, HealthState::Unknown) ==
          HealthState::Unknown);
}

// --- Failover ---------------------------------------------------------------

static FailoverGroup twoAdapters(FailoverPolicy p = {}) {
    return FailoverGroup(1, {{"primary", 0, RouteRole::Primary, 0, true},
                             {"backup", 0, RouteRole::Backup, 0, true}}, p);
}

static void testFailoverInitialAndEmergency() {
    auto g = twoAdapters();
    auto d = g.observe(obsMap({obs("primary"), obs("backup")}), 0);
    CHECK(d.activeAdapterId && *d.activeAdapterId == "primary");
    CHECK(!d.switched && d.code == "initial-selection");
    CHECK(!d.awaitingEnable && hasStep(d, PlanStepKind::HoldCurrent));

    // Disconnect is immediate (policy), emergency, steps ordered MBB.
    d = g.observe(obsMap({obs("primary", 0, false, false), obs("backup")}), 1000);
    CHECK(d.switched && d.emergency && d.code == "emergency-switch");
    CHECK(d.activeAdapterId && *d.activeAdapterId == "backup");
    CHECK(d.previousAdapterId && *d.previousAdapterId == "primary");
    CHECK(hasStep(d, PlanStepKind::PromoteCandidate));
    CHECK(hasStep(d, PlanStepKind::DemotePrevious));
    // Previous disconnected: no blackout request to a dead route.
    CHECK(!hasStep(d, PlanStepKind::RequestBlackoutPrevious));
    CHECK(g.switchCount() == 1);
    CHECK(g.events().size() == 2);
}

static void testFailoverDebounceAndAllDown() {
    FailoverPolicy p;
    p.immediateOnDisconnect = false;
    p.failAfterMs = 500;
    auto g = twoAdapters(p);
    g.observe(obsMap({obs("primary"), obs("backup")}), 0);
    // Degraded-below-minimum carrier: debounce holds first.
    auto d = g.observe(obsMap({obs("primary", 30), obs("backup")}), 1000);
    CHECK(d.state == FailoverState::HoldingBad && !d.switched);
    CHECK(d.activeAdapterId && *d.activeAdapterId == "primary");
    d = g.observe(obsMap({obs("primary", 30), obs("backup")}), 1400);
    CHECK(d.state == FailoverState::HoldingBad);
    d = g.observe(obsMap({obs("primary", 30), obs("backup")}), 1500);
    CHECK(d.switched && d.emergency);
    CHECK(d.activeAdapterId && *d.activeAdapterId == "backup");
    // Connected previous gets a blackout request step (advisory only).
    CHECK(hasStep(d, PlanStepKind::RequestBlackoutPrevious));

    // Both die: all-down, alert step, then recovery selects again.
    d = g.observe(obsMap({obs("primary", 0, false, false),
                          obs("backup", 0, false, false)}), 2000);
    CHECK(d.state == FailoverState::HoldingBad || d.state == FailoverState::AllDown);
    d = g.observe(obsMap({obs("primary", 0, false, false),
                          obs("backup", 0, false, false)}), 3000);
    CHECK(d.state == FailoverState::AllDown && !d.activeAdapterId);
    CHECK(hasStep(d, PlanStepKind::AlertOperator));
    d = g.observe(obsMap({obs("primary"), obs("backup", 0, false, false)}), 4000);
    CHECK(d.code == "recovered" && d.activeAdapterId &&
          *d.activeAdapterId == "primary");
}

static void testFailoverRevertiveCooldownDamping() {
    FailoverPolicy p;
    p.recoverAfterMs = 5000;
    p.cooldownMs = 10000;
    auto g = twoAdapters(p);
    g.observe(obsMap({obs("primary", 0, false, false), obs("backup")}), 0);
    // Primary returns: recovery hold, then cooldown still blocks.
    auto d = g.observe(obsMap({obs("primary"), obs("backup")}), 1000);
    CHECK(d.code == "challenger-recovering" && !d.switched);
    d = g.observe(obsMap({obs("primary"), obs("backup")}), 6000);
    CHECK(d.state == FailoverState::Damped && d.damped && !d.switched);
    CHECK(d.activeAdapterId && *d.activeAdapterId == "backup");
    // Cooldown elapsed (initial selection at 0): revert to primary.
    d = g.observe(obsMap({obs("primary"), obs("backup")}), 11000);
    CHECK(d.switched && !d.emergency && d.code == "switch");
    CHECK(d.activeAdapterId && *d.activeAdapterId == "primary");

    // Non-revertive: primary return never steals the universe back.
    FailoverPolicy np;
    np.revertive = false;
    np.recoverAfterMs = 0;
    np.cooldownMs = 0;
    auto ng = twoAdapters(np);
    ng.observe(obsMap({obs("primary", 0, false, false), obs("backup")}), 0);
    d = ng.observe(obsMap({obs("primary"), obs("backup")}), 100000);
    CHECK(!d.switched && d.activeAdapterId && *d.activeAdapterId == "backup");

    // Flap budget: elective switches exhausted => damped; emergency still
    // allowed (never trapped on a dead carrier).
    FailoverPolicy fp;
    fp.recoverAfterMs = 0;
    fp.cooldownMs = 0;
    fp.maxSwitchesPerWindow = 1;
    fp.switchWindowMs = 60000;
    auto fg = twoAdapters(fp);
    fg.observe(obsMap({obs("primary"), obs("backup")}), 0);
    fg.observe(obsMap({obs("primary", 0, false, false), obs("backup")}), 1000);
    d = fg.observe(obsMap({obs("primary"), obs("backup")}), 2000);
    CHECK(d.state == FailoverState::Damped && !d.switched);
    d = fg.observe(obsMap({obs("primary"), obs("backup", 0, false, false)}), 3000);
    CHECK(d.switched && d.emergency);
    CHECK(d.activeAdapterId && *d.activeAdapterId == "primary");
}

static void testFailoverPinManualAwaitingEnable() {
    FailoverPolicy p;
    p.recoverAfterMs = 1000;
    p.cooldownMs = 0;
    auto g = twoAdapters(p);
    CHECK(!g.pin("nope", 0));
    g.observe(obsMap({obs("primary"), obs("backup", 100, true, false)}), 0);
    CHECK(g.pin("backup", 100));
    auto d = g.observe(obsMap({obs("primary"), obs("backup", 100, true, false)}), 200);
    CHECK(!d.switched);  // recovery hold applies to pin reclaim path
    d = g.observe(obsMap({obs("primary"), obs("backup", 100, true, false)}), 2000);
    CHECK(d.switched && d.code == "pin-reclaim");
    CHECK(d.state == FailoverState::Pinned);
    // Carrier output OFF: awaiting enable + explicit step, never auto-enable.
    CHECK(d.awaitingEnable);
    CHECK(hasStep(d, PlanStepKind::AwaitOperatorEnable));
    // Pinned carrier dies: emergency away, pin remembered.
    d = g.observe(obsMap({obs("primary"), obs("backup", 0, false, false)}), 3000);
    CHECK(d.switched && d.emergency);
    CHECK(g.pinnedAdapterId() && *g.pinnedAdapterId() == "backup");
    g.unpin(3100);
    CHECK(!g.pinnedAdapterId());

    // Manual failover bypasses cooldown but not eligibility.
    FailoverPolicy mp;
    mp.cooldownMs = 100000;
    auto mg = twoAdapters(mp);
    mg.observe(obsMap({obs("primary"), obs("backup")}), 0);
    CHECK(!mg.requestManualFailover(100, "ghost"));
    CHECK(mg.requestManualFailover(100));
    d = mg.observe(obsMap({obs("primary"), obs("backup")}), 200);
    CHECK(d.switched && d.code == "manual-failover");
    CHECK(mg.requestManualFailover(300, "primary"));
    d = mg.observe(obsMap({obs("primary", 0, false, false), obs("backup")}), 400);
    CHECK(!d.switched && d.code == "manual-unavailable");
    CHECK(d.activeAdapterId && *d.activeAdapterId == "backup");
}

static void testFailoverValidationAndManager() {
    CHECK(hasIssue(validateCandidates(0, {}), "failover-universe"));
    CHECK(hasIssue(validateCandidates(1, {}), "failover-no-candidates"));
    CHECK(hasIssue(validateCandidates(1, {{"a", 0, RouteRole::Mirror, 0, true}}),
                   "failover-only-mirrors"));
    CHECK(hasIssue(validateCandidates(1, {{"a", 0, RouteRole::Primary, 0, true},
                                          {"a", 1, RouteRole::Backup, 0, true}}),
                   "failover-candidate-duplicate"));
    FailoverPolicy bad;
    bad.minHealthScore = 101;
    CHECK(hasIssue(validatePolicy(bad), "policy-min-health"));
    CHECK(validatePolicy(FailoverPolicy{}).empty());

    // Mirror candidate is never carrier; missing observation suppressed.
    FailoverGroup g(2, {{"main", 0, RouteRole::Primary, 0, true},
                        {"mirror", 0, RouteRole::Mirror, 0, true}});
    CHECK(!g.hasRedundancy());
    auto d = g.observe(obsMap({obs("mirror")}), 0);
    CHECK(d.state == FailoverState::AllDown);
    CHECK(d.verdicts.size() == 2);
    d = g.observe(obsMap({obs("main"), obs("mirror")}), 1000);
    CHECK(d.activeAdapterId && *d.activeAdapterId == "main");

    // Manager from hal2 routing matrix.
    lumen::hal2::RoutingMatrix matrix;
    lumen::hal2::Route r;
    r.logicalUniverse = 1; r.adapterId = "primary"; r.role = RouteRole::Primary;
    CHECK(matrix.addRoute(r));
    r.adapterId = "backup"; r.role = RouteRole::Backup;
    CHECK(matrix.addRoute(r));
    r.logicalUniverse = 2; r.adapterId = "solo"; r.role = RouteRole::Primary;
    CHECK(matrix.addRoute(r));
    auto mgr = FailoverManager::fromRouting(matrix);
    CHECK(mgr.size() == 2);
    CHECK(mgr.singlePointOfFailureUniverses() == std::vector<int>{2});
    const auto decisions = mgr.observeAll(
        obsMap({obs("primary"), obs("backup", 100, true, false),
                obs("solo", 100, true, false)}), 0);
    CHECK(decisions.size() == 2);
    CHECK(mgr.uncoveredUniverses().empty());
    CHECK(mgr.awaitingEnableUniverses() == std::vector<int>{2});
    CHECK(mgr.exportText().find("U1") != std::string::npos);
    std::string err;
    CHECK(!mgr.addGroup(FailoverGroup(1, {{"x", 0, RouteRole::Primary, 0, true}}),
                        &err));
    CHECK(!err.empty());
    CHECK(mgr.removeGroup(2) && mgr.size() == 1);
}

// --- Report -----------------------------------------------------------------

static void testReportAndExports() {
    std::vector<lumen::hal::DeviceDescriptor> descriptors;
    lumen::hal::DeviceDescriptor good;
    good.id = "good"; good.kind = AdapterKind::EnttecPro; good.name = "Good";
    good.vid = 0x0403; good.pid = 0x6001; good.serial = "EN123456";
    good.portPath = "/dev/ttyUSB0"; good.supportsRdm = true;
    descriptors.push_back(good);
    lumen::hal::DeviceDescriptor dead = good;
    dead.id = "dead"; dead.serial = "EN999999"; dead.portPath = "/dev/ttyUSB1";
    descriptors.push_back(dead);
    lumen::hal::DeviceDescriptor net;
    net.id = "net"; net.kind = AdapterKind::ArtNet; net.name = "Net";
    net.ipAddress = "192.168.1.50";
    descriptors.push_back(net);

    std::vector<AdapterMonitor> monitors;
    monitors.emplace_back("good");
    monitors.back().ingest(sample("good", 0, 0));
    monitors.back().ingest(sample("good", 1000, 40));
    monitors.emplace_back("dead");
    auto ds = sample("dead", 1000, 500, false, false);
    ds.lastError = "device disconnected";
    monitors.back().ingest(ds);
    // "net" has no monitor => Unknown row still present.

    FailoverGroup g(7, {{"good", 0, RouteRole::Primary, 0, true}});
    const auto decision = g.observe(obsMap({obs("good", 100, true, false)}), 1000);
    const auto rep = buildFleetReport(descriptors, monitors, {decision}, 1000);
    CHECK(rep.adapters == 3 && rep.connected == 1);
    CHECK(rep.fleetState == HealthState::Offline);
    CHECK(rep.worstAdapterId() && *rep.worstAdapterId() == "dead");
    CHECK(rep.healthy == 1 && rep.offline == 1 && rep.unknown == 1);
    CHECK(rep.hasRecommendation("adapter-offline"));
    CHECK(rep.hasRecommendation("adapter-unknown"));
    CHECK(rep.hasRecommendation("awaiting-enable"));
    CHECK(rep.hasRecommendation("single-point-of-failure"));
    CHECK(rep.awaitingEnableUniverses == std::vector<int>{7});
    CHECK(!rep.recommendations.empty() &&
          rep.recommendations.front().priority >= rep.recommendations.back().priority);

    const std::string text = exportReportText(rep);
    CHECK(text.find("EN123456") != std::string::npos);
    ExportOptions red;
    red.redact = true;
    const std::string redacted = exportReportText(rep, red);
    CHECK(redacted.find("EN123456") == std::string::npos);
    CHECK(redacted.find("EN******") != std::string::npos);
    CHECK(redacted.find("192.168") == std::string::npos);
    CHECK(redacted.find("192.*.*.*") != std::string::npos);
    CHECK(redacted.find("ttyUSB*") != std::string::npos);
    CHECK(redactSerial("AB") == "**" && redactSerial("").empty());
    CHECK(redactIp("") .empty() && redactPortPath("COM12") == "COM**");

    const std::string md = exportReportMarkdown(rep, red);
    CHECK(md.find("| Adapter |") != std::string::npos);
    const std::string csv = exportReportCsv(rep, red);
    CHECK(csv.find("adapter_id,kind,health") == 0);
    CHECK(csv.find("EN123456") == std::string::npos);
    const std::string json = exportReportJson(rep, red);
    CHECK(json.find("\"fleetState\":\"offline\"") != std::string::npos);
    CHECK(json.find("EN123456") == std::string::npos);

    const std::string bundle = exportSupportBundle(rep, g.events(), red);
    CHECK(bundle.find("support bundle") != std::string::npos);
    CHECK(bundle.find("initial-selection") != std::string::npos);
    CHECK(bundle.find("EN999999") == std::string::npos);

    // Empty fleet is Unknown, not healthy.
    const auto emptyRep = buildFleetReport({}, {}, {}, 0);
    CHECK(emptyRep.fleetState == HealthState::Unknown && emptyRep.adapters == 0);
}

// --- Hot-plug registry diff + loopback (S39.02/.03/.25) ---------------------
static EnumeratedAdapter usbDev(const char* key, const char* endpoint,
                                std::vector<DesiredMapping> maps = {}) {
    EnumeratedAdapter e; e.stableKey = key; e.bus = BusKind::Usb;
    e.claimedKind = AdapterKind::EnttecPro; e.name = "USB DMX (virtual)";
    e.endpoint = endpoint; e.serial = key; e.vid = 0x0403; e.pid = 0x6001;
    e.desiredMappings = std::move(maps); return e;
}
static EnumeratedAdapter netDev(const char* key, const char* ip,
                                std::vector<DesiredMapping> maps = {}) {
    EnumeratedAdapter e; e.stableKey = key; e.bus = BusKind::Network;
    e.claimedKind = AdapterKind::ArtNet; e.name = "Net node (virtual)";
    e.endpoint = ip; e.desiredMappings = std::move(maps); return e;
}
static bool hasKey(const std::vector<std::string>& v, const char* k) {
    return std::find(v.begin(), v.end(), k) != v.end();
}
static lumen::hal::DmxFrame frameOf(std::uint8_t v) {
    lumen::hal::DmxFrame f{}; f.fill(v); return f;
}

static void testHotPlugUsbNoInterruptionBlackoutReconnect() {
    HotPlugManager m;
    auto d1 = m.applyEnumeration(
        {usbDev("usb:A", "/dev/ttyUSB0", {{1, 0}}),
         usbDev("usb:B", "/dev/ttyUSB1", {{1, 0}})}, 1000);
    CHECK(d1.accepted && d1.added.size() == 2 && d1.mappingsApplied == 2);
    // Default OFF everywhere; nothing sent while OFF.
    CHECK(!m.state("usb:A")->outputEnabled);
    CHECK(m.sendUniverse(1, frameOf(200), 1010) == 0);
    std::string err;
    CHECK(m.setOutputEnabled("usb:A", true, 1020, &err));
    CHECK(m.setOutputEnabled("usb:B", true, 1020, &err));
    CHECK(m.sendUniverse(1, frameOf(200), 1030) == 2);
    // Unplug A: fail-safe blackout verified in mock, B keeps the show.
    auto d2 = m.applyEnumeration({usbDev("usb:B", "/dev/ttyUSB1")}, 1040);
    CHECK(hasKey(d2.removed, "usb:A") && hasKey(d2.blackoutSentTo, "usb:A"));
    CHECK(d2.universesAtRisk.empty());  // B still carries U1
    CHECK(m.enabledCarriers(1) == 1);
    CHECK(m.sendUniverse(1, frameOf(180), 1050) == 1);  // no interruption
    const auto* ta = m.transportFor("usb:A");
    CHECK(ta && !ta->actions().empty());
    CHECK(std::all_of(ta->actions().back().data.begin(),
                      ta->actions().back().data.end(),
                      [](std::uint8_t v) { return v == 0; }));
    CHECK(!m.state("usb:A")->outputEnabled && !m.state("usb:A")->connected);
    // Replug on a different port: reconnected, patch retained, output OFF.
    auto d3 = m.applyEnumeration(
        {usbDev("usb:B", "/dev/ttyUSB1"), usbDev("usb:A", "/dev/ttyUSB2")},
        1060);
    CHECK(hasKey(d3.reconnected, "usb:A"));
    CHECK(m.state("usb:A")->connected && !m.state("usb:A")->outputEnabled);
    CHECK(m.state("usb:A")->reconnects == 1);
    CHECK(m.state("usb:A")->mappings.size() == 1);  // no re-patch needed
    CHECK(m.sendUniverse(1, frameOf(160), 1070) == 1);  // A stays dark
    CHECK(m.setOutputEnabled("usb:A", true, 1080, &err));  // explicit only
    CHECK(m.sendUniverse(1, frameOf(160), 1090) == 2);
    // Endpoint change while present: changed, never disconnected/disabled.
    auto d4 = m.applyEnumeration(
        {usbDev("usb:B", "/dev/ttyUSB1"), usbDev("usb:A", "/dev/ttyUSB3")},
        1100);
    CHECK(hasKey(d4.changed, "usb:A") && d4.removed.empty());
    CHECK(m.state("usb:A")->connected && m.state("usb:A")->outputEnabled);
    CHECK(m.sendUniverse(1, frameOf(140), 1110) == 2);
    // Last carrier removed -> universe flagged at risk, blackout sent.
    auto d5 = m.applyEnumeration({}, 1120);
    CHECK(d5.removed.size() == 2 && d5.blackoutSentTo.size() == 2);
    CHECK(d5.universesAtRisk == std::vector<int>{1});
    CHECK(m.reportText().find("output=OFF") != std::string::npos);
}

static void testHotPlugNetworkRediscoveryRemapGraceAndValidation() {
    HotPlugConfig cfg; cfg.removalGraceMs = 500;
    HotPlugManager m(cfg);
    m.applyEnumeration({netDev("net:N1", "10.0.0.11", {{2, 0}})}, 0);
    std::string err;
    CHECK(m.setOutputEnabled("net:N1", true, 10, &err));
    CHECK(m.sendUniverse(2, frameOf(90), 20) == 1);
    // Rediscovery at a new IP, same stable key: changed, show continues.
    auto d = m.applyEnumeration({netDev("net:N1", "10.0.0.42")}, 30);
    CHECK(hasKey(d.changed, "net:N1") && d.removed.empty());
    CHECK(m.sendUniverse(2, frameOf(91), 40) == 1);
    // Missing inside grace: pending, still connected/enabled, no blackout.
    d = m.applyEnumeration({}, 100);
    CHECK(hasKey(d.pendingRemoval, "net:N1") && d.removed.empty());
    CHECK(m.state("net:N1")->connected && m.state("net:N1")->outputEnabled);
    // Back inside grace: flap suppressed, untouched.
    d = m.applyEnumeration({netDev("net:N1", "10.0.0.42")}, 300);
    CHECK(hasKey(d.flapSuppressed, "net:N1"));
    CHECK(m.sendUniverse(2, frameOf(92), 310) == 1);
    // Missing past grace via tick: removed + blackout + at-risk.
    m.applyEnumeration({}, 400);
    d = m.tick(1000);
    CHECK(hasKey(d.removed, "net:N1") && hasKey(d.blackoutSentTo, "net:N1"));
    CHECK(d.universesAtRisk == std::vector<int>{2});
    // Replacement node takes over the universe mapping (remap), output OFF.
    auto repl = netDev("net:N2", "10.0.0.50");
    repl.replacesKey = "net:N1";
    d = m.applyEnumeration({repl}, 1100);
    CHECK(hasKey(d.added, "net:N2") && d.remapped.size() == 1);
    CHECK(m.state("net:N2")->mappings.size() == 1);
    CHECK(m.state("net:N1")->mappings.empty());
    CHECK(!m.state("net:N2")->outputEnabled);
    CHECK(m.sendUniverse(2, frameOf(93), 1110) == 0);
    CHECK(m.setOutputEnabled("net:N2", true, 1120, &err));
    CHECK(m.sendUniverse(2, frameOf(93), 1130) == 1);
    // Invalid snapshots rejected whole: duplicate key mutates nothing.
    d = m.applyEnumeration({netDev("net:X", "10.0.0.1"),
                            netDev("net:X", "10.0.0.2")}, 1200);
    CHECK(!d.accepted && !d.issues.empty() && !m.state("net:X"));
    CHECK(m.state("net:N2")->present);
    d = m.applyEnumeration({netDev("", "10.0.0.1")}, 1210);
    CHECK(!d.accepted);
    auto bad = netDev("net:Y", "10.0.0.3", {{0, 0}});
    d = m.applyEnumeration({bad}, 1220);
    CHECK(!d.accepted && !m.state("net:Y"));
    // Desired-mapping sync: move N2 from U2 to U3 explicitly.
    d = m.applyEnumeration({netDev("net:N2", "10.0.0.50", {{3, 0}})}, 1230);
    CHECK(d.mappingsApplied == 1 && d.mappingsRemoved == 1);
    CHECK(m.sendUniverse(3, frameOf(94), 1240) == 1);
    CHECK(m.sendUniverse(2, frameOf(94), 1240) == 0);
}

static void testLoopbackSelfTest() {
    HotPlugManager m;
    m.applyEnumeration({usbDev("usb:L", "/dev/ttyUSB0", {{1, 0}})}, 0);
    // Output OFF + no opt-in: blocked, never auto-enabled, nothing sent.
    auto r = runVirtualLoopbackSelfTest(m, "usb:L", 0, 100);
    CHECK(r.verdict == LoopbackVerdict::Blocked && r.reason == "output-off");
    CHECK(r.framesSent == 0 && !m.state("usb:L")->outputEnabled);
    // Explicit virtual enable: full pattern suite passes, restored OFF.
    LoopbackOptions opt; opt.explicitVirtualEnable = true;
    r = runVirtualLoopbackSelfTest(m, "usb:L", 0, 200, opt);
    CHECK(r.verdict == LoopbackVerdict::Pass && r.reason == "ok");
    CHECK(r.patterns.size() == 7 && r.framesSent == 7);
    CHECK(r.mismatchedBytes == 0 && r.stuckChannels.empty());
    CHECK(r.blackoutVerified && r.outputRestoredOff);
    CHECK(!m.state("usb:L")->outputEnabled);
    CHECK(r.bytesRecorded >= 7 * 512);
    // Deterministic: same seed, same pass.
    r = runVirtualLoopbackSelfTest(m, "usb:L", 0, 400, opt);
    CHECK(r.verdict == LoopbackVerdict::Pass);
    // Simulated cable fault: channel 10 stuck at 0, channel 20 flipped once.
    auto fault = [](lumen::hal::DmxFrame& rb, int pattern) {
        rb[10] = 0;
        if (pattern == 2) rb[20] = std::uint8_t(rb[20] ^ 0xFF);
    };
    r = runVirtualLoopbackSelfTest(m, "usb:L", 0, 600, opt, fault);
    CHECK(r.verdict == LoopbackVerdict::Fail && r.reason == "mismatch");
    CHECK(r.mismatchedBytes > 1);
    CHECK(std::find(r.stuckChannels.begin(), r.stuckChannels.end(), 10) !=
          r.stuckChannels.end());
    CHECK(std::find(r.stuckChannels.begin(), r.stuckChannels.end(), 20) ==
          r.stuckChannels.end());
    CHECK(r.outputRestoredOff && !m.state("usb:L")->outputEnabled);
    // Unknown / disconnected adapter: blocked, honest reason.
    r = runVirtualLoopbackSelfTest(m, "usb:missing", 0, 800, opt);
    CHECK(r.verdict == LoopbackVerdict::Blocked &&
          r.reason == "adapter-not-connected");
    m.applyEnumeration({}, 900);
    r = runVirtualLoopbackSelfTest(m, "usb:L", 0, 1000, opt);
    CHECK(r.verdict == LoopbackVerdict::Blocked);
    // Safety guard active: blocked instead of a false fail.
    m.applyEnumeration({usbDev("usb:L", "/dev/ttyUSB0")}, 1100);
    m.registry().guard().setBlackout(true);
    r = runVirtualLoopbackSelfTest(m, "usb:L", 0, 1200, opt);
    CHECK(r.verdict == LoopbackVerdict::Blocked &&
          r.reason == "safety-guard-active");
    m.registry().guard().setBlackout(false);
    // Operator-enabled adapter: test runs, leaves enable state as found.
    std::string err;
    CHECK(m.setOutputEnabled("usb:L", true, 1300, &err));
    r = runVirtualLoopbackSelfTest(m, "usb:L", 0, 1400);
    CHECK(r.verdict == LoopbackVerdict::Pass && r.blackoutVerified);
    CHECK(m.state("usb:L")->outputEnabled);
}


int main() {
    testMonitorWindow();
    testMonitorCounterResetAndTransitions();
    testAssessStates();
    testStaticChecksAndErrors();
    testFailoverInitialAndEmergency();
    testFailoverDebounceAndAllDown();
    testFailoverRevertiveCooldownDamping();
    testFailoverPinManualAwaitingEnable();
    testFailoverValidationAndManager();
    testReportAndExports();
    testHotPlugUsbNoInterruptionBlackoutReconnect();
    testHotPlugNetworkRediscoveryRemapGraceAndValidation();
    testLoopbackSelfTest();
    std::printf("hal4: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}

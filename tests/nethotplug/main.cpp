// S39.03 nethotplug tests: simulated announcements + virtual clock only.
#include "lumen/nethotplug/nethotplug.hpp"

#include <cmath>
#include <cstdio>
#include <limits>

namespace nh = lumen::nethotplug;
static int checks = 0, failures = 0;
#define CHECK(name, cond)                                              \
    do {                                                               \
        ++checks;                                                      \
        if (!(cond)) { ++failures; std::printf("FAIL %s\n", name); }   \
    } while (0)

static nh::Announcement ann(const char* mac, const char* ip, const char* name,
                            std::vector<int> u, const char* fw = "1.0.0",
                            nh::Protocol p = nh::Protocol::ArtNet) {
    nh::Announcement a;
    a.mac = mac; a.ip = ip; a.shortName = name;
    a.longName = std::string(name) + " long"; a.firmware = fw;
    a.universes = std::move(u); a.protocol = p;
    return a;
}
static const char* MAC_A = "02:00:00:00:00:01";
static const char* MAC_B = "02:00:00:00:00:02";
static const char* MAC_C = "02:00:00:00:00:03";

int main() {
    // --- helpers / validation ---
    CHECK("mac normalize", nh::normalizeMac("02-00-00-00-00-0A").value() ==
                               "02:00:00:00:00:0a");
    CHECK("mac plain", nh::normalizeMac("02000000000b").has_value());
    CHECK("mac bad hex", !nh::normalizeMac("zz:00:00:00:00:01"));
    CHECK("mac zero rejected", !nh::normalizeMac("00:00:00:00:00:00"));
    CHECK("mac broadcast rejected", !nh::normalizeMac("ff:ff:ff:ff:ff:ff"));
    CHECK("ip ok", nh::isValidIpv4("192.168.1.10"));
    CHECK("ip 256", !nh::isValidIpv4("192.168.1.256"));
    CHECK("ip leading zero", !nh::isValidIpv4("192.168.01.10"));
    CHECK("ip short", !nh::isValidIpv4("192.168.1"));
    CHECK("ip alpha", !nh::isValidIpv4("a.b.c.d"));

    nh::NodeRegistry reg;
    auto r1 = reg.announce(ann(MAC_A, "10.0.0.10", "NODE-A", {2, 1, 1}), 0.0);
    CHECK("discover A", r1.error == nh::Error::None && r1.match == nh::MatchKind::New);
    CHECK("diff added", r1.diff.added.size() == 1);
    auto a = reg.node(r1.nodeId);
    CHECK("universes dedup/sort", a && a->announcedUniverses.size() == 2 &&
                                      a->announcedUniverses[0] == 1);
    CHECK("auto mapping identity", reg.logicalFor(r1.nodeId, 1) == 1 &&
                                       reg.logicalFor(r1.nodeId, 2) == 2);
    CHECK("output OFF", a && !a->outputEnabled &&
                            !reg.diagnostics().outputEnabled);
    auto r2 = reg.announce(ann(MAC_B, "10.0.0.11", "NODE-B", {3}), 0.0);
    CHECK("discover B", r2.error == nh::Error::None && r2.nodeId != r1.nodeId);
    CHECK("diag online 2", reg.diagnostics().online == 2);

    // refresh same identity (firmware bump = identity update, same node)
    auto r3 = reg.announce(ann(MAC_A, "10.0.0.10", "NODE-A", {1, 2}, "1.1.0"), 2.0);
    CHECK("refresh by mac", r3.error == nh::Error::None &&
                                r3.match == nh::MatchKind::Refresh &&
                                r3.nodeId == r1.nodeId);
    CHECK("firmware updated", reg.node(r1.nodeId)->firmware == "1.1.0");
    CHECK("announce count", reg.node(r1.nodeId)->announceCount == 2);

    // custom mapping, preserved later across expiry + IP change
    CHECK("assign mapping", reg.assignMapping(r1.nodeId, 2, 7) == nh::Error::None);
    CHECK("assign conflict peer", reg.assignMapping(r2.nodeId, 3, 7) ==
                                      nh::Error::MappingConflict);
    CHECK("assign unknown node", reg.assignMapping(999, 1, 1) ==
                                     nh::Error::UnknownNode);
    CHECK("assign unannounced", reg.assignMapping(r1.nodeId, 9, 9) ==
                                    nh::Error::InvalidUniverse);
    CHECK("assign bad logical", reg.assignMapping(r1.nodeId, 1, 40000) ==
                                    nh::Error::InvalidUniverse);

    // duplicate IP: different MAC+name, same IP as live A
    auto rd = reg.announce(ann(MAC_C, "10.0.0.10", "NODE-C", {4}), 3.0);
    CHECK("duplicate ip rejected", rd.error == nh::Error::DuplicateIp);
    CHECK("duplicate ip counted", reg.diagnostics().duplicateIp == 1);
    CHECK("no node created", reg.diagnostics().total == 2);
    // clone: same MAC as fresh A, different IP
    auto rc = reg.announce(ann(MAC_A, "10.0.0.99", "NODE-A", {1, 2}), 3.5);
    CHECK("clone mac conflict", rc.error == nh::Error::ConflictingIdentity);
    CHECK("A ip unchanged", reg.node(r1.nodeId)->ip == "10.0.0.10");
    CHECK("identity conflicts counted",
          reg.diagnostics().identityConflicts == 1);

    // universe conflict: C claims U3 already mapped to B
    auto r4 = reg.announce(ann(MAC_C, "10.0.0.12", "NODE-C", {3, 4}), 4.0);
    CHECK("discover C", r4.error == nh::Error::None);
    CHECK("C U3 unmapped", !reg.logicalFor(r4.nodeId, 3).has_value());
    CHECK("C U4 mapped", reg.logicalFor(r4.nodeId, 4) == 4);
    CHECK("conflict flags", reg.node(r4.nodeId)->universeConflict &&
                                reg.node(r2.nodeId)->universeConflict);
    CHECK("universe conflict counted",
          reg.diagnostics().universeConflicts >= 1);

    // --- stale / expiry with grace (A,B silent since 2/0, C since 4) ---
    nh::RegistryDiff diff;
    CHECK("tick ok", reg.tick(9.9, diff) == nh::Error::None);
    CHECK("none stale yet", diff.wentStale.empty());
    CHECK("tick stale", reg.tick(12.0, diff) == nh::Error::None);
    CHECK("A+B stale at timeout", diff.wentStale.size() >= 2);
    CHECK("A stale state", reg.node(r1.nodeId)->state == nh::NodeState::Stale);
    CHECK("mapping kept while stale", reg.logicalFor(r1.nodeId, 2) == 7);
    // B refreshes during grace -> back online, no rediscovery count needed
    auto rb = reg.announce(ann(MAC_B, "10.0.0.11", "NODE-B", {3}), 13.0);
    CHECK("B returns in grace", rb.error == nh::Error::None &&
                                    reg.node(r2.nodeId)->state ==
                                        nh::NodeState::Online);
    CHECK("tick expire A", reg.tick(17.0, diff) == nh::Error::None);
    CHECK("A expired after grace",
          reg.node(r1.nodeId)->state == nh::NodeState::Expired);
    CHECK("expiry counted", reg.diagnostics().expiries >= 1);
    CHECK("tombstone mapping kept", reg.logicalFor(r1.nodeId, 2) == 7);
    CHECK("expired output OFF", !reg.node(r1.nodeId)->outputEnabled);

    // rediscovery probes with exponential backoff (base 1, x2, cap 30)
    // A expired at 17 (lastSeen 2 +10 +5), first probe due 18.
    CHECK("probe not yet", reg.tick(17.5, diff) == nh::Error::None &&
                               diff.probesDue.empty());
    reg.tick(18.0, diff);
    CHECK("probe 1 due", diff.probesDue.size() == 1 &&
                             diff.probesDue[0] == r1.nodeId);
    reg.tick(19.9, diff);
    CHECK("probe backoff gap", diff.probesDue.empty());
    reg.tick(20.0, diff);  // A: 18 + 1*2; C also expired (19), probe due
    CHECK("probe 2 due", diff.probesDue.size() == 2 &&
                             diff.probesDue[0] == r1.nodeId);
    CHECK("probe attempts", reg.node(r1.nodeId)->probeAttempts == 2);
    CHECK("next probe scheduled", reg.node(r1.nodeId)->nextProbeAt == 24.0);

    // manual scan backoff
    std::vector<std::uint64_t> targets;
    CHECK("scan ok", reg.requestRediscovery(20.0, targets) == nh::Error::None);
    CHECK("scan targets expired", targets.size() == 2 && targets[0] == r1.nodeId);
    CHECK("scan deferred", reg.requestRediscovery(20.5, targets) ==
                               nh::Error::BackoffActive);
    CHECK("backoff deferred counted", reg.diagnostics().backoffDeferred == 1);
    CHECK("scan after interval", reg.requestRediscovery(21.0, targets) ==
                                     nh::Error::None);
    CHECK("scan interval doubled", reg.nextScanAllowedAt() == 23.0);

    // rediscovery by MAC with new IP: mapping preserved, output stays OFF
    auto rr = reg.announce(ann(MAC_A, "10.0.0.20", "NODE-A", {1, 2}, "1.1.0"), 25.0);
    CHECK("rediscover by mac", rr.error == nh::Error::None &&
                                   rr.match == nh::MatchKind::ByMac &&
                                   rr.nodeId == r1.nodeId);
    CHECK("rediscovered diff", rr.diff.rediscovered.size() == 1);
    CHECK("new ip adopted", reg.node(r1.nodeId)->ip == "10.0.0.20");
    CHECK("mapping preserved 2->7", reg.logicalFor(r1.nodeId, 2) == 7);
    CHECK("mapping preserved 1->1", reg.logicalFor(r1.nodeId, 1) == 1);
    CHECK("rediscovery counted", reg.diagnostics().rediscoveredByMac == 1);
    CHECK("scan backoff reset", reg.scanBackoffLevel() == 0);
    CHECK("output still OFF", !reg.node(r1.nodeId)->outputEnabled);

    // rediscovery by IP+name with new MAC (NIC replaced) after expiry
    nh::NodeRegistry reg2;
    auto s1 = reg2.announce(ann(MAC_A, "10.1.0.10", "NODE-X", {5}), 0.0);
    reg2.assignMapping(s1.nodeId, 5, 9);
    reg2.tick(15.0, diff);  // stale+expired in one jump
    CHECK("jump stale+expired", diff.wentStale.size() == 1 &&
                                    diff.expired.size() == 1);
    auto s2 = reg2.announce(ann(MAC_B, "10.1.0.10", "node-x", {5}), 16.0);
    CHECK("rediscover ip+name", s2.error == nh::Error::None &&
                                    s2.match == nh::MatchKind::ByIpAndName &&
                                    s2.nodeId == s1.nodeId);
    CHECK("mac adopted", reg2.node(s1.nodeId)->mac == MAC_B);
    CHECK("mapping preserved ip+name", reg2.logicalFor(s1.nodeId, 5) == 9);
    CHECK("ip+name counted", reg2.diagnostics().rediscoveredByIpName == 1);
    // fresh ip+name with yet another MAC = conflict, not adoption
    auto s3 = reg2.announce(ann(MAC_C, "10.1.0.10", "NODE-X", {5}), 17.0);
    CHECK("fresh mac swap conflict",
          s3.error == nh::Error::ConflictingIdentity);

    // promotion: waiting node gets universe when owner expires
    nh::NodeRegistry reg3;
    auto p1 = reg3.announce(ann(MAC_A, "10.2.0.10", "NODE-P", {1}), 0.0);
    auto p2 = reg3.announce(ann(MAC_B, "10.2.0.11", "NODE-Q", {1}), 0.0);
    CHECK("waiting unmapped", !reg3.logicalFor(p2.nodeId, 1).has_value());
    reg3.announce(ann(MAC_B, "10.2.0.11", "NODE-Q", {1}), 14.0);
    reg3.tick(15.0, diff);  // P expires, Q online
    CHECK("P expired", reg3.node(p1.nodeId)->state == nh::NodeState::Expired);
    // tombstone still holds mapping, so no promotion until purge/unassign
    CHECK("tombstone blocks promotion",
          !reg3.logicalFor(p2.nodeId, 1).has_value());
    CHECK("unassign tombstone", reg3.unassignMapping(p1.nodeId, 1) ==
                                    nh::Error::None);
    CHECK("promoted after unassign", reg3.logicalFor(p2.nodeId, 1) == 1);

    // purge after retention releases everything
    nh::Config cfg;
    cfg.tombstoneRetentionSec = 60.0;
    cfg.eventRingCapacity = 8;
    nh::NodeRegistry reg4(cfg);
    auto q1 = reg4.announce(ann(MAC_A, "10.3.0.10", "NODE-R", {1}), 0.0);
    reg4.tick(15.0, diff);
    reg4.tick(74.9, diff);
    CHECK("not purged yet", reg4.node(q1.nodeId).has_value());
    reg4.tick(75.0, diff);  // expiredAt 15 + 60
    CHECK("purged", !reg4.node(q1.nodeId).has_value() &&
                        diff.purged.size() == 1);
    CHECK("purge counted", reg4.diagnostics().purges == 1);
    auto q2 = reg4.announce(ann(MAC_A, "10.3.0.10", "NODE-R", {1}), 76.0);
    CHECK("after purge is new", q2.match == nh::MatchKind::New &&
                                    q2.nodeId != q1.nodeId);

    // event ring capacity + dropped counter
    for (int i = 0; i < 20; ++i)
        reg4.announce(ann(MAC_A, "10.3.0.10", "NODE-R", {1}), 77.0 + i);
    CHECK("ring capped", reg4.events().size() == 8);
    CHECK("ring dropped counted", reg4.diagnostics().eventsDropped > 0);

    // typed validation errors
    nh::NodeRegistry reg5;
    CHECK("bad ip", reg5.announce(ann(MAC_A, "999.0.0.1", "N", {1}), 0.0).error ==
                        nh::Error::InvalidIp);
    CHECK("bad mac", reg5.announce(ann("nope", "10.0.0.1", "N", {1}), 0.0).error ==
                         nh::Error::InvalidMac);
    CHECK("empty name", reg5.announce(ann(MAC_A, "10.0.0.1", "  ", {1}), 0.0).error ==
                            nh::Error::InvalidName);
    CHECK("long short name",
          reg5.announce(ann(MAC_A, "10.0.0.1", "1234567890123456789", {1}), 0.0)
                  .error == nh::Error::InvalidName);
    CHECK("empty firmware",
          reg5.announce(ann(MAC_A, "10.0.0.1", "N", {1}, ""), 0.0).error ==
              nh::Error::InvalidFirmware);
    CHECK("artnet universe range",
          reg5.announce(ann(MAC_A, "10.0.0.1", "N", {32768}), 0.0).error ==
              nh::Error::InvalidUniverse);
    CHECK("sacn universe 0 invalid",
          reg5.announce(ann(MAC_A, "10.0.0.1", "N", {0}, "1",
                            nh::Protocol::Sacn), 0.0).error ==
              nh::Error::InvalidUniverse);
    CHECK("sacn ok", reg5.announce(ann(MAC_A, "10.0.0.1", "N", {63999}, "1",
                                       nh::Protocol::Sacn), 0.0).error ==
                         nh::Error::None);
    CHECK("rejected counted", reg5.diagnostics().rejected == 7);
    CHECK("errors counted", reg5.diagnostics().errors == 7);
    CHECK("out of order", reg5.tick(-1.0, diff) == nh::Error::OutOfOrder);
    CHECK("nan clock", reg5.tick(std::numeric_limits<double>::quiet_NaN(), diff) ==
                           nh::Error::NonFinite);
    CHECK("inf announce",
          reg5.announce(ann(MAC_B, "10.0.0.2", "M", {1}),
                        std::numeric_limits<double>::infinity()).error ==
              nh::Error::NonFinite);

    // capacity + invalid config
    nh::Config small;
    small.maxNodes = 1;
    nh::NodeRegistry reg6(small);
    reg6.announce(ann(MAC_A, "10.4.0.10", "ONE", {1}), 0.0);
    CHECK("capacity", reg6.announce(ann(MAC_B, "10.4.0.11", "TWO", {2}), 0.0)
                              .error == nh::Error::CapacityExceeded);
    nh::Config bad;
    bad.announceTimeoutSec = -1.0;
    CHECK("invalid config", reg6.setConfig(bad) == nh::Error::InvalidConfig);
    nh::NodeRegistry regBad(bad);
    CHECK("ctor config fallback", regBad.config().announceTimeoutSec == 10.0 &&
                                      regBad.lastError() ==
                                          nh::Error::InvalidConfig);

    // snapshot diffing
    nh::NodeRegistry reg7;
    auto d1 = reg7.announce(ann(MAC_A, "10.5.0.10", "D1", {1}), 0.0);
    auto before = reg7.nodes();
    reg7.announce(ann(MAC_B, "10.5.0.11", "D2", {2}), 1.0);
    reg7.tick(11.0, diff);  // D1 stale (silent 11), D2 stale too (10)
    std::vector<std::uint64_t> added, removed, changed;
    nh::NodeRegistry::diffSnapshots(before, reg7.nodes(), added, removed,
                                    changed);
    CHECK("snapshot added", added.size() == 1);
    CHECK("snapshot changed stale", changed.size() == 1 && changed[0] == d1.nodeId);
    CHECK("snapshot none removed", removed.empty());
    nh::NodeRegistry::diffSnapshots(reg7.nodes(), {}, added, removed, changed);
    CHECK("snapshot removed", removed.size() == 2);

    // backoff cap: long-expired node probe interval capped at max
    nh::Config capCfg;
    capCfg.backoffBaseSec = 10.0;
    capCfg.backoffMaxSec = 25.0;
    nh::NodeRegistry reg8(capCfg);
    auto c1 = reg8.announce(ann(MAC_A, "10.6.0.10", "CAP", {1}), 0.0);
    reg8.tick(15.0, diff);           // expired, probe at 25
    reg8.tick(25.0, diff);           // probe1, next 25+min(25,20)=45
    CHECK("cap probe1", reg8.node(c1.nodeId)->nextProbeAt == 45.0);
    reg8.tick(45.0, diff);           // probe2, next 45+min(25,40)=70
    CHECK("cap probe2 capped", reg8.node(c1.nodeId)->nextProbeAt == 70.0);

    // clear resets
    reg8.clear();
    CHECK("clear", reg8.diagnostics().total == 0 &&
                       reg8.diagnostics().announces == 0 && reg8.now() == 0.0);

    std::printf("%s %d/%d\n", failures ? "FAIL" : "PASS", checks - failures,
                checks);
    return failures ? 1 : 0;
}

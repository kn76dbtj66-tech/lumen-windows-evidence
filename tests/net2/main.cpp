// LUMEN net2 tests: tiny self-contained harness (style of tests/netsync).
// Build: g++ -std=c++20 -Wall -Wextra -Iinclude src/net2/*.cpp
//        tests/net2/main.cpp -o /tmp/net2_tests && /tmp/net2_tests
#include "lumen/net2/net2.hpp"

#include <algorithm>
#include <iostream>
#include <variant>

using namespace lumen::net2;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond)                                                            \
    do {                                                                       \
        ++g_checks;                                                            \
        if (!(cond)) {                                                         \
            ++g_failures;                                                      \
            std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond  \
                      << "\n";                                                 \
        }                                                                      \
    } while (0)

static Ipv4 ip(const char* s) {
    Ipv4 v;
    CHECK(Ipv4::parse(s, v));
    return v;
}
static MacAddress mac(const char* s) {
    MacAddress m;
    CHECK(MacAddress::parse(s, m));
    return m;
}
static Cid cid(const char* s) {
    Cid c;
    CHECK(Cid::parse(s, c));
    return c;
}

static void testCommon() {
    CHECK(fnv1a64("") == 14695981039346656037ull);
    CHECK(hex64(0xAB) == "00000000000000ab");
    Ipv4 v;
    CHECK(Ipv4::parse("192.168.1.20", v) && v.toString() == "192.168.1.20");
    CHECK(v.isPrivate() && !v.isMulticast());
    CHECK(!Ipv4::parse("256.1.1.1", v));
    CHECK(!Ipv4::parse("01.2.3.4", v)); // leading zero rejected
    CHECK(!Ipv4::parse("1.2.3", v));
    CHECK(!Ipv4::parse("1.2.3.4.5", v));
    CHECK(!Ipv4::parse("a.b.c.d", v));
    CHECK(ip("239.255.0.1").isMulticast());
    CHECK(ip("255.255.255.255").isBroadcast());
    CHECK(ip("0.0.0.0").isUnspecified());
    CHECK(ip("127.0.0.1").isLoopback());
    CHECK(ip("10.0.0.5").isPrivate() && ip("172.16.0.1").isPrivate() &&
          !ip("172.32.0.1").isPrivate() && !ip("8.8.8.8").isPrivate());

    MacAddress m;
    CHECK(MacAddress::parse("AA:BB:CC:DD:EE:FF", m) &&
          m.toString() == "aa:bb:cc:dd:ee:ff");
    CHECK(MacAddress::parse("aa-bb-cc-dd-ee-ff", m));
    CHECK(!MacAddress::parse("aa:bb:cc:dd:ee", m));
    CHECK(!MacAddress::parse("zz:bb:cc:dd:ee:ff", m));
    CHECK(!MacAddress::parse("aa:bb-cc:dd-ee:ff", m)); // mixed separators
    CHECK(mac("ff:ff:ff:ff:ff:ff").isBroadcast());
    CHECK(mac("01:00:5e:00:00:01").isMulticast());
    CHECK(mac("02:00:00:00:00:01").isLocallyAdministered());
    CHECK(MacAddress{}.isZero());

    Cid c;
    CHECK(Cid::parse("123e4567-e89b-12d3-a456-426614174000", c) &&
          c.toString() == "123e4567-e89b-12d3-a456-426614174000");
    CHECK(!Cid::parse("123e4567e89b12d3a456426614174000", c));
    CHECK(!Cid::parse("xyz", c));
    CHECK(Cid{}.isNil() && !c.isNil());

    CHECK(validDisplayName("Node A", 17));
    CHECK(!validDisplayName("", 17));
    CHECK(!validDisplayName(" padded ", 17));
    CHECK(!validDisplayName(std::string(18, 'x'), 17));
    CHECK(!validDisplayName("bad\x01name", 17));
}

static ArtPollReply nodeA() {
    ArtPollReply r;
    r.ip = ip("2.0.0.10");
    r.mac = mac("00:11:22:33:44:01");
    r.shortName = "NodeA";
    r.longName = "Stage Left Node";
    r.netSwitch = 0;
    r.ports = {{false, true, 0x00, true},   // out 0:0:0
               {false, true, 0x01, false},  // out 0:0:1
               {true, false, 0x10, false}}; // in  0:1:0
    return r;
}
static SacnSource sourceA() {
    SacnSource s;
    s.cid = cid("123e4567-e89b-12d3-a456-426614174000");
    s.name = "Console A";
    s.ip = ip("192.168.1.10");
    s.universes = {1, 2, 3};
    s.priority = 100;
    return s;
}

static void testDiscoveryModel() {
    auto addr = ArtNetPortAddress::from15Bit(0x1234);
    CHECK(addr && addr->net == 0x12 && addr->subnet == 3 && addr->universe == 4);
    CHECK(addr->to15Bit() == 0x1234 && addr->toString() == "18:3:4");
    CHECK(!ArtNetPortAddress::from15Bit(0x8000));
    CHECK(ArtNetPortAddress::from15Bit(0x7FFF)->toString() == "127:15:15");

    ArtPollReply r = nodeA();
    CHECK(r.validate());
    CHECK(r.outputUniverses().size() == 2);
    CHECK(r.outputUniverses()[1].toString() == "0:0:1");
    CHECK(r.inputUniverses().size() == 1 &&
          r.inputUniverses()[0].toString() == "0:1:0");
    CHECK(!r.portAddress(9).has_value());
    ArtPollReply bad = r;
    bad.shortName = std::string(18, 'x');
    CHECK(!bad.validate());
    bad = r; bad.ports.clear(); CHECK(!bad.validate());
    bad = r; bad.ports.assign(5, {false, true, 0, false}); CHECK(!bad.validate());
    bad = r; bad.netSwitch = 128; CHECK(!bad.validate());
    bad = r; bad.ip = ip("239.0.0.1"); CHECK(!bad.validate());
    bad = r; bad.mac = mac("ff:ff:ff:ff:ff:ff"); CHECK(!bad.validate());
    bad = r; bad.bindIndex = 0; CHECK(!bad.validate());

    SacnSource s = sourceA();
    CHECK(s.validate());
    SacnSource bs = s; bs.universes = {3, 1}; CHECK(!bs.validate());
    bs = s; bs.universes = {1, 1}; CHECK(!bs.validate());
    bs = s; bs.universes = {0}; CHECK(!bs.validate());
    bs = s; bs.universes = {64000}; CHECK(!bs.validate());
    bs = s; bs.priority = 201; CHECK(!bs.validate());
    bs = s; bs.cid = Cid{}; CHECK(!bs.validate());
    bs = s; bs.syncUniverse = 64000; CHECK(!bs.validate());

    CHECK(sacnMulticastAddress(1)->toString() == "239.255.0.1");
    CHECK(sacnMulticastAddress(63999)->toString() == "239.255.249.255");
    CHECK(!sacnMulticastAddress(0) && !sacnMulticastAddress(64000));
}

static void testRegistry() {
    DiscoveryRegistry reg(10000);
    std::vector<DiscoveryEvent> ev;
    CHECK(reg.ingestArtNet(nodeA(), 1000, &ev));
    CHECK(ev.size() == 1 && ev[0].kind == DiscoveryEventKind::Appeared);
    CHECK(reg.ingestSacn(sourceA(), 1000, &ev));
    CHECK(reg.size() == 2);
    CHECK(reg.find(DiscoveryRegistry::artNetKey(nodeA())) != nullptr);
    CHECK(reg.find("nope") == nullptr);

    // Refresh with a DHCP move + rename + new universe: all events fire,
    // identity (MAC) survives the IP change.
    ev.clear();
    ArtPollReply moved = nodeA();
    moved.ip = ip("2.0.0.99");
    moved.longName = "Stage Left Node 2";
    moved.ports.push_back({false, true, 0x02, false});
    CHECK(reg.ingestArtNet(moved, 2000, &ev));
    int kinds = 0;
    for (auto& e : ev) kinds |= 1 << static_cast<int>(e.kind);
    CHECK(kinds & (1 << static_cast<int>(DiscoveryEventKind::IpChanged)));
    CHECK(kinds & (1 << static_cast<int>(DiscoveryEventKind::NameChanged)));
    CHECK(kinds & (1 << static_cast<int>(DiscoveryEventKind::UniversesChanged)));
    const auto* n = reg.find(DiscoveryRegistry::artNetKey(nodeA()));
    CHECK(n && n->seenCount == 2 && n->firstSeenMs == 1000 &&
          n->ip().toString() == "2.0.0.99");

    // Duplicate IP: a different node reusing Console A's address.
    ev.clear();
    SacnSource dup = sourceA();
    dup.cid = cid("123e4567-e89b-12d3-a456-426614174001");
    dup.name = "Console B";
    CHECK(reg.ingestSacn(dup, 3000, &ev));
    bool sawDup = false;
    for (auto& e : ev) sawDup |= e.kind == DiscoveryEventKind::DuplicateIp;
    CHECK(sawDup);

    // Invalid ingest is rejected and changes nothing.
    SacnSource invalid = sourceA();
    invalid.priority = 255;
    CHECK(!reg.ingestSacn(invalid, 3000));
    CHECK(reg.size() == 3);

    // Expiry: only nodes older than TTL drop.
    CHECK(reg.expire(11000).empty()); // 11000-1000 == TTL, not stale yet
    auto expired = reg.expire(11001);
    CHECK(expired.size() == 1 && reg.size() == 2); // Console A (t=1000) only
    CHECK(expired[0].kind == DiscoveryEventKind::Expired);
}

static UniverseClaim claim(const char* id, Protocol p, std::uint32_t u,
                           std::uint8_t prio = 100,
                           MergeMode merge = MergeMode::PriorityOnly) {
    UniverseClaim c;
    c.claimantId = id;
    c.claimantName = id;
    c.protocol = p;
    c.universe = u;
    c.priority = prio;
    c.merge = merge;
    return c;
}

static void testConflicts() {
    CHECK(detectConflicts({}).empty());
    CHECK(detectConflicts({claim("A", Protocol::Sacn, 1)}).empty());
    // Same claimant twice is one voice, not a fight.
    CHECK(detectConflicts({claim("A", Protocol::Sacn, 1),
                           claim("A", Protocol::Sacn, 1)})
              .empty());
    // Disabled claims cannot conflict.
    auto off = claim("B", Protocol::Sacn, 1);
    off.enabled = false;
    CHECK(detectConflicts({claim("A", Protocol::Sacn, 1), off}).empty());

    // Tie at top priority: critical duplicate; lower one shadowed (info).
    auto cs = detectConflicts({claim("A", Protocol::Sacn, 1, 100),
                               claim("B", Protocol::Sacn, 1, 100),
                               claim("C", Protocol::Sacn, 1, 50)});
    CHECK(cs.size() == 2);
    CHECK(cs[0].kind == ConflictKind::DuplicateOutput &&
          cs[0].severity == Severity::Critical);
    CHECK(cs[0].claimantIds == std::vector<std::string>({"A", "B"}));
    CHECK(cs[1].kind == ConflictKind::PriorityShadowed &&
          cs[1].claimantIds == std::vector<std::string>({"C"}));
    ConflictOptions terse;
    terse.reportShadowed = false;
    CHECK(detectConflicts({claim("A", Protocol::Sacn, 1, 100),
                           claim("C", Protocol::Sacn, 1, 50)},
                          terse)
              .empty());

    // Merge-mode disagreement among tied sources.
    cs = detectConflicts({claim("A", Protocol::Sacn, 2, 100, MergeMode::Htp),
                          claim("B", Protocol::Sacn, 2, 100, MergeMode::Ltp)});
    CHECK(cs.size() == 2 && cs[1].kind == ConflictKind::MergeModeMismatch);

    // Art-Net has no priority: two nodes, same Port-Address => duplicate.
    cs = detectConflicts({claim("N1", Protocol::ArtNet, 0x001),
                          claim("N2", Protocol::ArtNet, 0x001)});
    CHECK(cs.size() == 1 && cs[0].kind == ConflictKind::DuplicateOutput);

    // Cross-protocol only when the option says numbers are shared.
    std::vector<UniverseClaim> mixed = {claim("N1", Protocol::ArtNet, 1),
                                        claim("A", Protocol::Sacn, 1)};
    CHECK(detectConflicts(mixed).empty());
    ConflictOptions shared;
    shared.treatProtocolsAsSameLogical = true;
    cs = detectConflicts(mixed, shared);
    CHECK(cs.size() == 1 && cs[0].kind == ConflictKind::CrossProtocolOverlap);

    // Invalid claims are reported, not silently dropped.
    cs = detectConflicts({claim("A", Protocol::Sacn, 0),
                          claim("B", Protocol::Sacn, 1, 201),
                          claim("C", Protocol::ArtNet, 0x8000)});
    CHECK(cs.size() == 3);
    for (auto& c : cs) CHECK(c.kind == ConflictKind::InvalidClaim);

    // Claims built from discovery: node outputs + source universes,
    // preview sources excluded.
    DiscoveryRegistry reg;
    CHECK(reg.ingestArtNet(nodeA(), 0));
    CHECK(reg.ingestSacn(sourceA(), 0));
    SacnSource preview = sourceA();
    preview.cid = cid("123e4567-e89b-12d3-a456-426614174002");
    preview.name = "Preview";
    preview.previewData = true;
    preview.ip = ip("192.168.1.11");
    CHECK(reg.ingestSacn(preview, 0));
    auto claims = claimsFromDiscovery(reg);
    CHECK(claims.size() == 2 + 3);
    CHECK(explainConflicts(detectConflicts(claims)).find("No universe") == 0);
    CHECK(explainConflicts(cs).find("invalid-claim") == std::string::npos);
    CHECK(explainConflicts(cs).find("Nothing was changed") !=
          std::string::npos);
}

static Heartbeat hb(const char* id, ConsoleRole role, std::uint64_t seq,
                    const ShowSnapshotMeta& show, std::uint64_t epoch = 1) {
    Heartbeat h;
    h.consoleId = id;
    h.role = role;
    h.sequence = seq;
    h.epoch = epoch;
    h.show = show;
    return h;
}

static void testBackupSync() {
    const auto showV5 = makeSnapshotMeta("Tour", 5, "show-data-v5");
    const auto showV6 = makeSnapshotMeta("Tour", 6, "show-data-v6!");
    const auto showDiv = makeSnapshotMeta("Tour", 5, "edited-elsewhere");

    BackupSyncMonitor mon;
    CHECK(mon.observe(hb("main", ConsoleRole::Primary, 1, showV5), 0));
    CHECK(mon.observe(hb("spare", ConsoleRole::Backup, 1, showV5), 0));
    auto a = mon.assess(1000);
    CHECK(a.primaryAlive && a.backupAlive && !a.splitBrain);
    CHECK(a.sync == SyncState::InSync && a.alarms.empty());
    // Healthy primary: takeover blocked even with confirmation.
    CHECK(!mon.requestTakeover(true, false, 1000).allowed);

    // Replay / regression rejected; stale epoch fenced.
    CHECK(!mon.observe(hb("main", ConsoleRole::Primary, 1, showV5), 1100));
    CHECK(!mon.observe(hb("main", ConsoleRole::Primary, 0, showV5), 1100));
    CHECK(!mon.observe(hb("", ConsoleRole::Primary, 9, showV5), 1100));

    // Primary edits (rev 6), backup still rev 5 => Behind.
    CHECK(mon.observe(hb("main", ConsoleRole::Primary, 2, showV6), 1500));
    CHECK(mon.observe(hb("spare", ConsoleRole::Backup, 2, showV5), 1500));
    a = mon.assess(2000);
    CHECK(a.sync == SyncState::Behind && !a.alarms.empty());

    // Primary dies (timeout 3000): backup behind => blocked without
    // override, allowed with explicit override + confirmation, epoch bumps.
    CHECK(mon.observe(hb("spare", ConsoleRole::Backup, 3, showV5), 5000));
    a = mon.assess(5000);
    CHECK(!a.primaryAlive && a.backupAlive && a.sync == SyncState::Behind);
    CHECK(!mon.requestTakeover(false, true, 5000).allowed); // no confirm
    CHECK(!mon.requestTakeover(true, false, 5000).allowed); // out of sync
    auto d = mon.requestTakeover(true, true, 5000);
    CHECK(d.allowed && d.newEpoch == 2);

    // In-sync backup + dead primary: clean takeover.
    BackupSyncMonitor mon2;
    CHECK(mon2.observe(hb("main", ConsoleRole::Primary, 1, showV5), 0));
    CHECK(mon2.observe(hb("spare", ConsoleRole::Backup, 1, showV5), 4000));
    d = mon2.requestTakeover(true, false, 4000);
    CHECK(d.allowed && d.newEpoch == 2);

    // Diverged: same revision, different digest.
    BackupSyncMonitor mon3;
    CHECK(mon3.observe(hb("main", ConsoleRole::Primary, 1, showV5), 0));
    CHECK(mon3.observe(hb("spare", ConsoleRole::Backup, 1, showDiv), 0));
    CHECK(mon3.assess(0).sync == SyncState::Diverged);

    // Split-brain: two live primaries block everything.
    BackupSyncMonitor mon4;
    CHECK(mon4.observe(hb("main", ConsoleRole::Primary, 1, showV5), 0));
    CHECK(mon4.observe(hb("spare", ConsoleRole::Primary, 1, showV5), 0));
    CHECK(mon4.observe(hb("third", ConsoleRole::Backup, 1, showV5), 0));
    a = mon4.assess(0);
    CHECK(a.splitBrain);
    CHECK(!mon4.requestTakeover(true, true, 0).allowed);
    CHECK(explainAssessment(a).find("SPLIT-BRAIN") != std::string::npos);

    // No backup at all: alarm, sync unknown.
    BackupSyncMonitor mon5;
    CHECK(mon5.observe(hb("main", ConsoleRole::Primary, 1, showV5), 0));
    a = mon5.assess(0);
    CHECK(!a.backupAlive && a.sync == SyncState::Unknown && !a.alarms.empty());
}

static void testSnapshotTransfer() {
    const std::string payload(2500, 'x');
    SnapshotTransfer t;
    CHECK(t.begin(makeSnapshotMeta("Tour", 7, payload), 1000));
    CHECK(t.chunkCount() == 3 && t.progressPermille() == 0);
    CHECK(t.missingChunks() == std::vector<std::uint32_t>({0, 1, 2}));
    auto chunk = [&](std::uint32_t i) {
        return payload.substr(i * 1000, 1000);
    };
    // Out of order + duplicate identical chunk: fine.
    CHECK(t.offerChunk(2, payload.substr(2000), fnv1a64(payload.substr(2000))));
    CHECK(t.offerChunk(0, chunk(0), fnv1a64(chunk(0))));
    CHECK(t.offerChunk(0, chunk(0), fnv1a64(chunk(0))));
    CHECK(!t.complete() && t.assemble().empty());
    CHECK(t.missingChunks() == std::vector<std::uint32_t>({1}));
    // Corrupt / wrong-size / out-of-range chunks rejected.
    CHECK(!t.offerChunk(1, chunk(1), 12345));
    CHECK(!t.offerChunk(1, "short", fnv1a64("short")));
    CHECK(!t.offerChunk(3, chunk(0), fnv1a64(chunk(0))));
    CHECK(t.offerChunk(1, chunk(1), fnv1a64(chunk(1))));
    CHECK(t.complete() && t.progressPermille() == 1000);
    CHECK(t.assemble() == payload && t.verifyDigest());

    // Empty show: zero chunks, immediately complete.
    SnapshotTransfer empty;
    CHECK(empty.begin(makeSnapshotMeta("Empty", 1, ""), 512));
    CHECK(empty.complete() && empty.verifyDigest());
    CHECK(!empty.begin(makeSnapshotMeta("X", 1, "y"), 0));
}


// ---- wire packet builders (test harness only; production net2 has no
// transmit path — these bytes are fed to parsers / a loopback listener) ----
#include <chrono>
#include <cstring>
#include <thread>
#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

static void putBe16(std::vector<std::uint8_t>& d, std::size_t o, std::uint16_t v) {
    d[o] = std::uint8_t(v >> 8); d[o + 1] = std::uint8_t(v);
}
static void putBe32(std::vector<std::uint8_t>& d, std::size_t o, std::uint32_t v) {
    d[o] = std::uint8_t(v >> 24); d[o + 1] = std::uint8_t(v >> 16);
    d[o + 2] = std::uint8_t(v >> 8); d[o + 3] = std::uint8_t(v);
}
static void putName(std::vector<std::uint8_t>& d, std::size_t o, std::size_t len,
                    const std::string& s) {
    for (std::size_t i = 0; i < len && i < s.size(); ++i)
        d[o + i] = std::uint8_t(s[i]);
}
static std::vector<std::uint8_t> makeArtDmx(std::uint8_t seq, std::uint16_t pa15,
                                            std::vector<std::uint8_t> slots) {
    std::vector<std::uint8_t> d(18 + slots.size(), 0);
    std::memcpy(d.data(), "Art-Net\0", 8);
    d[8] = 0x00; d[9] = 0x50; // OpDmx LE
    putBe16(d, 10, 14);
    d[12] = seq; d[13] = 0;
    d[14] = std::uint8_t(pa15 & 0xFF); d[15] = std::uint8_t((pa15 >> 8) & 0x7F);
    putBe16(d, 16, std::uint16_t(slots.size()));
    std::copy(slots.begin(), slots.end(), d.begin() + 18);
    return d;
}
static std::vector<std::uint8_t> makeArtPollReply() {
    std::vector<std::uint8_t> d(239, 0);
    std::memcpy(d.data(), "Art-Net\0", 8);
    d[8] = 0x00; d[9] = 0x21; // OpPollReply LE
    d[10] = 127; d[11] = 0; d[12] = 0; d[13] = 1;
    d[14] = std::uint8_t(6454 & 0xFF); d[15] = std::uint8_t(6454 >> 8);
    putBe16(d, 16, 0x0102);
    d[18] = 1; d[19] = 2; // NetSwitch=1 SubSwitch=2
    putBe16(d, 20, 0x1234);
    d[24] = 0x34; d[25] = 0x12; // ESTA LE
    putName(d, 26, 18, "NodeA");
    putName(d, 44, 64, "Loopback Node A");
    putName(d, 108, 64, "OK");
    putBe16(d, 172, 2);
    d[174] = 0xC0; d[175] = 0x80; // port0 in+out, port1 out
    d[182] = 0x02;                // GoodOutput RDM bit
    d[186] = 0x21;                // SwIn port0
    d[190] = 0x21; d[191] = 0x22; // SwOut
    d[200] = 0;                   // StyleNode
    std::uint8_t macb[6] = {0x02, 0x00, 0x4C, 0x55, 0x4D, 0x01};
    std::copy(macb, macb + 6, d.begin() + 201);
    d[207] = 127; d[210] = 1; d[211] = 1;
    d[212] = 0x0E; // status2 dhcp capable+enabled+web
    return d;
}
static void sacnRoot(std::vector<std::uint8_t>& d, const Cid& c,
                     std::uint32_t rootVec, std::uint32_t frameVec) {
    putBe16(d, 0, 0x0010); putBe16(d, 2, 0x0000);
    std::memcpy(d.data() + 4, "ASC-E1.17\0\0\0", 12);
    putBe32(d, 18, rootVec);
    std::copy(c.bytes.begin(), c.bytes.end(), d.begin() + 22);
    putBe32(d, 40, frameVec);
}
static void sacnFlags(std::vector<std::uint8_t>& d, std::size_t o) {
    putBe16(d, o, std::uint16_t(0x7000 | (d.size() - o)));
}
static std::vector<std::uint8_t> makeSacnData(
    const Cid& c, const std::string& name, std::uint8_t prio,
    std::uint16_t universe, std::uint8_t seq, std::vector<std::uint8_t> slots,
    std::uint8_t options = 0, std::uint16_t syncUni = 0,
    std::uint8_t startCode = 0) {
    std::vector<std::uint8_t> d(126 + slots.size(), 0);
    sacnRoot(d, c, 0x00000004, 0x00000002);
    putName(d, 44, 64, name);
    d[108] = prio; putBe16(d, 109, syncUni); d[111] = seq; d[112] = options;
    putBe16(d, 113, universe);
    d[117] = 0x02; d[118] = 0xA1; putBe16(d, 119, 0); putBe16(d, 121, 1);
    putBe16(d, 123, std::uint16_t(slots.size() + 1));
    d[125] = startCode;
    std::copy(slots.begin(), slots.end(), d.begin() + 126);
    sacnFlags(d, 16); sacnFlags(d, 38); sacnFlags(d, 115);
    return d;
}
static std::vector<std::uint8_t> makeSacnDiscovery(
    const Cid& c, const std::string& name, std::uint8_t page,
    std::uint8_t lastPage, std::vector<std::uint16_t> universes) {
    std::vector<std::uint8_t> d(120 + universes.size() * 2, 0);
    sacnRoot(d, c, 0x00000008, 0x00000002);
    putName(d, 44, 64, name);
    putBe32(d, 114, 0x00000001);
    d[118] = page; d[119] = lastPage;
    for (std::size_t i = 0; i < universes.size(); ++i)
        putBe16(d, 120 + i * 2, universes[i]);
    sacnFlags(d, 16); sacnFlags(d, 38); sacnFlags(d, 112);
    return d;
}
static std::vector<std::uint8_t> makeSacnSync(const Cid& c, std::uint8_t seq,
                                               std::uint16_t syncUni) {
    std::vector<std::uint8_t> d(49, 0);
    sacnRoot(d, c, 0x00000008, 0x00000001);
    d[44] = seq; putBe16(d, 45, syncUni);
    sacnFlags(d, 16); sacnFlags(d, 38);
    return d;
}
static Cid cidA() { return cid("11111111-2222-4333-8444-555555555555"); }
static Cid cidB() { return cid("aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee"); }

static void testPacketParsers() {
    auto dmx = makeArtDmx(7, 0x123, {10, 20, 30, 40});
    auto o = parseDatagram(dmx);
    CHECK(o && std::holds_alternative<ArtDmxPacket>(o.packet));
    const auto& ap = std::get<ArtDmxPacket>(o.packet);
    CHECK(ap.sequence == 7 && ap.portAddress.net == 1 &&
          ap.portAddress.subnet == 2 && ap.portAddress.universe == 3);
    CHECK(ap.slots == std::vector<std::uint8_t>({10, 20, 30, 40}));
    // Odd length / truncation / bad protver / reserved net bit.
    auto bad = makeArtDmx(1, 0, {1, 2, 3});
    CHECK(!parseDatagram(bad) && parseDatagram(bad).error == ParseError::BadLength);
    bad = dmx; bad.pop_back();
    CHECK(parseDatagram(bad).error == ParseError::LengthMismatch);
    bad = dmx; putBe16(bad, 10, 13);
    CHECK(parseDatagram(bad).error == ParseError::BadVersion);
    bad = dmx; bad[15] |= 0x80;
    CHECK(parseDatagram(bad).error == ParseError::InvalidField);
    bad = dmx; bad.push_back(0xFF);
    CHECK(parseDatagram(bad) && std::get<ArtDmxPacket>(parseDatagram(bad).packet).trailingBytes);
    // ArtPoll: recognised, never answered (listen-only).
    std::vector<std::uint8_t> poll(14, 0);
    std::memcpy(poll.data(), "Art-Net\0", 8); poll[8] = 0x00; poll[9] = 0x20;
    putBe16(poll, 10, 14);
    CHECK(parseDatagram(poll).error == ParseError::UnsupportedOpCode);

    auto rep = parseDatagram(makeArtPollReply());
    CHECK(rep && std::holds_alternative<ArtPollReplyPacket>(rep.packet));
    const auto& node = std::get<ArtPollReplyPacket>(rep.packet).node;
    CHECK(node.shortName == "NodeA" && node.netSwitch == 1 && node.ports.size() == 2);
    CHECK(node.outputUniverses().size() == 2);
    CHECK(node.outputUniverses()[0].toString() == "1:2:1");
    CHECK(node.validate());
    auto shortRep = makeArtPollReply(); shortRep.resize(100);
    CHECK(parseDatagram(shortRep).error == ParseError::TooShort);

    auto sd = makeSacnData(cidA(), "Console A", 150, 42, 9, {255, 0, 128});
    o = parseDatagram(sd);
    CHECK(o && std::holds_alternative<SacnDataPacket>(o.packet));
    const auto& sp = std::get<SacnDataPacket>(o.packet);
    CHECK(sp.priority == 150 && sp.universe == 42 && sp.sequence == 9 &&
          sp.slots.size() == 3 && sp.sourceName == "Console A");
    bad = sd; bad[108] = 201;
    CHECK(parseDatagram(bad).error == ParseError::InvalidField);
    bad = sd; putBe16(bad, 113, 64000); sacnFlags(bad, 16); sacnFlags(bad, 38);
    CHECK(parseDatagram(bad).error == ParseError::InvalidField);
    bad = sd; bad.pop_back();
    CHECK(!parseDatagram(bad));
    bad = sd; std::fill(bad.begin() + 22, bad.begin() + 38, 0);
    CHECK(parseDatagram(bad).error == ParseError::InvalidField); // nil CID

    o = parseDatagram(makeSacnDiscovery(cidA(), "Console A", 0, 1, {1, 2, 42}));
    CHECK(o && std::get<SacnDiscoveryPacket>(o.packet).universes.size() == 3);
    CHECK(parseDatagram(makeSacnDiscovery(cidA(), "A", 2, 1, {1})).error ==
          ParseError::InvalidField);
    o = parseDatagram(makeSacnSync(cidA(), 3, 99));
    CHECK(o && std::get<SacnSyncPacket>(o.packet).syncUniverse == 99);
    CHECK(parseDatagram(std::vector<std::uint8_t>{1, 2, 3}).error ==
          ParseError::UnknownProtocol);
    CHECK(!parseDatagram(std::span<const std::uint8_t>{}));
}

static void testReceiveEngineArtNet() {
    ReceiveEngine e;
    auto r = e.ingest(makeArtDmx(1, 0x005, {100, 0, 50, 0}), ip("127.0.0.1"), 6454, 1000);
    CHECK(r.kind == IngestKind::AppliedToMonitor && r.universeKey == "artnet:0:0:5");
    const auto* m = e.monitor("artnet:0:0:5");
    CHECK(m && m->slot(0) == 100 && m->slot(2) == 50 && m->slotCount == 4);
    // Duplicate + out-of-order sequences dropped, monitor unchanged.
    CHECK(e.ingest(makeArtDmx(1, 0x005, {1, 1, 1, 1}), ip("127.0.0.1"), 6454, 1010).kind == IngestKind::Dropped);
    CHECK(e.ingest(makeArtDmx(0, 0x005, {2, 2, 2, 2}), ip("127.0.0.1"), 6454, 1020).kind ==
          IngestKind::AppliedToMonitor); // seq 0 = sequencing disabled
    CHECK(e.monitor("artnet:0:0:5")->slot(0) == 2);
    CHECK(e.stats().duplicates == 1);
    // Latest merge: second source takes over; HTP after config change.
    e.ingest(makeArtDmx(1, 0x005, {0, 200, 0, 0}), ip("127.0.0.2"), 6454, 1030);
    m = e.monitor("artnet:0:0:5");
    CHECK(m->slot(0) == 0 && m->slot(1) == 200 && m->winningSourceId == "artnet:127.0.0.2");
    ReceiverConfig cfg = e.config(); cfg.artNetMerge = ArtNetMergeMode::Htp;
    CHECK(e.applyConfig(cfg, "test htp"));
    e.ingest(makeArtDmx(2, 0x005, {0, 10, 0, 0}), ip("127.0.0.2"), 6454, 1040);
    m = e.monitor("artnet:0:0:5");
    CHECK(m->slot(0) == 2 && m->slot(1) == 10); // HTP of {2,2,2,2} & {0,10,0,0}
    CHECK(e.undoConfig() && e.config().artNetMerge == ArtNetMergeMode::Latest);
    // Disabled universe + capacity bounds.
    ReceiverConfig c2; c2.enabledUniverses = {"sacn:1"}; c2.maxUniverses = 1;
    ReceiveEngine e2(c2);
    CHECK(e2.ingest(makeArtDmx(1, 0, {1, 2}), ip("127.0.0.1"), 6454, 0).kind == IngestKind::Dropped);
    CHECK(e2.stats().universeDisabledDrops == 1);
    // Config text round-trip + strictness.
    ReceiverConfig c3; c3.artNetMerge = ArtNetMergeMode::Htp; c3.sourceTimeoutMs = 3000;
    c3.enabledUniverses = {"sacn:1", "artnet:0:0:5"};
    ReceiverConfig c4;
    CHECK(c4.fromText(c3.toText()) && c4.artNetMerge == ArtNetMergeMode::Htp &&
          c4.sourceTimeoutMs == 3000 && c4.enabledUniverses.size() == 2);
    CHECK(!c4.fromText("bogus_key=1\n"));
    CHECK(!c4.fromText("source_timeout_ms=5\n"));
    CHECK(!c4.fromText("artnet_merge=sideways\n"));
}

static void testReceiveEngineSacn() {
    ReceiveEngine e;
    // Priority arbitration: B(150) shadows A(100); A keeps sending.
    CHECK(e.ingest(makeSacnData(cidA(), "A", 100, 1, 1, {10, 10}), ip("127.0.0.1"), 5568, 1000).kind == IngestKind::AppliedToMonitor);
    CHECK(e.ingest(makeSacnData(cidB(), "B", 150, 1, 1, {20, 5}), ip("127.0.0.2"), 5568, 1010).kind == IngestKind::AppliedToMonitor);
    CHECK(e.ingest(makeSacnData(cidA(), "A", 100, 1, 2, {99, 99}), ip("127.0.0.1"), 5568, 1020).kind == IngestKind::Shadowed);
    const auto* m = e.monitor("sacn:1");
    CHECK(m->slot(0) == 20 && m->winningPriority == 150);
    auto srcs = e.sources("sacn:1");
    CHECK(srcs.size() == 2);
    // Equal priority merges HTP.
    e.ingest(makeSacnData(cidA(), "A", 150, 1, 3, {99, 1}), ip("127.0.0.1"), 5568, 1030);
    m = e.monitor("sacn:1");
    CHECK(m->slot(0) == 99 && m->slot(1) == 5);
    // Stream termination of A -> B alone again.
    auto term = makeSacnData(cidA(), "A", 150, 1, 4, {0, 0}, 0x40);
    CHECK(e.ingest(term, ip("127.0.0.1"), 5568, 1040).kind == IngestKind::Terminated);
    CHECK(e.monitor("sacn:1")->slot(0) == 20 && e.sources("sacn:1").size() == 1);
    // Preview excluded; non-DMX start code dropped.
    CHECK(e.ingest(makeSacnData(cidA(), "A", 200, 1, 1, {255, 255}, 0x80), ip("127.0.0.1"), 5568, 1050).kind == IngestKind::PreviewExcluded);
    CHECK(e.monitor("sacn:1")->slot(0) == 20);
    CHECK(e.ingest(makeSacnData(cidB(), "B", 150, 1, 2, {1, 2}, 0, 0, 0xCC), ip("127.0.0.2"), 5568, 1060).kind == IngestKind::Dropped);
    CHECK(e.stats().previewExcluded == 1 && e.stats().nonDmxStartCode == 1);
    // Timeout takeover: B silent, A (preview cleared, prio 120) resumes.
    e.ingest(makeSacnData(cidA(), "A", 120, 1, 2, {77, 0}), ip("127.0.0.1"), 5568, 4000);
    CHECK(e.monitor("sacn:1")->slot(0) == 20); // B still within timeout? no: B last 1060, now 4000 -> tick needed
    auto ev = e.tick(4000);
    bool lost = false;
    for (auto& x : ev) if (x.kind == ReceiveEventKind::SourceLost) lost = true;
    CHECK(lost);
    CHECK(e.monitor("sacn:1")->slot(0) == 77 && e.monitor("sacn:1")->winningPriority == 120);
    // Discovery: data packets + paged universe discovery + ArtPollReply.
    CHECK(e.discovery().find("sacn:" + cidA().toString()) != nullptr);
    e.ingest(makeSacnDiscovery(cidB(), "B", 0, 1, {1, 2}), ip("127.0.0.2"), 5568, 4100);
    e.ingest(makeSacnDiscovery(cidB(), "B", 1, 1, {3, 64000 - 1}), ip("127.0.0.2"), 5568, 4110);
    const auto* nodeB = e.discovery().find("sacn:" + cidB().toString());
    CHECK(nodeB && nodeB->sacn && nodeB->sacn->universes.size() == 4);
    CHECK(e.ingest(makeArtPollReply(), ip("127.0.0.1"), 6454, 4200).kind == IngestKind::DiscoveryOnly);
    CHECK(e.discovery().size() >= 3);
    CHECK(e.explainState(4200).find("Listen-only") != std::string::npos);
    CHECK(e.monitorCsv("sacn:1").find("sacn:1,1,77") != std::string::npos);
}

static void testSacnSync() {
    ReceiveEngine e;
    // Held until sync packet on universe 99.
    CHECK(e.ingest(makeSacnData(cidA(), "A", 100, 7, 1, {55, 0}, 0, 99), ip("127.0.0.1"), 5568, 1000).kind == IngestKind::HeldForSync);
    const auto* m = e.monitor("sacn:7");
    CHECK(m && m->framesApplied == 0 && m->slot(0) == 0);
    CHECK(e.ingest(makeSacnSync(cidA(), 1, 99), ip("127.0.0.1"), 5568, 1010).kind == IngestKind::SyncOnly);
    CHECK(e.monitor("sacn:7")->slot(0) == 55);
    // Force-sync applies immediately; hold timeout applies on tick.
    CHECK(e.ingest(makeSacnData(cidA(), "A", 100, 7, 2, {66, 0}, 0x20, 99), ip("127.0.0.1"), 5568, 1020).kind == IngestKind::AppliedToMonitor);
    CHECK(e.ingest(makeSacnData(cidA(), "A", 100, 7, 3, {77, 0}, 0, 99), ip("127.0.0.1"), 5568, 1030).kind == IngestKind::HeldForSync);
    e.tick(1030 + 2501);
    CHECK(e.monitor("sacn:7")->slot(0) == 77);
    bool expired = false;
    for (auto& x : e.drainEvents())
        if (x.kind == ReceiveEventKind::SyncExpired) expired = true;
    CHECK(expired);
}

static void testMalformedFuzz() {
    ReceiveEngine e;
    std::vector<std::vector<std::uint8_t>> seeds = {
        makeArtDmx(1, 5, std::vector<std::uint8_t>(512, 0x5A)),
        makeArtPollReply(),
        makeSacnData(cidA(), "Fuzz", 100, 1, 1, std::vector<std::uint8_t>(512, 0xA5)),
        makeSacnDiscovery(cidA(), "Fuzz", 0, 0, {1, 2, 3}),
        makeSacnSync(cidA(), 1, 99)};
    std::uint64_t rng = 0x123456789abcdef0ull;
    auto next = [&] { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng; };
    const int kIter = 30000;
    for (int i = 0; i < kIter; ++i) {
        auto d = seeds[next() % seeds.size()];
        int mutations = 1 + int(next() % 8);
        for (int k = 0; k < mutations; ++k) {
            switch (next() % 3) {
                case 0: if (!d.empty()) d[next() % d.size()] = std::uint8_t(next()); break;
                case 1: if (d.size() > 1) d.resize(next() % d.size()); break;
                default: d.push_back(std::uint8_t(next())); break;
            }
        }
        e.ingest(d, ip("127.0.0.9"), 6454, 1000 + i); // must never crash/UB
    }
    // Pure garbage too.
    for (int i = 0; i < 2000; ++i) {
        std::vector<std::uint8_t> d(next() % 700);
        for (auto& b : d) b = std::uint8_t(next());
        e.ingest(d, ip("127.0.0.9"), 5568, 50000 + i);
    }
    CHECK(e.stats().datagrams == std::uint64_t(kIter + 2000));
    CHECK(e.stats().malformed > 0);
    std::uint64_t byError = 0;
    for (auto& [k, v] : e.stats().malformedByError) byError += v;
    CHECK(byError == e.stats().malformed);
    e.tick(100000); // expiry over fuzz state must be safe
    std::cout << "net2 fuzz: " << e.stats().malformed << " malformed / "
              << e.stats().datagrams << " datagrams\n";
}

static void testIngestPerf() {
    ReceiveEngine e;
    auto pkt = makeSacnData(cidA(), "Perf", 100, 1, 0,
                            std::vector<std::uint8_t>(512, 0x33));
    auto t0 = std::chrono::steady_clock::now();
    const int kN = 20000;
    for (int i = 0; i < kN; ++i) {
        pkt[111] = std::uint8_t(i + 1);
        e.ingest(pkt, ip("127.0.0.1"), 5568, 1000 + i);
    }
    double ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - t0).count();
    std::cout << "net2 perf: " << kN << " sACN frames in " << ms << " ms ("
              << (ms * 1000.0 / kN) << " us/frame, budget 1000 us)\n";
    CHECK(ms / kN < 1.0);
}

#ifndef _WIN32
static void testUdpLoopbackE2e() {
    ReceiveEngine engine;
    UdpListener listener;
    UdpListenConfig cfg;
    cfg.bindAddress = ip("127.0.0.1");
    cfg.port = 0; // ephemeral
    CHECK(listener.open(cfg));
    CHECK(listener.isOpen() && listener.boundPort() != 0);
    // Invalid multicast universe is rejected and leaves listener closed.
    UdpListener badListener;
    UdpListenConfig badCfg = cfg; badCfg.sacnMulticastUniverses = {64000};
    CHECK(!badListener.open(badCfg) && !badListener.isOpen());

    // Test-harness sender socket (production code has no send API).
    int tx = ::socket(AF_INET, SOCK_DGRAM, 0);
    CHECK(tx >= 0);
    sockaddr_in dst{};
    dst.sin_family = AF_INET;
    dst.sin_port = htons(listener.boundPort());
    dst.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    // connect()+send(): this sandbox's seccomp blocks sendto() with
    // EPERM even on loopback; connected UDP send is equivalent here.
    CHECK(::connect(tx, reinterpret_cast<sockaddr*>(&dst), sizeof(dst)) == 0);
    auto sendPkt = [&](const std::vector<std::uint8_t>& d) {
        ssize_t n = ::send(tx, d.data(), d.size(), 0);
        CHECK(n == ssize_t(d.size()));
    };
    sendPkt(makeArtDmx(1, 0x005, {200, 100, 50, 0}));
    sendPkt(makeSacnData(cidA(), "Loop A", 100, 1, 1, {11, 22, 33}));
    sendPkt(makeSacnData(cidB(), "Loop B", 180, 1, 1, {44, 0, 0}));
    sendPkt(makeArtPollReply());
    sendPkt(makeSacnDiscovery(cidA(), "Loop A", 0, 0, {1, 9}));
    sendPkt(std::vector<std::uint8_t>{'g', 'a', 'r', 'b', 'a', 'g', 'e'});
    // ArtPoll must NOT be answered: listen-only proof.
    std::vector<std::uint8_t> poll(14, 0);
    std::memcpy(poll.data(), "Art-Net\0", 8); poll[8] = 0x00; poll[9] = 0x20;
    putBe16(poll, 10, 14);
    sendPkt(poll);

    int total = 0;
    for (int i = 0; i < 100 && total < 7; ++i) {
        total += listener.poll(engine, 1000);
        if (total < 7) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK(total == 7);
    CHECK(listener.stats().datagramsReceived == 7);
    const auto* am = engine.monitor("artnet:0:0:5");
    CHECK(am && am->slot(0) == 200 && am->slot(1) == 100);
    const auto* sm = engine.monitor("sacn:1");
    CHECK(sm && sm->slot(0) == 44 && sm->winningPriority == 180); // B wins
    CHECK(engine.discovery().size() == 3); // nodeA + cidA + cidB
    CHECK(engine.stats().malformed == 2);  // garbage + ArtPoll unsupported
    CHECK(engine.stats().unsupported == 1);
    // No reply datagram arrives back at the sender.
    timeval tv{0, 200000};
    setsockopt(tx, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    std::uint8_t buf[512];
    ssize_t n = ::recvfrom(tx, buf, sizeof(buf), 0, nullptr, nullptr);
    CHECK(n < 0); // timeout: listener transmitted nothing
    ::close(tx);
    listener.close();
    CHECK(!listener.isOpen() && listener.poll(engine, 2000) == -1);
    std::cout << "net2 loopback e2e: 7 datagrams, monitor+discovery OK, "
                 "no reply to ArtPoll (listen-only)\n";
}
#endif

int main() {
    testCommon();
    testDiscoveryModel();
    testRegistry();
    testConflicts();
    testBackupSync();
    testSnapshotTransfer();
    testPacketParsers();
    testReceiveEngineArtNet();
    testReceiveEngineSacn();
    testSacnSync();
    testMalformedFuzz();
    testIngestPerf();
#ifndef _WIN32
    testUdpLoopbackE2e();
#endif
    std::cout << "net2: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures ? 1 : 0;
}

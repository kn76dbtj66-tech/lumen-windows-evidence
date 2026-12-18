// LUMEN netsync tests: tiny self-contained harness (style of tests/reliability).
// Build: g++ -std=c++20 -Wall -Wextra -Iinclude src/netsync/*.cpp
//        tests/netsync/main.cpp -o /tmp/netsync_tests && /tmp/netsync_tests
#include "lumen/netsync/netsync.hpp"

#include <chrono>
#include <iostream>

using namespace lumen::netsync;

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

static VersionedValue vv(const std::string& value, const std::string& writer,
                         std::uint64_t lamport, VectorClock clock,
                         bool tombstone = false) {
    VersionedValue v;
    v.value = value;
    v.writer = writer;
    v.lamport = lamport;
    v.epoch = 1;
    v.tombstone = tombstone;
    v.clock = std::move(clock);
    return v;
}
static VectorClock clockOf(std::initializer_list<std::pair<const char*, int>> e) {
    VectorClock c;
    for (auto& [id, n] : e) c.entries[id] = static_cast<std::uint64_t>(n);
    return c;
}

static void testCommon() {
    CHECK(crc32("123456789") == 0xCBF43926u);
    CHECK(base64Encode("hello?") == "aGVsbG8/");
    std::string out;
    CHECK(base64Decode("aGVsbG8/", out) && out == "hello?");
    CHECK(!base64Decode("!!bad!!", out));
    CHECK(!base64Decode("abc", out)); // not multiple of 4
    const std::string binary("\x00\xff\x01\xfe", 4);
    CHECK(base64Decode(base64Encode(binary), out) && out == binary);
    const std::string nasty = "a=b\tc\nd,e:f%g\x01h";
    CHECK(unescapeField(escapeField(nasty), out) && out == nasty);
    CHECK(!unescapeField("bad%2", out));
    CHECK(!unescapeField("bad%zz", out));
    DeterministicRng a{42}, b{42};
    for (int i = 0; i < 100; ++i) CHECK(a.next() == b.next());
    DeterministicRng c{7};
    CHECK(!c.chancePermille(0) && c.chancePermille(1000));
    CHECK(validNodeId("console-A.1") && !validNodeId("") && !validNodeId("a b") &&
          !validNodeId("a/b"));
}

static void testVectorClock() {
    VectorClock a = clockOf({{"A", 2}, {"B", 1}});
    VectorClock b = clockOf({{"A", 1}, {"B", 1}});
    VectorClock c = clockOf({{"A", 1}, {"B", 3}});
    CHECK(a.compare(b) == ClockRelation::After);
    CHECK(b.compare(a) == ClockRelation::Before);
    CHECK(a.compare(a) == ClockRelation::Equal);
    CHECK(a.compare(c) == ClockRelation::Concurrent);
    CHECK(VectorClock{}.compare(VectorClock{}) == ClockRelation::Equal);
    a.merge(c);
    CHECK(a.get("A") == 2 && a.get("B") == 3 && a.get("ZZ") == 0);
    VectorClock parsed;
    CHECK(VectorClock::parse(a.serialize(), parsed) && parsed == a);
    CHECK(VectorClock::parse("", parsed) && parsed.entries.empty());
    CHECK(!VectorClock::parse("A", parsed));
    CHECK(!VectorClock::parse("A:x", parsed));
    CHECK(!VectorClock::parse(":3", parsed));
}

static void testConflictPolicies() {
    // Dominance: no conflict regardless of policy.
    auto older = vv("old", "A", 1, clockOf({{"A", 1}}));
    auto newer = vv("new", "A", 2, clockOf({{"A", 2}}));
    auto r = resolveConflict("k", older, newer, ConflictPolicy::Manual, "A", 0);
    CHECK(!r.conflict && r.takeRemote && r.merged.value == "new");
    r = resolveConflict("k", newer, older, ConflictPolicy::Manual, "A", 0);
    CHECK(!r.conflict && !r.takeRemote && r.merged.value == "new");

    // Concurrent, different: LWW by lamport, symmetric both directions.
    auto x = vv("from-A", "A", 5, clockOf({{"A", 5}, {"B", 2}}));
    auto y = vv("from-B", "B", 3, clockOf({{"A", 2}, {"B", 3}}));
    r = resolveConflict("k", x, y, ConflictPolicy::LastWriterWins, "", 0);
    CHECK(r.conflict && !r.takeRemote && r.merged.value == "from-A");
    auto r2 = resolveConflict("k", y, x, ConflictPolicy::LastWriterWins, "", 0);
    CHECK(r2.conflict && r2.takeRemote && r2.merged.value == "from-A");
    CHECK(r.merged.clock == r2.merged.clock); // convergence of metadata too
    // Lamport tie -> writer id tiebreak, still symmetric.
    auto x2 = vv("from-A", "A", 4, clockOf({{"A", 4}}));
    auto y2 = vv("from-B", "B", 4, clockOf({{"B", 4}}));
    CHECK(resolveConflict("k", x2, y2, ConflictPolicy::LastWriterWins, "", 0)
              .merged.value == "from-B");
    CHECK(resolveConflict("k", y2, x2, ConflictPolicy::LastWriterWins, "", 0)
              .merged.value == "from-B");
    // Concurrent identical content: converge silently.
    auto y3 = vv("from-A", "B", 9, clockOf({{"B", 9}}));
    r = resolveConflict("k", x, y3, ConflictPolicy::LastWriterWins, "", 0);
    CHECK(!r.conflict && r.merged.value == "from-A");

    // PrimaryWins overrides lamport.
    r = resolveConflict("k", x, y, ConflictPolicy::PrimaryWins, "B", 0);
    CHECK(r.conflict && r.takeRemote && r.merged.value == "from-B");
    r = resolveConflict("k", y, x, ConflictPolicy::PrimaryWins, "B", 0);
    CHECK(r.conflict && !r.takeRemote && r.merged.value == "from-B");

    // HighestNumeric (fader levels), with LWW fallback for non-numeric.
    auto f1 = vv("0.75", "A", 1, clockOf({{"A", 1}}));
    auto f2 = vv("0.40", "B", 9, clockOf({{"B", 9}}));
    r = resolveConflict("fader:1", f1, f2, ConflictPolicy::HighestNumeric, "", 0);
    CHECK(r.conflict && !r.takeRemote && r.merged.value == "0.75");
    auto s1 = vv("red", "A", 1, clockOf({{"A", 1}}));
    r = resolveConflict("k", s1, f2, ConflictPolicy::HighestNumeric, "", 0);
    CHECK(r.merged.value == "0.40"); // fallback: higher lamport

    // Manual: keep local, flag for operator.
    r = resolveConflict("k", x, y, ConflictPolicy::Manual, "", 0);
    CHECK(r.conflict && r.needsManual && !r.takeRemote);

    // Tombstone vs concurrent write under LWW.
    auto del = vv("", "A", 6, clockOf({{"A", 6}, {"B", 2}}), true);
    r = resolveConflict("k", del, y, ConflictPolicy::LastWriterWins, "", 0);
    CHECK(r.conflict && r.merged.tombstone);
}

static void testDocument() {
    ReplicatedDocument doc;
    doc.setLocal("cue:1:fade", vv("3.0", "A", 1, clockOf({{"A", 1}})));
    CHECK(doc.get("cue:1:fade").value() == "3.0");
    CHECK(!doc.get("missing").has_value());
    // Duplicate + stale are no-ops; newer applies.
    CHECK(doc.applyRemote("cue:1:fade", vv("3.0", "A", 1, clockOf({{"A", 1}})),
                          ConflictPolicy::LastWriterWins, "A", 0) ==
          ApplyOutcome::Duplicate);
    // Same clock/writer/lamport, different value (forked writer): the
    // value tiebreak decides deterministically on every console.
    CHECK(doc.applyRemote("cue:1:fade", vv("9.9", "A", 1, clockOf({{"A", 1}})),
                          ConflictPolicy::LastWriterWins, "A", 0) ==
          ApplyOutcome::Applied);
    CHECK(doc.get("cue:1:fade").value() == "9.9");
    doc.setLocal("cue:1:fade", vv("3.0", "A", 1, clockOf({{"A", 1}})));
    CHECK(doc.applyRemote("cue:1:fade", vv("5.0", "A", 2, clockOf({{"A", 2}})),
                          ConflictPolicy::LastWriterWins, "A", 0) ==
          ApplyOutcome::Applied);
    CHECK(doc.get("cue:1:fade").value() == "5.0");

    // Tombstone propagates and hides the key but keeps the entry.
    CHECK(doc.applyRemote("cue:1:fade", vv("", "B", 3, clockOf({{"A", 2}, {"B", 1}}), true),
                          ConflictPolicy::LastWriterWins, "A", 0) ==
          ApplyOutcome::Applied);
    CHECK(!doc.get("cue:1:fade").has_value());
    CHECK(doc.size() == 1 && doc.visibleSize() == 0);

    // Manual queue + operator resolution dominates both sides.
    ReplicatedDocument m;
    m.setLocal("k", vv("mine", "A", 2, clockOf({{"A", 2}})));
    CHECK(m.applyRemote("k", vv("theirs", "B", 2, clockOf({{"B", 2}})),
                        ConflictPolicy::Manual, "", 100) ==
          ApplyOutcome::QueuedManual);
    CHECK(m.get("k").value() == "mine");
    CHECK(m.manualQueue().size() == 1 && m.conflictLog().size() == 1);
    auto chosen = m.resolveManual("k", true);
    CHECK(chosen && chosen->value == "theirs");
    CHECK(m.manualQueue().empty());
    CHECK(chosen->clock.get("A") == 2 && chosen->clock.get("B") == 2);
    CHECK(!m.resolveManual("k", true).has_value());

    // Snapshot round-trip with hostile bytes; hash equality.
    ReplicatedDocument src;
    src.setLocal("key\twith\ttabs", vv("val\nue=1,2:3%", "A", 3, clockOf({{"A", 3}})));
    src.setLocal("gone", vv("", "B", 1, clockOf({{"B", 1}}), true));
    ReplicatedDocument dst;
    CHECK(ReplicatedDocument::deserialize(src.serialize(), dst));
    CHECK(dst.hash() == src.hash());
    CHECK(dst.get("key\twith\ttabs").value() == "val\nue=1,2:3%");
    // Corrupt snapshots rejected.
    CHECK(!ReplicatedDocument::deserialize("nonsense", dst));
    CHECK(!ReplicatedDocument::deserialize("LNSDOC1 2\nonly-one-line", dst));
    CHECK(!ReplicatedDocument::deserialize("LNSDOC1 1\nbad\tline", dst));
    std::string dup = src.serialize();
    CHECK(!ReplicatedDocument::deserialize(dup + dup.substr(dup.find('\n') + 1), dst));

    // Merge order independence (anti-entropy convergence).
    ReplicatedDocument d1, d2, d3;
    d1.setLocal("a", vv("1", "A", 1, clockOf({{"A", 1}})));
    d1.setLocal("shared", vv("A-val", "A", 5, clockOf({{"A", 5}})));
    d2.setLocal("b", vv("2", "B", 1, clockOf({{"B", 1}})));
    d2.setLocal("shared", vv("B-val", "B", 3, clockOf({{"B", 3}})));
    d3 = d1;
    d1.mergeFrom(d2, ConflictPolicy::LastWriterWins, "", 0);
    d2.mergeFrom(d3, ConflictPolicy::LastWriterWins, "", 0);
    CHECK(d1.hash() == d2.hash());
    CHECK(d1.get("shared").value() == "A-val");
    CHECK(d1.conflictLog().size() == 1);
    // Re-merging is idempotent: no new conflicts.
    auto rep = d1.mergeFrom(d2, ConflictPolicy::LastWriterWins, "", 0);
    CHECK(rep.conflicts == 0 && rep.applied == 0);
}

static void testProtocol() {
    Message m;
    m.type = MessageType::Delta;
    m.sessionId = "show-1";
    m.senderId = "console-A";
    m.targetId = "console-B";
    m.epoch = 3;
    m.seq = 42;
    m.timestampMs = -5;
    m.fields["note"] = "hello = world\nline2";
    m.payload = std::string("bin\x00ary", 7);
    const std::string frame = encodeMessage(m);
    Message back;
    CHECK(decodeMessage(frame, back));
    CHECK(back.type == MessageType::Delta && back.sessionId == "show-1" &&
          back.senderId == "console-A" && back.targetId == "console-B" &&
          back.epoch == 3 && back.seq == 42 && back.timestampMs == -5 &&
          back.field("note") == "hello = world\nline2" && back.payload == m.payload);
    // Bit flip -> CRC rejects.
    std::string corrupt = frame;
    corrupt[10] = corrupt[10] == 'x' ? 'y' : 'x';
    CHECK(!decodeMessage(corrupt, back));
    // Truncation, garbage, oversized.
    CHECK(!decodeMessage(frame.substr(0, frame.size() / 2), back));
    CHECK(!decodeMessage("", back));
    CHECK(!decodeMessage(std::string(kMaxFrameBytes + 1, 'x'), back));
    // Version skew: craft LNS2 frame with valid CRC.
    std::string body = frame.substr(0, frame.rfind("\ncrc=") + 1);
    body.replace(0, 4, "LNS2");
    CHECK(!decodeMessage(body + "crc=" + hex32(crc32(body)) + "\n", back));
    // Unknown type with valid CRC.
    body = frame.substr(0, frame.rfind("\ncrc=") + 1);
    const std::size_t tp = body.find("type=");
    body.replace(tp, body.find('\n', tp) - tp, "type=teleport");
    auto badType = decodeMessage(body + "crc=" + hex32(crc32(body)) + "\n", back);
    CHECK(!badType && badType.error.find("unknown message type") != std::string::npos);

    // Delta helpers round-trip, including tombstone + clock.
    auto delta = makeDelta("s", "A", 2, 7, 100, "fader:3",
                           vv("0.5", "A", 4, clockOf({{"A", 4}, {"B", 1}})));
    std::string key;
    VersionedValue v;
    CHECK(parseDelta(delta, key, v));
    CHECK(key == "fader:3" && v.value == "0.5" && v.lamport == 4 &&
          v.clock.get("B") == 1 && !v.tombstone);
    Message notDelta;
    notDelta.type = MessageType::Heartbeat;
    CHECK(!parseDelta(notDelta, key, v));
}

static Message heartbeat(const std::string& from, const std::string& target = "") {
    Message m;
    m.type = MessageType::Heartbeat;
    m.sessionId = "s";
    m.senderId = from;
    m.targetId = target;
    return m;
}

static void testBus() {
    BusConfig cfg;
    cfg.latencyMs = 100;
    VirtualBus bus(cfg);
    bus.registerEndpoint("A");
    bus.registerEndpoint("B");
    bus.registerEndpoint("C");
    CHECK(bus.send(heartbeat("A"), 0) == 2);       // broadcast fan-out
    CHECK(bus.poll(50).empty());                   // latency not reached
    auto due = bus.poll(100);
    CHECK(due.size() == 2 && due[0].to == "B" && due[1].to == "C");
    CHECK(bus.send(heartbeat("A", "B"), 100) == 1); // targeted
    CHECK(bus.poll(200).size() == 1);

    // Partition: cross-group dropped and counted; heal restores.
    bus.setPartition({{"A"}, {"B", "C"}});
    CHECK(bus.reachable("B", "C") && !bus.reachable("A", "B"));
    CHECK(bus.send(heartbeat("A"), 200) == 0);
    CHECK(bus.stats().droppedPartition == 2);
    CHECK(bus.send(heartbeat("B"), 200) == 1); // only C
    bus.poll(1000);
    bus.heal();
    CHECK(bus.send(heartbeat("A"), 300) == 2);
    bus.poll(1000);
    // Unlisted endpoint is a singleton under partition.
    bus.setPartition({{"A", "B"}});
    CHECK(!bus.reachable("A", "C"));
    CHECK(bus.components({"A", "B", "C"}).size() == 2);
    bus.heal();

    // Deterministic loss: same seed -> same drop pattern.
    BusConfig lossy;
    lossy.latencyMs = 0;
    lossy.dropPermille = 500;
    lossy.seed = 99;
    VirtualBus b1(lossy), b2(lossy);
    for (auto* b : {&b1, &b2}) {
        b->registerEndpoint("A");
        b->registerEndpoint("B");
        for (int i = 0; i < 200; ++i) b->send(heartbeat("A", "B"), i);
    }
    CHECK(b1.stats().droppedRandom == b2.stats().droppedRandom);
    CHECK(b1.stats().droppedRandom > 50 && b1.stats().droppedRandom < 150);
    // Duplication + queue cap.
    BusConfig dup;
    dup.latencyMs = 0;
    dup.duplicatePermille = 1000;
    dup.maxQueue = 3;
    VirtualBus b3(dup);
    b3.registerEndpoint("A");
    b3.registerEndpoint("B");
    b3.send(heartbeat("A", "B"), 0);
    b3.send(heartbeat("A", "B"), 0);
    b3.send(heartbeat("A", "B"), 0); // queue now full: this one drops
    CHECK(b3.stats().duplicated >= 1);
    CHECK(b3.pending() <= 3);
    CHECK(b3.stats().droppedQueueFull >= 1);
}

static CandidateInfo cand(const std::string& id, int prio, bool alive = true,
                          bool observer = false, std::int64_t lastSeen = 1000,
                          std::uint64_t applied = 10, std::uint64_t lag = 0) {
    CandidateInfo c;
    c.id = id;
    c.priority = prio;
    c.alive = alive;
    c.observer = observer;
    c.lastSeenMs = lastSeen;
    c.appliedSeq = applied;
    c.lag = lag;
    return c;
}

static void testElection() {
    FailoverConfig cfg; // quorum off by default
    // Priority beats freshness; freshness beats id; id breaks final tie.
    auto r = evaluateElection({cand("B", 100, true, false, 1000, 50),
                               cand("A", 200, true, false, 1000, 10)},
                              2, 1, 1000, cfg);
    CHECK(r.elected && r.winnerId == "A" && r.newEpoch == 2);
    r = evaluateElection({cand("B", 100, true, false, 1000, 50),
                          cand("A", 100, true, false, 1000, 10)},
                         2, 1, 1000, cfg);
    CHECK(r.elected && r.winnerId == "B");
    r = evaluateElection({cand("B", 100), cand("A", 100)}, 2, 1, 1000, cfg);
    CHECK(r.elected && r.winnerId == "A");
    // Gates: dead, observer, stale heartbeat, lag.
    r = evaluateElection({cand("A", 100, false), cand("B", 100, true, true),
                          cand("C", 100, true, false, 0), // stale at now=5000
                          cand("D", 100, true, false, 5000, 10, 999)},
                         4, 1, 5000, cfg);
    CHECK(!r.elected && r.rejected.size() == 4);
    // Force bypasses lag but never dead/observer.
    r = evaluateElection({cand("D", 100, true, false, 5000, 10, 999),
                          cand("E", 100, false)},
                         2, 1, 5000, cfg, true);
    CHECK(r.elected && r.winnerId == "D");
    // Quorum: 1 of 3 cannot elect; 2 of 3 can (observer witness counts).
    FailoverConfig q = cfg;
    q.requireQuorum = true;
    r = evaluateElection({cand("A", 100)}, 3, 1, 1000, q);
    CHECK(!r.elected && !r.quorumMet);
    r = evaluateElection({cand("A", 100), cand("W", 100, true, true)}, 3, 1,
                         1000, q);
    CHECK(r.elected && r.winnerId == "A" && r.quorumMet);
    r = evaluateElection({cand("A", 100)}, 3, 1, 1000, q, true);
    CHECK(r.elected); // operator force overrides quorum

    // Manager: silent leader -> one election; fresh leader -> none.
    FailoverManager mgr(cfg);
    mgr.observeLeader("A", 1, 0);
    CHECK(!mgr.tick({cand("A", 100, true, false, 500), cand("B", 90, true, false, 500)},
                    2, 500)
               .has_value());
    auto ev = mgr.tick({cand("B", 90, true, false, 2000)}, 2, 2000);
    CHECK(ev && ev->elected && ev->winnerId == "B" && ev->newEpoch == 2);
    CHECK(mgr.leaderId() == "B" && mgr.failoverCount() == 1);
    // Failback policy.
    FailoverConfig fb = cfg;
    fb.autoFailback = true;
    fb.failbackStableMs = 1000;
    FailoverManager mgr2(fb);
    mgr2.observeLeader("B", 2, 0);
    CHECK(!mgr2.shouldFailback("A", {cand("A", 100, true, false, 500)}, 0, 500));
    CHECK(mgr2.shouldFailback("A", {cand("A", 100, true, false, 2000)}, 0, 2000));
    CHECK(!mgr2.shouldFailback(
        "A", {cand("A", 100, true, false, 2000, 10, 3)}, 0, 2000)); // lagging
}

// Standard 2-console rig: A primary, B backup, joined and converged.
static ClusterSimulation makePair(SimConfig cfg = {}) {
    ClusterSimulation sim(cfg);
    sim.addNode("A", 200);
    sim.addNode("B", 100);
    sim.startPrimary("A");
    sim.joinNode("B");
    sim.advance(500);
    return sim;
}

static void testSessionSync() {
    auto sim = makePair();
    CHECK(sim.node("B")->state() == NodeState::Active);
    CHECK(sim.node("B")->role() == NodeRole::Backup);
    CHECK(sim.leaderId() == "A" && sim.epoch() == 1);
    // Primary writes propagate; backup edits propagate back (multi-console).
    CHECK(sim.write("A", "cue:1:name", "Opening"));
    CHECK(sim.write("A", "fader:1:level", "0.80"));
    sim.advance(300);
    CHECK(sim.node("B")->document().get("cue:1:name").value() == "Opening");
    CHECK(sim.write("B", "cue:2:name", "Finale"));
    sim.advance(300);
    CHECK(sim.node("A")->document().get("cue:2:name").value() == "Finale");
    CHECK(sim.converged());
    // Delete propagates as tombstone.
    CHECK(sim.erase("A", "fader:1:level"));
    sim.advance(300);
    CHECK(!sim.node("B")->document().get("fader:1:level").has_value());
    CHECK(sim.converged());
    // Late joiner receives full snapshot.
    sim.addNode("C", 50);
    sim.joinNode("C");
    sim.advance(500);
    CHECK(sim.node("C")->document().get("cue:2:name").value() == "Finale");
    CHECK(sim.converged());
    // Observer is read-only but receives state.
    sim.addNode("W", 10, true);
    sim.joinNode("W");
    sim.advance(500);
    CHECK(!sim.write("W", "cue:3:name", "Nope"));
    CHECK(sim.node("W")->document().get("cue:1:name").value() == "Opening");
    // Invalid operations rejected with reasons.
    CHECK(!sim.write("ZZ", "k", "v"));
    CHECK(!sim.write("A", "", "v"));
    CHECK(!sim.addNode("A"));
    CHECK(!sim.addNode("bad id!"));
}

static void testFailoverPair() {
    auto sim = makePair();
    sim.write("A", "cue:1:name", "Opening");
    sim.advance(300);
    const std::int64_t killAt = sim.nowMs();
    sim.killNode("A");
    // No instant promotion: heartbeat timeout must elapse first.
    sim.advance(500);
    CHECK(sim.leaderId().empty());
    sim.advance(2000);
    CHECK(sim.leaderId() == "B");
    CHECK(sim.epoch() == 2);
    CHECK(sim.failoverCount() == 1);
    CHECK(sim.nowMs() - killAt >= 1000);
    // Show continues on the backup; no data loss.
    CHECK(sim.node("B")->document().get("cue:1:name").value() == "Opening");
    CHECK(sim.write("B", "cue:2:name", "Encore"));
    sim.advance(300);
    // Old primary revives: fenced by epoch, demoted, resynced.
    sim.reviveNode("A");
    sim.advance(1000);
    CHECK(sim.node("A")->role() == NodeRole::Backup);
    CHECK(sim.node("A")->epoch() == 2);
    CHECK(sim.node("A")->leaderId() == "B");
    CHECK(sim.node("A")->document().get("cue:2:name").value() == "Encore");
    CHECK(sim.converged());
    // And it can edit again as backup.
    CHECK(sim.write("A", "cue:3:name", "Bows"));
    sim.advance(300);
    CHECK(sim.converged());
    std::cout << sim.report();
}

static void testGracefulLeaveAndManualPromote() {
    auto sim = makePair();
    sim.write("A", "k", "v");
    sim.advance(300);
    sim.gracefulLeave("A");
    sim.advance(300); // Goodbye => no timeout wait
    CHECK(sim.leaderId() == "B" && sim.epoch() == 2);

    // Manual promote of a lagging backup: gated, then forced.
    SimConfig cfg;
    cfg.failover.maxPromotableLag = 0;
    ClusterSimulation sim2(cfg);
    sim2.addNode("A", 200);
    sim2.addNode("B", 100);
    sim2.addNode("C", 90);
    sim2.startPrimary("A");
    sim2.joinNode("B");
    sim2.joinNode("C");
    sim2.advance(500);
    sim2.partition({{"A", "C"}, {"B"}}); // B misses the next writes
    sim2.write("A", "cue:1", "x");
    sim2.write("A", "cue:2", "y");
    sim2.advance(300);
    sim2.healPartition();
    sim2.advance(100); // heal anti-entropy in flight; B still lagging behind?
    // (If B already caught up, lag gate passes; either way promotion works.)
    auto r = sim2.forcePromote("B", false);
    if (!r.elected) {
        CHECK(r.reason.find("lag") != std::string::npos);
        r = sim2.forcePromote("B", true);
    }
    CHECK(r.elected && sim2.leaderId() == "B");
    sim2.advance(1000);
    CHECK(sim2.converged());
    CHECK(!sim2.forcePromote("ZZ").elected);
}

static void testPartitionQuorum() {
    SimConfig cfg;
    cfg.failover.requireQuorum = true;
    ClusterSimulation sim(cfg);
    sim.addNode("A", 200);
    sim.addNode("B", 100);
    sim.addNode("C", 90);
    sim.startPrimary("A");
    sim.joinNode("B");
    sim.joinNode("C");
    sim.advance(500);
    sim.write("A", "cue:1", "Opening");
    sim.advance(300);
    // Primary isolated in minority: steps down, read-only. Majority elects.
    sim.partition({{"A"}, {"B", "C"}});
    sim.advance(3000);
    CHECK(sim.node("A")->state() == NodeState::Isolated);
    CHECK(!sim.write("A", "cue:2", "minority edit"));
    CHECK(sim.leaderId() == "B");
    CHECK(sim.epoch() == 2);
    CHECK(sim.write("B", "cue:2", "majority edit"));
    sim.advance(300);
    CHECK(sim.node("C")->document().get("cue:2").value() == "majority edit");
    // Heal: A rejoins as backup, catches up, single leader remains.
    sim.healPartition();
    sim.advance(1500);
    CHECK(sim.node("A")->state() == NodeState::Active);
    CHECK(sim.node("A")->role() == NodeRole::Backup);
    CHECK(sim.leaderId() == "B");
    CHECK(sim.node("A")->document().get("cue:2").value() == "majority edit");
    CHECK(sim.converged());
}

static void testSplitBrainHeal() {
    // Quorum OFF (show-must-go-on): both sides keep editing, heal resolves.
    ClusterSimulation sim;
    sim.addNode("A", 200);
    sim.addNode("B", 100);
    sim.addNode("C", 90);
    sim.startPrimary("A");
    sim.joinNode("B");
    sim.joinNode("C");
    sim.advance(500);
    sim.write("A", "cue:1:name", "Opening");
    sim.advance(300);
    sim.partition({{"A"}, {"B", "C"}});
    sim.advance(3000); // B/C elect B at epoch 2; A stays primary epoch 1
    CHECK(sim.node("A")->isPrimary());
    CHECK(sim.node("B")->isPrimary());
    // Divergent edits to the same key + disjoint edits.
    sim.write("A", "cue:1:name", "Opening (A edit)");
    sim.write("A", "only-a", "1");
    sim.advance(200);
    sim.write("B", "cue:1:name", "Opening (B edit)");
    sim.write("B", "only-b", "2");
    sim.write("B", "cue:1:name", "Opening (B edit 2)"); // higher lamport wins
    sim.advance(300);
    CHECK(!sim.converged());
    sim.healPartition();
    sim.advance(2000);
    // Epoch fencing: B (epoch 2) leads, A demoted, everyone converged,
    // disjoint writes preserved, conflict resolved deterministically.
    CHECK(sim.leaderId() == "B");
    CHECK(sim.node("A")->role() == NodeRole::Backup);
    CHECK(sim.converged());
    for (const char* id : {"A", "B", "C"}) {
        const auto& doc = sim.node(id)->document();
        CHECK(doc.get("only-a").value() == "1");
        CHECK(doc.get("only-b").value() == "2");
        CHECK(doc.get("cue:1:name").value() == "Opening (B edit 2)");
    }
    CHECK(sim.node("A")->stats().conflicts >= 1);
    bool fenced = false;
    for (const auto& e : sim.events())
        if (e.kind == "fence") fenced = true;
    CHECK(fenced);
}

static void testLossyBusAndDuplicates() {
    SimConfig cfg;
    cfg.bus.dropPermille = 300;
    cfg.bus.duplicatePermille = 500;
    cfg.bus.latencyMs = 20;
    cfg.bus.seed = 1234;
    auto sim = makePair(cfg);
    for (int i = 0; i < 30; ++i)
        sim.write("A", "cue:" + std::to_string(i), "v" + std::to_string(i));
    sim.advance(1000);
    // Loss may drop deltas; anti-entropy snapshots repair divergence.
    sim.antiEntropy();
    sim.advance(1000);
    sim.antiEntropy();
    sim.advance(1000);
    CHECK(sim.converged());
    CHECK(sim.node("B")->document().visibleSize() == 30);
    CHECK(sim.busStats().droppedRandom > 0);
    // Duplicated deltas were deduped, not double-applied.
    CHECK(sim.node("B")->stats().deltasApplied <= 30);
}

static void testManualConflictCluster() {
    SimConfig cfg;
    cfg.policy = ConflictPolicy::Manual;
    ClusterSimulation sim(cfg);
    sim.addNode("A", 200);
    sim.addNode("B", 100);
    sim.startPrimary("A");
    sim.joinNode("B");
    sim.advance(500);
    sim.partition({{"A"}, {"B"}});
    sim.advance(200);
    sim.write("A", "cue:1:fade", "3.0");
    sim.write("B", "cue:1:fade", "5.0"); // B edits as backup while partitioned
    sim.advance(200);
    sim.healPartition();
    sim.advance(1500);
    // Manual policy: conflict queued somewhere, values not silently merged.
    const std::size_t queued = sim.node("A")->document().manualQueue().size() +
                               sim.node("B")->document().manualQueue().size();
    CHECK(queued >= 1);
    // Operator resolves on A in favour of the remote (B) value, rebroadcasts.
    Message out;
    auto r = sim.node("A")->resolveManualConflict("cue:1:fade", true, sim.nowMs(),
                                                  out);
    if (!r) { // queue may live on B instead; resolve there for local value
        r = sim.node("B")->resolveManualConflict("cue:1:fade", false, sim.nowMs(),
                                                 out);
    }
    CHECK(r);
    // Route the resolution through a fresh anti-entropy round.
    sim.antiEntropy();
    sim.advance(1000);
    sim.antiEntropy();
    sim.advance(1000);
    CHECK(sim.node("A")->document().get("cue:1:fade").value() == "5.0");
    CHECK(sim.node("B")->document().get("cue:1:fade").value() == "5.0");
}

static void testStaleEpochFencing() {
    ConsoleNode node(NodeConfig{"B", "s", 100, false, 250,
                                ConflictPolicy::LastWriterWins});
    node.startAsPrimary(0);
    Message promote = node.promote(5, 0); // now epoch 5
    (void)promote;
    Message stale;
    stale.type = MessageType::LeaderAnnounce;
    stale.sessionId = "s";
    stale.senderId = "A";
    stale.epoch = 2;
    stale.fields["leader"] = "A";
    auto replies = node.receive(stale, 100);
    CHECK(node.stats().fenced == 1);
    CHECK(node.isPrimary() && node.epoch() == 5);
    CHECK(replies.size() == 1 && replies[0].type == MessageType::Nack);
    // Wrong session ignored; offline node ignores everything.
    Message alien = stale;
    alien.sessionId = "other-show";
    alien.epoch = 99;
    CHECK(node.receive(alien, 100).empty());
    CHECK(node.epoch() == 5);
    node.setOffline();
    CHECK(node.receive(stale, 100).empty());
    // Observer write + joining write rejected at node level.
    ConsoleNode obs(NodeConfig{"W", "s", 10, true, 250,
                               ConflictPolicy::LastWriterWins});
    Message out;
    CHECK(!obs.localWrite("k", "v", 0, out));
}

static void testPerfSmoke() {
    // 10k keys merge + hash: must stay comfortably interactive.
    ReplicatedDocument a, b;
    for (int i = 0; i < 10000; ++i) {
        const std::string key = "cue:" + std::to_string(i);
        a.setLocal(key, vv("v", "A", static_cast<std::uint64_t>(i),
                           clockOf({{"A", i}})));
        b.setLocal(key, vv("w", "B", static_cast<std::uint64_t>(i),
                           clockOf({{"B", i}})));
    }
    const auto t0 = std::chrono::steady_clock::now();
    auto rep = a.mergeFrom(b, ConflictPolicy::LastWriterWins, "", 0);
    const auto hash = a.hash();
    const auto t1 = std::chrono::steady_clock::now();
    const auto ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();
    std::cout << "perf: merge 10k conflicting keys + hash in " << ms
              << " ms (hash " << hex64(hash) << ")\n";
    CHECK(rep.conflicts == 10000);
    CHECK(ms < 5000);
}

int main() {
    testCommon();
    testVectorClock();
    testConflictPolicies();
    testDocument();
    testProtocol();
    testBus();
    testElection();
    testSessionSync();
    testFailoverPair();
    testGracefulLeaveAndManualPromote();
    testPartitionQuorum();
    testSplitBrainHeal();
    testLossyBusAndDuplicates();
    testManualConflictCluster();
    testStaleEpochFencing();
    testPerfSmoke();
    std::cout << "netsync tests: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}

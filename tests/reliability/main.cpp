// LUMEN reliability tests: tiny self-contained harness (style of tests/persist).
// Build: g++ -std=c++20 -Iinclude src/reliability/*.cpp tests/reliability/main.cpp
//        -o /tmp/reliability_tests && /tmp/reliability_tests
#include "lumen/reliability/reliability.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>

using namespace lumen::reliability;
namespace fs = std::filesystem;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond)                                                            \
    do {                                                                       \
        ++g_checks;                                                            \
        if (!(cond)) {                                                         \
            ++g_failures;                                                      \
            std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond \
                      << "\n";                                                 \
        }                                                                      \
    } while (0)

static fs::path g_tmp;
static void writeRaw(const fs::path& p, const std::string& c) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << c;
}
static std::string readRaw(const fs::path& p) {
    std::string s;
    readFile(p.string(), s);
    return s;
}
static bool contains(const std::string& hay, const std::string& needle) {
    return hay.find(needle) != std::string::npos;
}

static void testCommon() {
    CHECK(crc32("123456789") == 0xCBF43926u); // standard check value
    CHECK(base64Encode("hello?") == "aGVsbG8/");
    std::string out;
    CHECK(base64Decode("aGVsbG8/", out) && out == "hello?");
    CHECK(!base64Decode("!!bad!!", out));
    CHECK(base64Decode("", out) && out.empty());
    const std::string binary("\x00\xff\x01\xfe", 4);
    CHECK(base64Decode(base64Encode(binary), out) && out == binary);
    CHECK(isSecretKey("api_token") && isSecretKey("Password"));
    CHECK(!isSecretKey("universe_count"));
    auto red = redactConfig({{"password", "hunter2"}, {"theme", "photon"}});
    CHECK(red["password"] == "<redacted>" && red["theme"] == "photon");
    const auto p = (g_tmp / "atomic/nested.txt").string();
    CHECK(atomicWriteFile(p, "v1"));
    CHECK(atomicWriteFile(p, "v2-longer"));
    CHECK(readRaw(p) == "v2-longer");
}

static void testJournal() {
    const auto path = (g_tmp / "show.journal").string();
    AutosaveJournal j;
    CHECK(j.open(path));
    CHECK(j.append("cue.add", "{\"id\":1}", 1000));
    CHECK(j.append("patch.set", "binary\x00payload", 1100));
    CHECK(j.checkpoint("{\"snapshot\":true}", 1200));
    CHECK(j.append("cue.go", "{}", 1300));
    auto r = j.replay();
    CHECK(r.ok && r.hasSnapshot && r.snapshot == "{\"snapshot\":true}");
    CHECK(r.entries.size() == 1 && r.entries[0].type == "cue.go");
    CHECK(r.lastSeq == 4 && r.corruptTailBytes == 0);
    CHECK(!j.checkpointDue(1400, 60000, 100));

    // Simulate crash mid-append: torn last record.
    appendFile(path, "LJR1 5 1400 Y3VlLmdv partial-no-newline");
    AutosaveJournal j2;
    CHECK(j2.open(path));
    CHECK(j2.hasCorruptTail());
    r = j2.replay();
    CHECK(r.ok && r.entries.size() == 1 && r.corruptTailBytes > 0);
    CHECK(!j2.append("x", "y", 1500)); // refuses to append past corruption
    CHECK(j2.truncateCorruptTail());
    CHECK(j2.append("cue.go", "{}", 1500));
    CHECK(j2.replay().entries.size() == 2);

    // Bit-flip in the middle: replay stops there, keeps earlier records.
    const auto path2 = (g_tmp / "flip.journal").string();
    AutosaveJournal j3;
    CHECK(j3.open(path2));
    j3.append("a", "1", 1); j3.append("b", "2", 2); j3.append("c", "3", 3);
    std::string text = readRaw(path2);
    text[text.find('\n') + 8] ^= 0x01; // corrupt second record
    writeRaw(path2, text);
    AutosaveJournal j4;
    CHECK(j4.open(path2));
    r = j4.replay();
    CHECK(r.entries.size() == 1 && r.entries[0].type == "a");
    CHECK(j4.compact());
    CHECK(j4.replay().entries.size() == 1);
    CHECK(j4.append("d", "4", 4)); // seq continues after compact

    // Empty/missing journal replays as empty, not error.
    AutosaveJournal j5;
    CHECK(j5.open((g_tmp / "fresh.journal").string()));
    CHECK(j5.replay().ok && j5.replay().entries.empty());
}

static void testCrashRecovery() {
    const auto dir = g_tmp / "state";
    SessionGuard guard;
    PreviousSession prev;
    CHECK(guard.begin(dir.string(), "s1", "/shows/a.lumen", 1000, prev));
    CHECK(!prev.crashed);
    CHECK(guard.heartbeat(2000));
    // "Crash": guard destroyed without markCleanShutdown.
    SessionGuard guard2;
    CHECK(guard2.begin(dir.string(), "s2", "/shows/a.lumen", 3000, prev));
    CHECK(prev.crashed && prev.sessionId == "s1");
    CHECK(prev.startedMs == 1000 && prev.lastHeartbeatMs == 2000);
    CHECK(prev.showPath == "/shows/a.lumen");
    CHECK(guard2.markCleanShutdown());
    SessionGuard guard3;
    CHECK(guard3.begin(dir.string(), "s3", "", 4000, prev));
    CHECK(!prev.crashed);
    guard3.markCleanShutdown();

    // Recovery candidates: truncated show, valid autosave, journal.
    const auto show = (g_tmp / "gig.lumen").string();
    writeRaw(show, "{\"name\":\"Gig\",\"fixtures\":["); // truncated
    writeRaw(show + ".autosave",
             "{\"name\":\"Gig\",\"version\":1,\"fixtures\":[],\"cues\":[]}");
    AutosaveJournal j;
    CHECK(j.open(show + ".journal"));
    j.checkpoint("{\"name\":\"Gig\"}", 5000);
    auto candidates = RecoveryManager::scan(show);
    CHECK(candidates.size() == 3);
    CHECK(candidates[0].valid); // valid ones first
    bool sawInvalidShow = false;
    for (const auto& c : candidates)
        if (c.kind == CandidateKind::Show) sawInvalidShow = !c.valid;
    CHECK(sawInvalidShow);

    // Restore autosave over the truncated show; original kept aside.
    RecoveryCandidate autosave;
    for (const auto& c : candidates)
        if (c.kind == CandidateKind::Autosave) autosave = c;
    CHECK(RecoveryManager::restore(autosave, show));
    CHECK(contains(readRaw(show), "\"cues\""));
    CHECK(contains(readRaw(show + ".pre-recovery"), "\"fixtures\":["));

    // Invalid candidate is refused; quarantine moves, never deletes.
    writeRaw(show + ".bak", "garbage");
    RecoveryCandidate bad{show + ".bak", CandidateKind::Backup, 0, 0, false, ""};
    CHECK(!RecoveryManager::restore(bad, show));
    std::string quarantined;
    CHECK(RecoveryManager::quarantine(show + ".bak", 9999, quarantined));
    CHECK(!fileExists(show + ".bak") && readRaw(quarantined) == "garbage");
}

static void testWatchdog() {
    Watchdog wd;
    wd.registerSubsystem("render", 100);   // late >200ms, dead >500ms
    wd.registerSubsystem("audio", 100);
    CHECK(!wd.heartbeat("typo", 0));       // unknown subsystem rejected
    CHECK(wd.heartbeat("render", 0));
    CHECK(wd.heartbeat("audio", 0));
    CHECK(wd.tick(150).empty());
    CHECK(wd.allHealthy(150));
    wd.heartbeat("audio", 240);
    auto events = wd.tick(250);            // render late, audio ok
    CHECK(events.size() == 1 && events[0].kind == WatchdogEventKind::BecameLate);
    CHECK(wd.tick(260).empty());           // no repeat events
    wd.heartbeat("audio", 590);
    events = wd.tick(600);                 // render dead
    CHECK(events.size() == 1 && events[0].kind == WatchdogEventKind::BecameDead);
    CHECK(events[0].silenceMs == 600);
    wd.heartbeat("render", 650);
    events = wd.tick(650);
    CHECK(events.size() == 1 && events[0].kind == WatchdogEventKind::Recovered);

    // Restart budget + circuit breaker + backoff.
    wd.setRestartPolicy(2, 10000, 30000, 500);
    CHECK(wd.mayRestart("render", 1000));
    CHECK(wd.recordRestart("render", 1000));
    CHECK(wd.backoffMs("render") == 1000);
    CHECK(wd.recordRestart("render", 2000));
    CHECK(wd.recordRestart("render", 3000)); // 3rd in window: circuit opens
    CHECK(!wd.mayRestart("render", 4000));
    CHECK(!wd.recordRestart("render", 4000));
    CHECK(wd.status("render", 4000)->health == Health::CircuitOpen);
    CHECK(wd.mayRestart("render", 33001));   // cooldown elapsed
    wd.reset("render");
    CHECK(wd.status("render", 34000)->restartsInWindow == 0);
}

static void testFaultInjection() {
    FaultInjector inj;
    inj.arm("save.write", FaultKind::Fail, 2);
    CHECK(!inj.checkpoint("save.write")); // disabled by default: inert
    {
        ScopedFaults scope(inj);
        CHECK(inj.checkpoint("save.write").has_value());
        CHECK(inj.checkpoint("save.write").has_value());
        CHECK(!inj.checkpoint("save.write")); // arm exhausted
        CHECK(inj.fired("save.write") == 2);

        inj.arm("net.send", FaultKind::Throw, 1);
        bool threw = false;
        try { inj.checkpoint("net.send"); }
        catch (const FaultError& e) { threw = e.point == "net.send"; }
        CHECK(threw);

        std::string buf = "0123456789abcdef";
        inj.arm("disk.read", FaultKind::Corrupt, 1);
        CHECK(inj.applyToBuffer("disk.read", buf) && buf != "0123456789abcdef");
        inj.arm("disk.read", FaultKind::Truncate, 1);
        CHECK(inj.applyToBuffer("disk.read", buf) && buf.size() == 8);
        inj.arm("disk.read", FaultKind::Drop, 1);
        CHECK(inj.applyToBuffer("disk.read", buf) && buf.empty());

        // Rate mode is deterministic from seed.
        FaultInjector a, b;
        a.enable(true); b.enable(true);
        a.armRate("p", FaultKind::Fail, 500, 42);
        b.armRate("p", FaultKind::Fail, 500, 42);
        int fa = 0, fb = 0;
        for (int i = 0; i < 200; ++i) {
            fa += a.checkpoint("p").has_value() ? 1 : 0;
            fb += b.checkpoint("p").has_value() ? 1 : 0;
        }
        CHECK(fa == fb && fa > 50 && fa < 150);
    }
    CHECK(!inj.enabled()); // scope restored

    // Integration: journal write path under injected failure stays consistent.
    const auto path = (g_tmp / "faulty.journal").string();
    AutosaveJournal j;
    CHECK(j.open(path));
    FaultInjector& g = globalFaults();
    g.reset();
    {
        ScopedFaults scope(g);
        g.arm("journal.append", FaultKind::Fail, 1);
        auto appendGuarded = [&]() -> bool {
            if (g.checkpoint("journal.append")) return false; // simulated IO error
            return j.append("cue.add", "{}", 100).ok;
        };
        CHECK(!appendGuarded());
        CHECK(appendGuarded()); // retry succeeds, no seq burned by failure
        CHECK(j.replay().entries.size() == 1);
        CHECK(j.replay().entries[0].seq == 1);
    }
    g.reset();
}

static void testShowRepair() {
    // Healthy show: no issues, round-trips.
    const std::string healthy =
        "{\"name\":\"Gig\",\"version\":1,\"fixtures\":[{\"id\":1,"
        "\"universe\":1,\"address\":1,\"values\":[0,255]}],"
        "\"cues\":[{\"id\":1,\"fade\":2.5}]}";
    auto r = repairShow(healthy);
    CHECK(r.ok && r.issues.empty());
    CHECK(contains(r.repairedText, "\"Gig\""));

    // Truncated mid-save (crash): recover what's complete.
    r = repairShow("{\"name\":\"Gig\",\"fixtures\":[{\"id\":1,\"universe\":1},{\"id\":2,\"univ");
    CHECK(r.ok);
    CHECK(r.count(Severity::Error) >= 1);
    CHECK(contains(r.repairedText, "\"cues\"")); // default filled

    // Kitchen sink: BOM, single quotes, trailing comma/garbage, NaN,
    // duplicate ids, out-of-range DMX/universe/address, negative fade.
    std::string messy = "\xEF\xBB\xBF{'name':'Messy','fixtures':["
        "{\"id\":1,\"universe\":0,\"address\":999,\"values\":[-5,300,128]},"
        "{\"id\":1,\"universe\":2,\"address\":10},"
        "{\"universe\":1,\"address\":20},],"
        "\"cues\":[{\"id\":1,\"fade\":-3},{\"id\":2,\"fade\":NaN}],}trailing!!";
    r = repairShow(messy);
    CHECK(r.ok);
    CHECK(contains(r.repairedText, "\"Messy\""));
    CHECK(contains(r.repairedText, "\"universe\": 1"));   // clamped up
    CHECK(contains(r.repairedText, "\"address\": 512"));  // clamped down
    CHECK(contains(r.repairedText, "255"));               // channel clamped
    CHECK(!contains(r.repairedText, "300"));
    CHECK(!contains(r.repairedText, "NaN"));
    bool sawDup = false, sawTrunc = false;
    for (const auto& i : r.issues) {
        sawDup = sawDup || i.code == "dup-id";
        sawTrunc = sawTrunc || i.code == "trailing-garbage";
    }
    CHECK(sawDup && sawTrunc);
    // Repaired output is itself a healthy show (idempotent).
    auto r2 = repairShow(r.repairedText);
    CHECK(r2.ok && r2.issues.empty());

    // Analyze reports without producing output/actions.
    auto a = analyzeShow(messy);
    CHECK(a.ok && a.repairedText.empty() && !a.issues.empty());
    CHECK(a.issues[0].action.empty());

    // Unrecoverable inputs fail honestly.
    CHECK(!repairShow("").ok);
    CHECK(!repairShow("[1,2,3]").ok);
    CHECK(!repairShow("   ").ok);

    // File API refuses to overwrite the original.
    const auto in = (g_tmp / "broken.lumen").string();
    const auto out = (g_tmp / "broken.repaired.lumen").string();
    writeRaw(in, messy);
    CHECK(repairShowFile(in, out).ok);
    CHECK(readRaw(in) == messy); // untouched
    CHECK(contains(readRaw(out), "Messy"));
    CHECK(!repairShowFile(in, in).ok);
}

static void testReplay() {
    // Tiny deterministic "console": state = sum, hash = fnv of state.
    auto apply = [](long long& state, const ReplayEntry& e) {
        state += std::stoll(e.payload);
        return hex64(fnv1a64(std::to_string(state)));
    };
    EventRecorder rec;
    long long state = 0;
    for (int i = 1; i <= 5; ++i) {
        ReplayEntry e;
        e.payload = std::to_string(i * 10);
        const std::string hash = apply(state, e);
        rec.record(i * 100, "fader.set", e.payload, hash);
    }
    CHECK(state == 150);
    const std::string text = rec.serialize();
    auto parsed = EventRecorder::parse(text);
    CHECK(parsed.ok && parsed.entries.size() == 5);

    long long replayed = 0;
    auto outcome = ReplayEngine::run(parsed.entries,
        [&](const ReplayEntry& e) { return apply(replayed, e); });
    CHECK(outcome.ok && outcome.applied == 5 && replayed == 150);
    CHECK(outcome.virtualDurationMs == 500);

    // Tamper with a payload: chain breaks at that exact seq.
    std::string tampered = text;
    const auto lines = splitLines(tampered);
    std::string line3 = lines[2];
    line3[line3.find(' ', line3.find(' ') + 1) + 1] = '9'; // tamper ts
    tampered.clear();
    for (std::size_t i = 0; i < lines.size(); ++i)
        tampered += (i == 2 ? line3 : lines[i]) + "\n";
    auto bad = EventRecorder::parse(tampered);
    CHECK(!bad.ok && bad.badSeq == 3);

    // Divergence: handler behaves differently -> first diverging seq named.
    long long wrong = 0;
    outcome = ReplayEngine::run(parsed.entries, [&](const ReplayEntry& e) {
        wrong += std::stoll(e.payload) + (e.seq == 4 ? 1 : 0);
        return hex64(fnv1a64(std::to_string(wrong)));
    });
    CHECK(!outcome.ok && outcome.divergenceSeq == 4);

    // Empty replay is a valid no-op.
    outcome = ReplayEngine::run({}, [](const ReplayEntry&) { return std::string(); });
    CHECK(outcome.ok && outcome.applied == 0);
}

static void testDiagnostics() {
    const auto show = (g_tmp / "diag.lumen").string();
    writeRaw(show, "{\"name\":\"Secret Show\"}");
    DiagnosticsInput in;
    in.appVersion = "0.1.0-test";
    in.showPath = show;
    in.config = {{"theme", "photon"}, {"api_token", "super-secret-value"}};
    for (int i = 0; i < 600; ++i)
        in.logLines.push_back("line " + std::to_string(i));
    in.maxLogLines = 100;
    in.watchdogSummary = "render ok\n";
    const auto zip = (g_tmp / "bundle.zip").string();
    auto r = exportDiagnosticsBundle(zip, in, 123456);
    CHECK(r.ok && r.size > 0);
    CHECK(r.entries.size() == 8);
    const std::string bytes = readRaw(zip);
    CHECK(!contains(bytes, "super-secret-value")); // redacted
    CHECK(contains(bytes, "<redacted>"));
    CHECK(!contains(bytes, "Secret Show"));        // show content excluded
    CHECK(contains(bytes, "line 599"));            // log tail kept
    CHECK(!contains(bytes, "line 0\n"));           // old lines dropped
    auto v = verifyDiagnosticsBundle(zip);
    CHECK(v.ok && v.entries.size() == 8);

    // Corrupted bundle is detected.
    std::string corrupt = bytes;
    corrupt[corrupt.size() / 2] ^= 0xFF;
    const auto badZip = (g_tmp / "bad.zip").string();
    writeRaw(badZip, corrupt);
    CHECK(!verifyDiagnosticsBundle(badZip).ok);
    CHECK(!verifyDiagnosticsBundle((g_tmp / "missing.zip").string()).ok);
    CHECK(!platformName().empty());
}

int main() {
    g_tmp = fs::temp_directory_path() / "lumen_reliability_tests";
    std::error_code ec;
    fs::remove_all(g_tmp, ec);
    fs::create_directories(g_tmp);

    testCommon();
    testJournal();
    testCrashRecovery();
    testWatchdog();
    testFaultInjection();
    testShowRepair();
    testReplay();
    testDiagnostics();
    // F1: oversize sparse file rejected by stat cap before reading.
    const fs::path big = g_tmp / "big.bin";
    { std::ofstream f(big, std::ios::binary); }
    fs::resize_file(big, kMaxFileBytes + 1);
    std::string out = "sentinel";
    const auto r = readFile(big.string(), out);
    CHECK(!r.ok);
    CHECK(contains(r.error, "file too large"));
    CHECK(contains(r.error, "kMaxFileBytes"));
    CHECK(out == "sentinel");
    const fs::path small = g_tmp / "small.bin";
    writeRaw(small, "abc");
    CHECK(readFile(small.string(), out).ok && out == "abc");

    fs::remove_all(g_tmp, ec);
    std::cout << "reliability: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}

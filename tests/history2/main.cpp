// LUMEN history2 backup/undo depth tests.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/history2/*.cpp
//        tests/history2/main.cpp -o /tmp/history2_tests && /tmp/history2_tests
#include "lumen/history2/all.hpp"

#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

using namespace lumen::history2;
namespace fs = std::filesystem;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)

static Entity cue(const std::string& id, const std::string& name, const std::string& fade) {
    return {"cue:" + id, "cue", name, {{"fade", fade}, {"delay", "0"}}};
}
static Document baseDoc() {
    Document d;
    d.name = "Arena Show";
    d.settings["grandMaster"] = "1.0";
    d.entities["cue:1"] = cue("1", "Intro", "2.0");
    d.entities["cue:2"] = cue("2", "Verse", "3.0");
    d.entities["fixture:101"] = {"fixture:101", "fixture", "Spot 1",
                                 {{"universe", "1"}, {"address", "1"}}};
    return d;
}
static Document withFade(Document d, const std::string& id, const std::string& fade) {
    d.entities["cue:" + id].fields["fade"] = fade;
    return d;
}
static CommitInfo info(const std::string& label, std::int64_t ts,
                       Author author = Author::User) {
    CommitInfo c;
    c.label = label; c.tsMs = ts; c.author = author;
    return c;
}

static void testDiffAndPatch() {
    Document a = baseDoc();
    Document b = withFade(a, "1", "5.0");
    b.name = "Arena Show v2";
    b.settings["grandMaster"] = "0.9";
    b.settings["haze"] = "on";
    b.entities["cue:3"] = cue("3", "Chorus", "1.0");
    b.entities.erase("fixture:101");
    b.entities["cue:2"].name = "Verse B";

    const DocumentDiff d = diffDocuments(a, b);
    CHECK(!d.empty());
    CHECK(d.addedCount() == 1 && d.removedCount() == 1 && d.modifiedCount() == 2);
    CHECK(d.settingChanges.size() == 2);
    CHECK(d.summary().find("cue") != std::string::npos);
    CHECK(!d.lines().empty());
    CHECK(d.toJson().find("\"added\":1") != std::string::npos);

    Document applied = a;
    CHECK(applyPatch(applied, d));
    CHECK(applied == b);
    CHECK(applyPatch(applied, invertPatch(d)));
    CHECK(applied == a);
    // Strict apply to the wrong base is refused and changes nothing.
    Document wrong = baseDoc();
    wrong.entities["cue:1"].fields["fade"] = "9.9";
    const Document wrongCopy = wrong;
    CHECK(!applyPatch(wrong, d, true));
    CHECK(wrong == wrongCopy);
    CHECK(applyPatch(wrong, d, false)); // forced
    CHECK(wrong == b);

    CHECK(a.hash() == fnv1a64(a.canonical())); // streaming hash == canonical
    CHECK(diffDocuments(a, a).empty());
    CHECK(similarity(a, a) == 1.0);
    CHECK(similarity(a, b) < 1.0 && similarity(a, b) > 0.0);

    // Ignored fields do not create changes.
    Document ui = a;
    ui.entities["cue:1"].fields["ui.selected"] = "1";
    DiffOptions opt; opt.ignoreFields = {"ui.*"};
    CHECK(diffDocuments(a, ui, opt).empty());
    CHECK(!diffDocuments(a, ui).empty());

    // Patch + document text round-trips, escapes included.
    Document tricky = a;
    tricky.name = "Tab\tNew\nLine\\Show";
    tricky.entities["cue:9"] = {"cue:9", "cue", "A\tB", {{"note", "x\ny\\z"}}};
    Document parsed;
    std::string err;
    CHECK(parseDocument(serializeDocument(tricky), parsed, err));
    CHECK(parsed == tricky);
    std::string corrupt = serializeDocument(tricky);
    corrupt[corrupt.find("Arena") == std::string::npos ? 20 : corrupt.find("Arena")] = 'X';
    CHECK(!parseDocument(corrupt, parsed, err));
    DocumentDiff patchBack;
    CHECK(parsePatch(serializePatch(d), patchBack, err));
    CHECK(patchBack == d);
    CHECK(!parsePatch("garbage", patchBack, err));
}

static void testLinearUndoRedo() {
    HistoryTree t(baseDoc(), info("Open show", 0));
    CHECK(!t.canUndo() && !t.canRedo());
    const auto r1 = t.commit(withFade(baseDoc(), "1", "4.0"), info("Fade cue 1", 1000));
    CHECK(r1.ok && !r1.createdBranch);
    const auto r2 = t.commit(withFade(t.currentDocument(), "2", "6.0"),
                             info("Fade cue 2", 2000, Author::AI));
    CHECK(r2.ok);
    CHECK(t.canUndo() && t.undoLabel() == "Fade cue 2");
    // Empty commit rejected.
    const auto empty = t.commit(t.currentDocument(), info("No-op", 3000));
    CHECK(!empty.ok && empty.empty);
    CHECK(t.undo());
    CHECK(t.currentDocument().entities.at("cue:2").fields.at("fade") == "3.0");
    CHECK(t.canRedo() && t.redoLabel() == "Fade cue 2");
    CHECK(t.redo());
    CHECK(t.currentDocument().entities.at("cue:2").fields.at("fade") == "6.0");
    CHECK(t.undo() && t.undo() && !t.canUndo());
    CHECK(t.currentDocument() == baseDoc());
    CHECK(t.validate().empty());
    // Search / explain hooks.
    SearchQuery q; q.author = Author::AI;
    CHECK(t.search(q).size() == 1);
    q = {}; q.text = "fade cue";
    CHECK(t.search(q).size() == 2);
    CHECK(t.describe().find("main") != std::string::npos);
    CHECK(t.describeNode(r2.nodeId).find("ai") != std::string::npos);
}

static void testBranching() {
    HistoryTree t(baseDoc(), info("Open", 0));
    const auto a = t.commit(withFade(baseDoc(), "1", "4.0"), info("A", 1000));
    const auto b = t.commit(withFade(t.currentDocument(), "1", "5.0"), info("B", 2000));
    CHECK(t.undo()); // back at A; B is the future
    const auto c = t.commit(withFade(t.currentDocument(), "2", "7.0"), info("C", 3000));
    CHECK(c.ok && c.createdBranch);          // forked, B not discarded
    CHECK(t.branches().size() == 2);
    CHECK(t.documentAt(b.nodeId)->entities.at("cue:1").fields.at("fade") == "5.0");
    // Redo from A follows the most recently taken future (C).
    CHECK(t.undo() && t.currentId() == a.nodeId);
    CHECK(t.redo() && t.currentId() == c.nodeId);
    // Checkout main returns to B; redo preference at A now follows B.
    CHECK(t.checkoutBranch("main"));
    CHECK(t.currentId() == b.nodeId);
    CHECK(t.undo() && t.redo() && t.currentId() == b.nodeId);
    // Named branch + rename + duplicate protection.
    const auto fork = t.branchFrom(a.nodeId, "festival-version", 4000);
    CHECK(fork.ok && t.currentId() == a.nodeId);
    CHECK(!t.branchFrom(a.nodeId, "festival-version", 4001).ok);
    const auto d = t.commit(withFade(t.currentDocument(), "2", "8.0"), info("D", 5000));
    CHECK(d.ok && !d.createdBranch && d.branchId == fork.branchId);
    CHECK(t.renameBranch(fork.branchId, "festival"));
    CHECK(!t.renameBranch(fork.branchId, "main"));
    CHECK(t.lowestCommonAncestor(b.nodeId, d.nodeId) == a.nodeId);
    CHECK(t.isAncestor(a.nodeId, d.nodeId));
    CHECK(!t.isAncestor(d.nodeId, a.nodeId));
    const auto diff = t.diffNodes(b.nodeId, d.nodeId);
    CHECK(diff && !diff->empty());
    CHECK(t.validate().empty());
    // Delete an unreferenced side branch (the auto branch holding C).
    std::uint64_t autoBranch = 0;
    for (const auto& br : t.branches())
        if (br.name.rfind("branch-", 0) == 0) autoBranch = br.id;
    CHECK(autoBranch != 0);
    CHECK(t.deleteBranch(autoBranch).ok);
    CHECK(!t.node(c.nodeId).has_value());
    CHECK(!t.deleteBranch(1).ok);                    // main protected
    CHECK(!t.deleteBranch(t.activeBranchId()).ok);   // active protected
    CHECK(t.validate().empty());
}

static void testTagsSnapshots() {
    HistoryTree t(baseDoc(), info("Open", 0));
    const auto a = t.commit(withFade(baseDoc(), "1", "4.0"), info("A", 1000));
    CHECK(t.tagNode(a.nodeId, {"Before doors", "approved", true, 1500}));
    CHECK(!t.tagNode(t.currentId(), {"", "", true, 0}));
    const auto b = t.commit(withFade(t.currentDocument(), "1", "9.0"), info("B", 2000));
    CHECK(!t.tagNode(b.nodeId, {"Before doors", "", true, 0})); // name unique
    CHECK(t.findTag("Before doors") == a.nodeId);
    CHECK(t.gotoTag("Before doors"));
    CHECK(t.currentDocument().entities.at("cue:1").fields.at("fade") == "4.0");
    SearchQuery q; q.taggedOnly = true;
    CHECK(t.search(q).size() == 1);
    CHECK(t.untag("Before doors"));
    CHECK(!t.gotoTag("Before doors"));
    CHECK(t.validate().empty());
}

static void testCoalesceAndTransactions() {
    HistoryTree::Options opt;
    opt.coalesceWindowMs = 1500;
    HistoryTree t(baseDoc(), info("Open", 0), opt);
    CommitInfo drag = info("Encoder: cue 1 fade", 1000);
    drag.coalesceKey = "enc:cue1.fade";
    const auto first = t.commit(withFade(baseDoc(), "1", "2.5"), drag);
    drag.tsMs = 1300;
    const auto folded = t.commit(withFade(t.currentDocument(), "1", "3.5"), drag);
    CHECK(folded.ok && folded.coalesced && folded.nodeId == first.nodeId);
    drag.tsMs = 5000; // outside the window: new undo step
    const auto later = t.commit(withFade(t.currentDocument(), "1", "4.5"), drag);
    CHECK(later.ok && !later.coalesced && later.nodeId != first.nodeId);
    CHECK(t.undo());
    CHECK(t.currentDocument().entities.at("cue:1").fields.at("fade") == "3.5");
    CHECK(t.redo());

    // Transaction: many edits, one undo step. Nested begin/end.
    const std::uint64_t before = t.currentId();
    CHECK(t.beginTransaction("Import cues", Author::Import, 6000));
    CHECK(t.beginTransaction("inner"));
    Document doc = t.currentDocument();
    doc.entities["cue:10"] = cue("10", "Imported", "1.0");
    CHECK(t.commit(doc, info("add", 6100)).inTransaction);
    doc.entities["cue:11"] = cue("11", "Imported 2", "1.0");
    CHECK(t.commit(doc, info("add2", 6200)).inTransaction);
    CHECK(!t.canUndo()); // no navigation mid-transaction
    CHECK(t.endTransaction().inTransaction);
    const auto done = t.endTransaction();
    CHECK(done.ok && t.currentId() != before);
    CHECK(t.node(t.currentId())->info.label == "Import cues");
    CHECK(t.undo() && t.currentId() == before);
    CHECK(t.currentDocument().entities.count("cue:10") == 0);
    CHECK(t.redo());
    // Rollback discards.
    CHECK(t.beginTransaction("discard me"));
    Document bad = t.currentDocument();
    bad.entities.clear();
    t.commit(bad, info("wipe", 7000));
    CHECK(t.rollbackTransaction());
    CHECK(!t.currentDocument().entities.empty());
    CHECK(t.validate().empty());
}

static HistoryTree mergeScenario(bool conflict) {
    HistoryTree t(baseDoc(), info("Open", 0));
    const std::uint64_t root = t.currentId();
    t.commit(withFade(baseDoc(), "1", "4.0"), info("main: cue1", 1000));
    t.branchFrom(root, "alt", 1500);
    t.commit(withFade(baseDoc(), conflict ? "1" : "2", conflict ? "8.0" : "6.0"),
             info("alt edit", 2000));
    t.checkoutBranch("main");
    return t;
}

static void testMerge() {
    {   // Clean merge: both sides' changes survive.
        HistoryTree t = mergeScenario(false);
        std::uint64_t altTip = 0;
        for (const auto& b : t.branches()) if (b.name == "alt") altTip = b.tip;
        const auto preview = t.previewMerge(altTip);
        CHECK(preview.ok && preview.conflicts.empty() && !preview.fastForward);
        CHECK(preview.merged.entities.at("cue:1").fields.at("fade") == "4.0");
        CHECK(preview.merged.entities.at("cue:2").fields.at("fade") == "6.0");
        const auto merged = t.merge(altTip, MergeStrategy::FailOnConflict, info("", 3000));
        CHECK(merged.ok);
        CHECK(t.node(merged.nodeId)->secondParent == altTip);
        CHECK(t.currentDocument().entities.at("cue:2").fields.at("fade") == "6.0");
        CHECK(t.merge(altTip, MergeStrategy::FailOnConflict, info("", 4000)).empty);
        CHECK(t.validate().empty());
        CHECK(t.undo()); // merge itself is undoable
        CHECK(t.currentDocument().entities.at("cue:2").fields.at("fade") == "3.0");
    }
    {   // Conflict: fail, then prefer-other, in separate trees.
        HistoryTree t = mergeScenario(true);
        std::uint64_t altTip = 0;
        for (const auto& b : t.branches()) if (b.name == "alt") altTip = b.tip;
        const auto preview = t.previewMerge(altTip);
        CHECK(preview.conflicts.size() == 1);
        CHECK(preview.conflicts[0].field == "fade");
        CHECK(!t.merge(altTip, MergeStrategy::FailOnConflict, info("", 3000)).ok);
        CHECK(t.merge(altTip, MergeStrategy::PreferOther, info("", 3000)).ok);
        CHECK(t.currentDocument().entities.at("cue:1").fields.at("fade") == "8.0");
        CHECK(t.validate().empty());

        HistoryTree t2 = mergeScenario(true);
        for (const auto& b : t2.branches()) if (b.name == "alt") altTip = b.tip;
        CHECK(t2.merge(altTip, MergeStrategy::PreferCurrent, info("", 3000)).ok);
        CHECK(t2.currentDocument().entities.at("cue:1").fields.at("fade") == "4.0");
    }
    {   // Fast-forward.
        HistoryTree t(baseDoc(), info("Open", 0));
        const auto a = t.commit(withFade(baseDoc(), "1", "4.0"), info("A", 1000));
        CHECK(t.undo());
        const auto ff = t.merge(a.nodeId, MergeStrategy::FailOnConflict, info("", 2000));
        CHECK(ff.ok && t.currentId() == a.nodeId);
    }
}

static void testRetentionAndPersistence() {
    HistoryTree::Options opt;
    opt.checkpointEvery = 8;
    HistoryTree t(baseDoc(), info("Open", 0), opt);
    std::uint64_t tagged = 0;
    for (int i = 1; i <= 50; ++i) {
        Document d = t.currentDocument();
        d.entities["cue:1"].fields["fade"] = std::to_string(i) + ".0";
        const auto r = t.commit(d, info("step " + std::to_string(i), i * 1000));
        CHECK(r.ok);
        if (i == 10) tagged = r.nodeId;
    }
    CHECK(t.tagNode(tagged, {"milestone", "", true, 0}));
    CHECK(t.stats().checkpoints >= 5);
    const std::size_t removed = t.pruneToLimit(20);
    CHECK(removed > 0);
    CHECK(t.stats().nodes <= 20);
    CHECK(t.currentDocument().entities.at("cue:1").fields.at("fade") == "50.0");
    CHECK(t.gotoTag("milestone")); // tagged snapshot survived pruning
    CHECK(t.currentDocument().entities.at("cue:1").fields.at("fade") == "10.0");
    CHECK(t.validate().empty());

    // maxNodes auto-prunes on commit.
    HistoryTree::Options capped;
    capped.maxNodes = 10;
    HistoryTree t2(baseDoc(), info("Open", 0), capped);
    for (int i = 1; i <= 30; ++i) {
        Document d = t2.currentDocument();
        d.entities["cue:1"].fields["fade"] = std::to_string(i) + ".5";
        CHECK(t2.commit(d, info("s", i * 1000)).ok);
    }
    CHECK(t2.stats().nodes <= 10);
    CHECK(t2.validate().empty());

    // Serialize round-trip with branch + tag + merge; corruption refused.
    HistoryTree t3 = mergeScenario(false);
    std::uint64_t altTip = 0;
    for (const auto& b : t3.branches()) if (b.name == "alt") altTip = b.tip;
    CHECK(t3.merge(altTip, MergeStrategy::FailOnConflict, info("Merge alt", 3000)).ok);
    CHECK(t3.tagNode(t3.currentId(), {"merged-ok", "", true, 3000}));
    const std::string text = t3.serialize();
    HistoryTree back(baseDoc(), info("x", 0));
    std::string err;
    CHECK(HistoryTree::deserialize(text, back, err));
    CHECK(back.currentDocument() == t3.currentDocument());
    CHECK(back.branches().size() == t3.branches().size());
    CHECK(back.findTag("merged-ok").has_value());
    CHECK(back.validate().empty());
    std::string corrupt = text;
    const auto pos = corrupt.find("Merge alt");
    CHECK(pos != std::string::npos);
    corrupt[pos] = 'X';
    CHECK(!HistoryTree::deserialize(corrupt, back, err));
    CHECK(!HistoryTree::deserialize("nonsense", back, err));
}

static fs::path tempDir(const std::string& name) {
    const auto base = fs::temp_directory_path() /
        ("lumen-history2-" + name + "-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(base);
    return base;
}

static void testBackups() {
    const fs::path dir = tempDir("backups");
    BackupManager mgr(dir.string());
    CHECK(mgr.list().empty());
    const auto m1 = mgr.createFromDocument(baseDoc(), "before doors",
                                           BackupKind::Manual, 1000);
    CHECK(m1.ok && m1.info.valid);
    Document changed = withFade(baseDoc(), "1", "7.0");
    const auto m2 = mgr.createFromDocument(changed, "after soundcheck",
                                           BackupKind::Manual, 2000);
    CHECK(m2.ok && m2.info.sequence > m1.info.sequence);
    CHECK(mgr.list().size() == 2);
    CHECK(mgr.list().front().id == m2.info.id); // newest first
    CHECK(mgr.newestValid()->id == m2.info.id);
    Document readBack;
    std::string err;
    CHECK(mgr.readDocument(m1.info.id, readBack, err));
    CHECK(readBack == baseDoc());

    // History backup round-trip.
    HistoryTree tree(baseDoc(), info("Open", 0));
    tree.commit(changed, info("edit", 1000));
    const auto hb = mgr.createFromHistory(tree, "with history", BackupKind::Manual, 3000);
    CHECK(hb.ok);
    HistoryTree treeBack(baseDoc(), info("x", 0));
    CHECK(mgr.readHistory(hb.info.id, treeBack, err));
    CHECK(treeBack.currentDocument() == changed);

    // Corrupt file: listed, refused, kept by prune.
    {
        std::ofstream f(dir / "broken.manual.000099.4000.lumenbak");
        f << "LUMEN-BACKUP2 1\nshow\tX\npayload\ngarbage";
    }
    bool sawCorrupt = false;
    for (const auto& b : mgr.list()) if (!b.valid) sawCorrupt = true;
    CHECK(sawCorrupt);
    std::string payload;
    CHECK(!mgr.read("broken.manual.000099.4000", payload, err));
    RetentionPolicy keepOne;
    keepOne.keepManual = 1; keepOne.keepAutosave = 1; keepOne.keepSafety = 1;
    // Pin the oldest manual: it must survive rotation.
    CHECK(mgr.setPinned(m1.info.id, true, err));
    const auto report = mgr.prune(keepOne, 5000);
    CHECK(report.keptCorrupt == 1);
    CHECK(mgr.find(m1.info.id).has_value());
    CHECK(mgr.find(hb.info.id).has_value()); // newest valid overall protected
    CHECK(!mgr.find(m2.info.id).has_value()); // rotated out
    CHECK(mgr.describe().find("CORRUPT") != std::string::npos);

    // Restore over a file backs the replaced file up first.
    const fs::path target = dir / "show.lumen";
    { std::ofstream f(target); f << "current show content"; }
    std::string preId;
    const auto restored = mgr.restoreToFile(m1.info.id, target.string(), 6000, &preId);
    CHECK(restored.ok && !preId.empty());
    std::string targetContent;
    { std::ifstream f(target); std::ostringstream ss; ss << f.rdbuf(); targetContent = ss.str(); }
    Document restoredDoc;
    CHECK(parseDocument(targetContent, restoredDoc, err));
    CHECK(restoredDoc == baseDoc());
    std::string prePayload;
    CHECK(mgr.read(preId, prePayload, err));
    CHECK(prePayload == "current show content");
    CHECK(mgr.list(BackupKind::PreRestore).size() == 1);

    // Export / import, corrupt import refused.
    const fs::path exported = dir / "usb" / "copy.lumenbak";
    CHECK(mgr.exportTo(m1.info.id, exported.string()).ok);
    BackupManager other((dir / "other").string());
    const auto imported = other.importFrom(exported.string(), 7000);
    CHECK(imported.ok && imported.info.pinned); // pin travels with the backup
    CHECK(!other.importFrom((dir / "broken.manual.000099.4000.lumenbak").string(), 7000).ok);
    CHECK(mgr.remove(m1.info.id, err));
    CHECK(!mgr.remove(m1.info.id, err));
    fs::remove_all(dir);
}

static void testBackupRotation() {
    const fs::path dir = tempDir("rotation");
    BackupManager mgr(dir.string());
    for (int i = 0; i < 5; ++i)
        CHECK(mgr.create("payload-" + std::to_string(i), "Show", "auto",
                         BackupKind::Autosave, 1000 + i * 1000).ok);
    RetentionPolicy policy;
    policy.keepAutosave = 2;
    const auto report = mgr.prune(policy, 100000);
    CHECK(report.removedIds.size() == 3);
    CHECK(mgr.list(BackupKind::Autosave).size() == 2);

    // Daily thinning: 3 autosaves on one old day + 1 next day -> 1 per day.
    const std::int64_t day = 86'400'000;
    const std::int64_t base = 20 * day;
    BackupManager mgr2((dir / "thin").string());
    for (int i = 0; i < 3; ++i)
        mgr2.create("p", "Show", "auto", BackupKind::Autosave, base + i * 3600000);
    mgr2.create("p", "Show", "auto", BackupKind::Autosave, base + day);
    RetentionPolicy thin;
    thin.keepAutosave = 100;
    thin.thinAutosaveAfterMs = day;
    const auto thinReport = mgr2.prune(thin, base + 10 * day);
    CHECK(thinReport.removedIds.size() == 2);
    CHECK(mgr2.list().size() == 2);

    // Age rule, but newest valid always survives.
    RetentionPolicy age;
    age.keepAutosave = 100;
    age.maxAgeMs = day;
    mgr2.prune(age, base + 30 * day);
    CHECK(mgr2.list().size() == 1);

    AutosavePolicy autosave{60000, 3};
    CHECK(!autosave.due(0, 1000, 2));
    CHECK(autosave.due(0, 1000, 3));
    CHECK(!autosave.due(1000, 30000, 5));
    CHECK(autosave.due(1000, 61000, 5));
    fs::remove_all(dir);
}

static void testPerf() {
    using Clock = std::chrono::steady_clock;
    Document big;
    big.name = "Big";
    for (int i = 0; i < 500; ++i)
        big.entities["cue:" + std::to_string(i)] =
            cue(std::to_string(i), "Cue " + std::to_string(i), "1.0");
    HistoryTree t(big, info("Open", 0));
    const auto t0 = Clock::now();
    const std::clock_t cpu0 = std::clock();
    for (int i = 1; i <= 2000; ++i) {
        Document d = t.currentDocument();
        d.entities["cue:" + std::to_string(i % 500)].fields["fade"] =
            std::to_string(i) + ".0";
        t.commit(d, info("edit", i));
    }
    const auto t1 = Clock::now();
    const double commitCpuMs =
        1000.0 * static_cast<double>(std::clock() - cpu0) / CLOCKS_PER_SEC;
    for (int i = 0; i < 100; ++i) CHECK(t.documentAt(1 + i * 20).has_value());
    Document other = t.currentDocument();
    other.entities["cue:1"].fields["fade"] = "99";
    const auto d = diffDocuments(big, other);
    const auto t2 = Clock::now();
    const double commitMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    const double readMs = std::chrono::duration<double, std::milli>(t2 - t1).count();
    std::cout << "perf: 2000 commits (500-entity doc) " << commitMs
              << " ms wall / " << commitCpuMs
              << " ms CPU; 100 reconstructions + big diff " << readMs << " ms; "
              << t.describe() << "\n";
    CHECK(commitCpuMs < 5000); // CPU gate: wall time is load-dependent here
    CHECK(readMs < 10000);
    CHECK(t.validate().empty());
}

static void testLoaderCaps() {
    // F1: oversize sparse history/backup rejected by stat cap, named
    // error; valid save/load + backup create/read round-trip.
    const fs::path dir = fs::temp_directory_path() / "lumen-history2-caps";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    HistoryTree tree(baseDoc(), info("Open", 0));
    std::string error;
    const std::string okPath = (dir / "tree.lumenhist").string();
    CHECK(tree.saveToFile(okPath, error));
    HistoryTree loaded(baseDoc(), info("Open", 0));
    CHECK(HistoryTree::loadFromFile(okPath, loaded, error));
    const std::string big = (dir / "big.lumenhist").string();
    { std::ofstream f(big, std::ios::binary); }
    fs::resize_file(big, kMaxHistoryFileBytes + 1);
    HistoryTree guarded(baseDoc(), info("Keep", 0));
    CHECK(!HistoryTree::loadFromFile(big, guarded, error));
    CHECK(error.find("file too large") != std::string::npos);
    CHECK(error.find("kMaxHistoryFileBytes") != std::string::npos);
    BackupManager mgr((dir / "backups").string());
    const auto made = mgr.create("payload-text", "show", "cap",
                                 BackupKind::Manual, 1700000000000);
    CHECK(made.ok);
    std::string payload;
    CHECK(mgr.read(made.info.id, payload, error));
    CHECK(payload == "payload-text");
    fs::resize_file(made.info.path, kMaxHistoryBackupFileBytes + 1);
    const auto info = mgr.verify(made.info.id);
    CHECK(!info.valid);
    CHECK(info.problem.find("file too large") != std::string::npos);
    CHECK(info.problem.find("kMaxHistoryBackupFileBytes") !=
          std::string::npos);
    CHECK(!mgr.read(made.info.id, payload, error));
    CHECK(error.find("file too large") != std::string::npos);
    fs::remove_all(dir, ec);
}

int main() {
    testDiffAndPatch();
    testLinearUndoRedo();
    testBranching();
    testTagsSnapshots();
    testCoalesceAndTransactions();
    testMerge();
    testRetentionAndPersistence();
    testBackups();
    testBackupRotation();
    testPerf();
    testLoaderCaps();
    std::cout << "history2: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures ? 1 : 0;
}

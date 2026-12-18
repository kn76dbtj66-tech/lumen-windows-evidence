#include "lumen/pisync/pisync.hpp"
#include "lumen/pisync/pisync_c.h"
#include <cmath>
#include <iostream>
#include <string>
using namespace lumen::pisync;
static int checks = 0, fails = 0;
#define CHECK(cond) do { ++checks; if (!(cond)) { ++fails; \
    std::cout << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
static Snapshot mk(std::string id, int rev = 1, std::string sum = "aaaa1111") {
    Snapshot s; s.id = std::move(id); s.name = "Backup " + s.id; s.showId = "main-show";
    s.createdDay = 10; s.revision = rev; s.sizeKb = 1024; s.itemCount = 100;
    s.checksum = std::move(sum); s.verified = true; s.tags = {"full"};
    s.syncState = SyncState::Pending; return s;
}
int main() {
    // names / parse round-trips
    CHECK(originName(Origin::Pi) == "pi"); CHECK(parseOrigin("DESKTOP") == Origin::Desktop);
    CHECK(!parseOrigin("cloud")); CHECK(parseKind("checkpoint") == Kind::Checkpoint);
    CHECK(parseSyncState("local-only") == SyncState::LocalOnly); CHECK(!parseSyncState("x"));
    CHECK(planActionName(PlanAction::Pull) == "pull");
    CHECK(issueCodeName(IssueCode::DuplicateId) == "duplicate-id");
    CHECK(validChecksum("0123abcd")); CHECK(!validChecksum("0123ABCd")); CHECK(!validChecksum("abc"));
    // validation taxonomy
    Snapshot bad; auto issues = validateSnapshot(bad);
    CHECK(issues.size() >= 4); CHECK(!validSnapshot(bad));
    Snapshot b2 = mk("ok-id"); b2.baseRevision = 5; CHECK(!validSnapshot(b2));
    b2 = mk("ok-id"); b2.kind = Kind::Incremental; b2.baseRevision = 1; CHECK(!validSnapshot(b2));
    b2 = mk("ok-id"); b2.isTemplate = true; CHECK(!validSnapshot(b2)); // kind mismatch
    b2 = mk("ok-id"); b2.builtin = true; CHECK(!validSnapshot(b2));
    b2 = mk("ok-id"); b2.syncState = SyncState::Synced; CHECK(!validSnapshot(b2)); // no sync day
    b2 = mk("ok-id"); b2.tags = {"full", "full"}; CHECK(!validSnapshot(b2));
    CHECK(validateSet({mk("a"), mk("a")}).size() == 1);
    CHECK(builtinTemplates().size() == 4);
    for (const auto& t : builtinTemplates()) CHECK(validSnapshot(t));
    CHECK(builtinSyncPresets().size() == 4);

    Registry reg;
    CHECK(reg.empty()); CHECK(reg.loadTemplates() == 4); CHECK(reg.loadTemplates() == 0);
    CHECK(reg.add(mk("snap-a", 5, "aaaa1111")));
    CHECK(!reg.add(mk("snap-a"))); CHECK(!reg.add(bad));
    auto b = mk("snap-b", 3, "bbbb2222"); b.createdDay = 12; b.sizeKb = 2048;
    b.tags = {"nightly"}; b.notes = "note | 100% ; ok";
    CHECK(reg.add(b));
    CHECK(reg.instantiateTemplate("tpl-pre-show", "cp-1", "main-show", 13, 5));
    CHECK(!reg.instantiateTemplate("snap-a", "cp-2", "main-show", 13, 5));
    CHECK(reg.size() == 7);
    // edits + locked
    CHECK(reg.rename("snap-a", "Main | Backup")); CHECK(reg.setFavorite("snap-a", true));
    CHECK(reg.setPinned("snap-a", true)); CHECK(reg.addTag("snap-a", "pinned-x"));
    CHECK(!reg.addTag("snap-a", "pinned-x")); CHECK(reg.removeTag("snap-a", "pinned-x"));
    CHECK(!reg.removeTag("snap-a", "pinned-x"));
    CHECK(reg.markSynced("snap-a", 14));
    CHECK(reg.find("snap-a")->syncState == SyncState::Synced);
    CHECK(reg.bumpRevision("snap-b", "bbbb3333", 15));
    CHECK(reg.find("snap-b")->revision == 4 && reg.find("snap-b")->baseRevision == 3);
    CHECK(reg.find("snap-b")->syncState == SyncState::Pending && !reg.find("snap-b")->verified);
    CHECK(!reg.bumpRevision("tpl-minimal", "dddd4444", 15));
    CHECK(reg.setLocked("snap-b", true));
    CHECK(!reg.rename("snap-b", "x")); CHECK(!reg.remove("snap-b"));
    CHECK(reg.setLocked("snap-b", false)); CHECK(reg.setVerified("snap-b", true));
    CHECK(reg.duplicate("snap-a", "snap-a-copy"));
    CHECK(reg.find("snap-a-copy")->locked == false);
    CHECK(reg.move("snap-a-copy", 0)); CHECK(reg.ids().front() == "snap-a-copy");
    CHECK(reg.remove("snap-a-copy")); CHECK(!reg.remove("missing"));
    // search/filter/sort
    Filter f; f.query = "BACKUP"; CHECK(reg.search(f).size() >= 2);
    f = Filter{}; f.tag = "nightly"; f.showId = "main-show"; CHECK(reg.search(f) == std::vector<std::string>{"snap-b"});
    f = Filter{}; f.templatesOnly = true; CHECK(reg.search(f).size() == 4);
    f = Filter{}; f.verifiedOnly = true; f.showId = "main-show";
    CHECK(reg.search(f).size() == 3);
    f = Filter{}; f.sort = SortKey::Revision; f.ascending = false;
    CHECK(reg.search(f).front() == "snap-a");
    f = Filter{}; f.sort = SortKey::Size; CHECK(reg.search(f).front() == "cp-1");
    CHECK(reg.shows().size() == 2); CHECK(!reg.tags().empty());
    auto st = reg.stats();
    CHECK(st.total == 7 && st.templates == 4 && st.pinned == 1 && st.highestRevision == 5);
    CHECK(st.newestId == "snap-b"); CHECK(reg.validateAll().empty());
    // batch
    auto br = reg.batchSetFavorite({"snap-a", "snap-b", "missing"}, true);
    CHECK(br.changed == 1 && br.missing == 1); // snap-a already favorite
    br = reg.batchAddTag({"snap-a", "snap-b"}, "archived"); CHECK(br.changed == 2);
    br = reg.batchMarkSynced({"snap-b"}, 16); CHECK(br.changed == 1);
    // sync plan
    Registry sync;
    sync.add(mk("push-me", 5, "aaaa1111")); sync.add(mk("same", 2, "bbbb2222"));
    auto unv = mk("unverified", 2, "cccc3333"); unv.verified = false; sync.add(unv);
    sync.add(mk("clash", 3, "dddd4444")); sync.add(mk("pull-me", 1, "eeee5555"));
    sync.add(mk("local-only", 1, "ffff6666")); sync.loadTemplates();
    std::vector<RemoteEntry> remote = {
        {"push-me", "main-show", "aaaa0000", 4, 900, 9},
        {"same", "main-show", "bbbb2222", 2, 1024, 9},
        {"unverified", "main-show", "cccc3333", 2, 1024, 9},
        {"clash", "main-show", "dddd9999", 3, 1024, 9},
        {"pull-me", "main-show", "eeee7777", 2, 1500, 11},
        {"desktop-only", "main-show", "1111aaaa", 1, 700, 8},
        {"broken", "main-show", "ZZZ", 1, 10, 8},
    };
    auto plan = sync.planSync(remote);
    CHECK(plan.push == 2 && plan.pull == 2 && plan.skip == 1);
    CHECK(plan.verify == 1 && plan.conflicts == 2 && !plan.feasible);
    CHECK(plan.transferKb == 1024 + 1024 + 1500 + 700);
    CHECK(plan.entries.size() == 8); // templates excluded
    auto pushOnly = sync.planSync(remote, SyncDirection::PushOnly);
    CHECK(pushOnly.pull == 0);
    auto withTpl = sync.planSync(remote, SyncDirection::Bidirectional, true);
    CHECK(withTpl.entries.size() == 12);
    // conflict resolution
    Snapshot remoteClash = mk("clash", 3, "dddd9999"); remoteClash.origin = Origin::Desktop;
    CHECK(sync.resolveConflict("clash", remoteClash, ConflictStrategy::KeepBoth, "clash-desktop"));
    CHECK(sync.find("clash-desktop") != nullptr);
    CHECK(sync.find("clash")->syncState == SyncState::Conflict);
    CHECK(sync.resolveConflict("clash", remoteClash, ConflictStrategy::KeepLocal));
    CHECK(sync.find("clash")->revision == 4);
    CHECK(sync.resolveConflict("clash", remoteClash, ConflictStrategy::KeepRemote));
    CHECK(sync.find("clash")->checksum == "dddd9999");
    CHECK(sync.find("clash")->syncState == SyncState::Synced);
    CHECK(sync.resolveConflict("clash", remoteClash, ConflictStrategy::Manual));
    CHECK(sync.find("clash")->syncState == SyncState::Conflict);
    CHECK(!sync.resolveConflict("missing", remoteClash, ConflictStrategy::Manual));
    // restore checks + steps + retention
    auto rc = reg.checkRestore("snap-a", "main-show", 5, 100000, 20);
    CHECK(rc.ok && rc.errors.empty());
    CHECK(!reg.checkRestore("snap-a", "other-show", 5, 100000, 20).ok);
    CHECK(!reg.checkRestore("snap-a", "main-show", 9, 100000, 20).ok); // rollback
    auto rb = reg.checkRestore("snap-a", "main-show", 9, 100000, 20, true);
    CHECK(rb.ok && !rb.warnings.empty());
    CHECK(!reg.checkRestore("snap-a", "main-show", 5, 10, 20).ok); // space
    CHECK(!reg.checkRestore("tpl-minimal", "template-show", 1, 100000, 20).ok);
    CHECK(!reg.checkRestore("missing", "", 0, -1, 0).ok);
    CHECK(reg.restoreSteps("snap-a").size() == 5);
    CHECK(reg.restoreSteps("missing").empty());
    Registry ret;
    for (int i = 0; i < 5; ++i) { auto s = mk("s" + std::to_string(i)); s.createdDay = i; ret.add(s); }
    ret.setPinned("s0", true);
    CHECK(ret.pruneSuggestions(2, -1, 100) == std::vector<std::string>({"s1", "s2"}));
    CHECK(ret.pruneSuggestions(10, 2, 100).size() == 4); // age rule, pinned kept
    // report / codec / import-export
    CHECK(reg.report(ReportFormat::Csv).find("id,name,show") == 0);
    CHECK(reg.report(ReportFormat::Markdown).find("| snap-a |") != std::string::npos);
    CHECK(reg.report(ReportFormat::Text).find("snap-b") != std::string::npos);
    std::string encoded = reg.encode();
    Registry restored; CHECK(restored.decode(encoded));
    CHECK(restored.ids() == reg.ids());
    CHECK(restored.find("snap-b")->notes == "note | 100% ; ok");
    CHECK(restored.report(ReportFormat::Csv) == reg.report(ReportFormat::Csv));
    std::string tampered = encoded; tampered[20] = tampered[20] == 'x' ? 'y' : 'x';
    Registry t2; CHECK(!t2.decode(tampered)); CHECK(t2.empty());
    CHECK(!t2.decode("garbage")); CHECK(!t2.decode(""));
    Registry imp; imp.add(mk("snap-a", 1, "9999aaaa"));
    auto ir = imp.importText(reg.exportText({"snap-a", "snap-b", "missing"}),
                             MergePolicy::SkipExisting);
    CHECK(ir.added == 1 && ir.skipped == 1);
    ir = imp.importText(reg.exportText({"snap-a"}), MergePolicy::ReplaceExisting);
    CHECK(ir.replaced == 1 && imp.find("snap-a")->revision == 5);
    ir = imp.importText(reg.exportText({"snap-a"}), MergePolicy::RenameIncoming);
    CHECK(ir.renamed == 1 && imp.find("snap-a-2") != nullptr);
    ir = imp.importText("broken", MergePolicy::SkipExisting);
    CHECK(ir.invalid == 1);
    // a11y / undo-redo / AI intents
    CHECK(reg.a11yNodes().size() == reg.size());
    CHECK(reg.announce("snap-a").find("revision 5") != std::string::npos);
    CHECK(reg.announce("missing") == "Snapshot not found");
    Registry u; u.add(mk("one")); u.add(mk("two"));
    CHECK(u.undo() && u.size() == 1); CHECK(u.redo() && u.size() == 2);
    CHECK(u.undo() && u.undo() && u.empty()); CHECK(!u.undo());
    auto intent = reg.proposeSync("snap-a");
    CHECK(intent.valid && intent.physicalOutputBlocked && intent.requiresConfirmation);
    CHECK(!reg.proposeSync("tpl-minimal").valid);
    CHECK(!sync.proposeSync("clash").valid); // conflict state
    CHECK(reg.proposeRestore("snap-a", 5).valid);
    CHECK(!reg.proposeRestore("missing", 0).valid);
    // C demo
    double out[7] = {};
    CHECK(lumen_pisync_demo(out, 7) == 7);
    CHECK(out[0] == 7 && out[1] == 2 && out[2] == 2 && out[3] == 1 && out[4] == 4);
    CHECK(out[5] > 100 && out[6] == 1.0);
    CHECK(lumen_pisync_demo(out, 3) == 0); CHECK(lumen_pisync_demo(nullptr, 7) == 0);
    std::cout << "pisync checks=" << checks << " fails=" << fails
              << " demo=[" << out[0] << "," << out[1] << "," << out[2] << "," << out[3]
              << "," << out[4] << "," << out[5] << "," << out[6] << "]\n";
    return fails ? 1 : 0;
}

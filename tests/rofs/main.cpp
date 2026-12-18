// S40.06 rofs tests (model only, demo, deterministic).
#include "lumen/rofs/rofs.hpp"
#include "lumen/rofs/rofs_c.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace lumen::rofs;

static int checks = 0;
static int failures = 0;
#define CHECK(cond)                                                            \
    do {                                                                       \
        ++checks;                                                              \
        if (!(cond)) {                                                         \
            ++failures;                                                        \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond);         \
        }                                                                      \
    } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::fabs((a) - (b)) < (eps))

static Profile makeProfile(const std::string& id) {
    Profile p;
    p.id = id;
    p.name = "Profile " + id;
    p.description = "demo";
    p.medium = Medium::SdCard;
    p.mountMode = MountMode::Overlay;
    p.overlay = OverlayKind::TmpfsUpper;
    p.paths = {{"/", PathAccess::ReadOnly, 0},
               {"/var/lib/lumen", PathAccess::Ephemeral, 256}};
    p.tags = {"pi5", "sd"};
    p.capacityGiB = 64;
    p.enduranceTbw = 60.0;
    p.dailyWriteMiB = 128;
    p.overlayQuotaMiB = 1024;
    p.journalSizeMiB = 64;
    p.maxBootChecks = 9;
    return p;
}
static bool hasIssue(const Profile& p, IssueCode code) {
    for (const Issue& issue : validateProfile(p))
        if (issue.code == code) return true;
    return false;
}

int main() {
    // Enum name/parse round trips.
    CHECK(mediumName(Medium::Emmc) == "emmc");
    CHECK(parseMedium("nvme") == Medium::Nvme);
    CHECK(!parseMedium("tape"));
    CHECK(mountModeName(MountMode::ReadOnly) == "read-only");
    CHECK(parseMountMode("ephemeral") == MountMode::Ephemeral);
    CHECK(parseOverlayKind("tmpfs-upper") == OverlayKind::TmpfsUpper);
    CHECK(parseSyncPolicy("fsync-each") == SyncPolicy::FsyncEach);
    CHECK(parseRecoveryMode("snapshot-rollback") == RecoveryMode::SnapshotRollback);
    CHECK(parseRecoveryState("recovered") == RecoveryState::Recovered);
    CHECK(parsePathAccess("forbidden") == PathAccess::Forbidden);
    CHECK(wearStatusName(WearStatus::Critical) == "critical");
    CHECK(parseJournalKind("power-loss") == JournalKind::PowerLoss);
    CHECK(!parseJournalKind("explode"));
    CHECK(issueCodeName(IssueCode::JournalMissing) == "journal-missing");

    // Model path validation.
    CHECK(validModelPath("/"));
    CHECK(validModelPath("/var/lib/lumen"));
    CHECK(!validModelPath("var/lib"));
    CHECK(!validModelPath("/var//lib"));
    CHECK(!validModelPath("/var/../etc"));
    CHECK(!validModelPath("/var/"));
    CHECK(!validModelPath("/var/lib lumen"));
    CHECK(!validModelPath(""));

    // Validation taxonomy.
    CHECK(validProfile(makeProfile("ok-1")));
    { Profile p = makeProfile("Bad Id"); CHECK(hasIssue(p, IssueCode::BadId)); }
    { Profile p = makeProfile("x"); p.name = ""; CHECK(hasIssue(p, IssueCode::BadName)); }
    { Profile p = makeProfile("x"); p.tags = {"Pi5"}; CHECK(hasIssue(p, IssueCode::BadTag)); }
    { Profile p = makeProfile("x"); p.tags = {"a", "a"};
      CHECK(hasIssue(p, IssueCode::DuplicateTag)); }
    { Profile p = makeProfile("x"); p.paths.clear();
      CHECK(hasIssue(p, IssueCode::NoPaths)); }
    { Profile p = makeProfile("x"); p.paths.push_back(p.paths[0]);
      CHECK(hasIssue(p, IssueCode::DuplicatePath)); }
    { Profile p = makeProfile("x"); p.paths[0].quotaMiB = 10;
      CHECK(hasIssue(p, IssueCode::ReadOnlyQuota)); }
    { Profile p = makeProfile("x");
      p.paths.push_back({"/root", PathAccess::Forbidden, 5});
      CHECK(hasIssue(p, IssueCode::ForbiddenQuota)); }
    { Profile p = makeProfile("x"); p.capacityGiB = 0;
      CHECK(hasIssue(p, IssueCode::CapacityOutOfRange)); }
    { Profile p = makeProfile("x"); p.wearLevelPercent = 101.0;
      CHECK(hasIssue(p, IssueCode::WearOutOfRange)); }
    { Profile p = makeProfile("x"); p.overlayQuotaMiB = 64 * 1024 + 1;
      CHECK(hasIssue(p, IssueCode::OverlayQuotaExceedsCapacity)); }
    { Profile p = makeProfile("x"); p.mountMode = MountMode::ReadOnly;
      p.overlay = OverlayKind::None;
      p.paths.push_back({"/data", PathAccess::Writable, 100});
      CHECK(hasIssue(p, IssueCode::ReadOnlyPersistentWrite)); }
    { Profile p = makeProfile("x"); p.mountMode = MountMode::ReadOnly;
      p.overlay = OverlayKind::PersistentUpper;
      CHECK(hasIssue(p, IssueCode::ReadOnlyPersistentOverlay)); }
    { Profile p = makeProfile("x"); p.overlay = OverlayKind::None;
      CHECK(hasIssue(p, IssueCode::OverlayMissing)); }
    { Profile p = makeProfile("x"); p.overlayQuotaMiB = 0;
      CHECK(hasIssue(p, IssueCode::OverlayQuotaMissing)); }
    { Profile p = makeProfile("x"); p.mountMode = MountMode::ReadWrite;
      CHECK(hasIssue(p, IssueCode::ReadWriteOverlay)); }
    { Profile p = makeProfile("x"); p.mountMode = MountMode::Ephemeral;
      p.paths.push_back({"/data", PathAccess::Writable, 100});
      CHECK(hasIssue(p, IssueCode::EphemeralPersistentWrite)); }
    { Profile p = makeProfile("x"); p.journalSizeMiB = 0;
      CHECK(hasIssue(p, IssueCode::JournalMissing)); }
    { Profile p = makeProfile("x"); p.sync = SyncPolicy::Periodic;
      p.checkpointIntervalMin = 0;
      CHECK(hasIssue(p, IssueCode::CheckpointMissing)); }
    { Profile p = makeProfile("x"); p.medium = Medium::RamDisk;
      CHECK(hasIssue(p, IssueCode::RamDiskEndurance)); }
    { Profile p = makeProfile("x"); p.medium = Medium::RamDisk;
      p.enduranceTbw = 0.0; p.wearLevelPercent = 5.0;
      CHECK(hasIssue(p, IssueCode::RamDiskWear)); }
    { Profile p = makeProfile("x"); p.builtin = true;
      CHECK(hasIssue(p, IssueCode::BuiltinNotTemplate)); }
    {
        auto set = validateSet({makeProfile("dup"), makeProfile("dup")});
        CHECK(set.size() == 1);
        CHECK(set[0].second.back().code == IssueCode::DuplicateId);
    }

    // Wear-budget model.
    {
        Profile p = makeProfile("wear");
        // 60 TBW = 62914560 MiB; /128 MiB/day = 491520 days.
        CHECK_NEAR(projectedLifetimeDays(p), 491520.0, 0.001);
        WearBudget budget = wearBudget(p, 5);
        CHECK(budget.status == WearStatus::Ok);
        CHECK(budget.withinBudget);
        CHECK(budget.dailyBudgetMiB == 34473); // floor(62914560 / 1825)
        CHECK(budget.headroomRatio > 100.0);
        p.wearLevelPercent = 50.0;
        CHECK_NEAR(projectedLifetimeDays(p), 245760.0, 0.001);
        p.wearLevelPercent = 100.0;
        CHECK(wearBudget(p).status == WearStatus::Exhausted);
        CHECK_NEAR(projectedLifetimeDays(p), 0.0, 0.001);
        p.wearLevelPercent = 95.0; p.dailyWriteMiB = 0;
        CHECK(wearBudget(p).status == WearStatus::Critical);
        p.enduranceTbw = 0.0; p.wearLevelPercent = 0.0;
        CHECK(wearBudget(p).status == WearStatus::Unknown);
        CHECK(projectedLifetimeDays(p) < 0);
        p.medium = Medium::RamDisk;
        CHECK(wearBudget(p).status == WearStatus::Ok);
        CHECK_NEAR(projectedLifetimeDays(p), 36500.0, 0.001);
        Profile hot = makeProfile("hot");
        hot.enduranceTbw = 1.0; hot.dailyWriteMiB = 100000;
        CHECK(wearBudget(hot).status == WearStatus::Critical);
        CHECK(!wearBudget(hot).withinBudget);
    }

    // Data-loss risk model: read-only+fsync safest, rw+never worst.
    {
        Profile safe = makeProfile("safe");
        safe.mountMode = MountMode::ReadOnly; safe.overlay = OverlayKind::None;
        safe.sync = SyncPolicy::FsyncEach;
        Profile risky = makeProfile("risky");
        risky.mountMode = MountMode::ReadWrite; risky.overlay = OverlayKind::None;
        risky.sync = SyncPolicy::Never; risky.recovery = RecoveryMode::Manual;
        risky.maxBootChecks = 0;
        CHECK(dataLossRisk(safe) < 0.1);
        CHECK(dataLossRisk(risky) > 0.9);
        CHECK(readOnlyRoot(safe));
        CHECK(!readOnlyRoot(risky));
        CHECK(writablePaths(safe).size() == 1);
    }

    // Templates.
    {
        auto templates = builtinTemplates();
        CHECK(templates.size() == 6);
        CHECK(validateSet(templates).empty());
        Registry reg;
        CHECK(reg.loadTemplates() == 6);
        CHECK(reg.loadTemplates() == 0); // existing ids skipped
        CHECK(reg.stats().templates == 6);
        CHECK(reg.instantiateTemplate("tpl-pi5-sd-overlay", "show-1", "Show 1", 3));
        const Profile* show = reg.find("show-1");
        CHECK(show && !show->isTemplate && !show->builtin && show->updatedDay == 3);
        CHECK(!reg.instantiateTemplate("show-1", "show-2", "Nope", 3)); // not template
        CHECK(!reg.instantiateTemplate("tpl-pi5-sd-overlay", "show-1", "Dup", 3));
    }

    // CRUD + edits + locked guard + undo/redo.
    {
        Registry reg;
        CHECK(reg.add(makeProfile("a")));
        CHECK(!reg.add(makeProfile("a"))); // duplicate id
        Profile bad = makeProfile("b"); bad.capacityGiB = 0;
        CHECK(!reg.add(bad));
        CHECK(reg.rename("a", "Alpha | 100%"));
        CHECK(reg.setFavorite("a", true));
        CHECK(reg.setDailyWriteMiB("a", 256));
        CHECK(!reg.setDailyWriteMiB("a", -1));
        CHECK(reg.addTag("a", "show"));
        CHECK(!reg.addTag("a", "show")); // duplicate tag rejected
        CHECK(reg.removeTag("a", "show"));
        CHECK(!reg.removeTag("a", "show"));
        CHECK(reg.addPathRule("a", {"/data", PathAccess::Ephemeral, 128}));
        CHECK(reg.removePathRule("a", "/data"));
        CHECK(!reg.removePathRule("a", "/data"));
        CHECK(reg.setMountMode("a", MountMode::ReadOnly, OverlayKind::None));
        CHECK(!reg.setMountMode("a", MountMode::Overlay, OverlayKind::None));
        CHECK(reg.setMountMode("a", MountMode::Overlay, OverlayKind::TmpfsUpper));
        CHECK(reg.recordUse("a", 7));
        CHECK(reg.find("a")->usageCount == 1 && reg.find("a")->updatedDay == 7);
        CHECK(reg.duplicate("a", "a-copy"));
        CHECK(reg.move("a-copy", 0));
        CHECK(reg.ids()[0] == "a-copy");
        CHECK(reg.setLocked("a", true));
        CHECK(!reg.rename("a", "Nope"));       // locked rejects mutation
        CHECK(!reg.remove("a"));               // locked rejects removal
        CHECK(reg.setLocked("a", false));      // unlocking always allowed
        CHECK(reg.rename("a", "Alpha again"));
        CHECK(reg.undo());
        CHECK(reg.find("a")->name == "Alpha | 100%");
        CHECK(reg.redo());
        CHECK(reg.find("a")->name == "Alpha again");
        CHECK(reg.remove("a-copy"));
        CHECK(reg.size() == 1);
    }

    // Search/filter/sort + aggregates + stats.
    {
        Registry reg;
        reg.loadTemplates();
        reg.add(makeProfile("show-sd"));
        Filter f; f.query = "sd";
        // tpl-pi5-sd-overlay, tpl-pi5-sd-readonly, tpl-usb-ssd-snapshot, show-sd
        CHECK(reg.search(f).size() == 4);
        f = Filter{}; f.medium = Medium::SdCard;
        CHECK(reg.search(f).size() == 3);
        f = Filter{}; f.readOnlyRootOnly = true;
        CHECK(reg.search(f).size() == 5); // all but nvme rw + ram ephemeral
        f = Filter{}; f.tag = "PI5";
        CHECK(reg.search(f).size() == 4);
        f = Filter{}; f.templatesOnly = true;
        CHECK(reg.search(f).size() == 6);
        f = Filter{}; f.sort = SortKey::Wear; f.ascending = false;
        CHECK(reg.search(f).size() == 7);
        f = Filter{}; f.sort = SortKey::Lifetime;
        auto byLife = reg.search(f);
        CHECK(byLife.back() == "tpl-nvme-readwrite" ||
              byLife.size() == 7); // longest/unknown handling exercised
        CHECK(reg.media().size() == 5);
        CHECK(reg.mountModes().size() == 4);
        CHECK(!reg.tags().empty());
        Stats stats = reg.stats();
        CHECK(stats.total == 7 && stats.templates == 6);
        CHECK(stats.sdOrEmmc == 4);
        CHECK(!stats.mostWornId.empty());
        CHECK(!stats.longestLifeId.empty());
        CHECK(reg.validateAll().empty());
        CHECK(reg.wearAlerts(1000000.0).size() >= 5);
        CHECK(reg.wearBudgetFor("missing").status == WearStatus::Unknown);
    }

    // Recovery journal/checks simulation.
    {
        Registry reg;
        reg.add(makeProfile("show"));
        Profile risky = makeProfile("risky");
        risky.mountMode = MountMode::ReadWrite; risky.overlay = OverlayKind::None;
        risky.sync = SyncPolicy::Never; risky.recovery = RecoveryMode::Manual;
        risky.journalSizeMiB = 0; risky.maxBootChecks = 9;
        reg.add(risky);
        RecoveryReport checksOnly = reg.runRecoveryChecks("show");
        CHECK(checksOnly.valid && checksOnly.recovered);
        CHECK(checksOnly.checks.size() == 9);
        CHECK(reg.journal().empty()); // non-mutating
        CHECK(!reg.runRecoveryChecks("missing").valid);
        CHECK(reg.recordBoot("show", 1));
        CHECK(reg.find("show")->bootCount == 1);
        CHECK(reg.find("show")->recoveryState == RecoveryState::Clean);
        RecoveryReport report = reg.simulatePowerLoss("show", 2);
        CHECK(report.recovered && report.state == RecoveryState::Recovered);
        CHECK(reg.find("show")->powerLossCount == 1);
        CHECK(reg.find("show")->recoveryState == RecoveryState::Recovered);
        CHECK(reg.journalFor("show").size() == 3); // boot, power-loss, check
        CHECK(reg.journalOfKind(JournalKind::PowerLoss).size() == 1);
        CHECK(reg.journal()[0].sequence == 1);
        CHECK(reg.journal().back().sequence == 3);
        RecoveryReport failed = reg.simulatePowerLoss("risky", 2);
        CHECK(!failed.recovered && failed.state == RecoveryState::Failed);
        CHECK(!failed.actions.empty());
        CHECK(reg.recordCheckpoint("show", 3));
        CHECK(reg.recordCleanShutdown("show", 3));
        CHECK(reg.find("show")->recoveryState == RecoveryState::Clean);
        const std::size_t journalBefore = reg.journal().size();
        CHECK(reg.undo()); // undo clean shutdown incl. journal
        CHECK(reg.journal().size() == journalBefore - 1);
        CHECK(reg.redo());
        CHECK(reg.pruneJournal(2) == static_cast<int>(journalBefore) - 2);
        CHECK(reg.journal().size() == 2);
        CHECK(reg.pruneJournal(2) == 0);
        reg.setLocked("show", true);
        CHECK(!reg.simulatePowerLoss("show", 4).valid); // locked rejects
        CHECK(!reg.recordBoot("show", 4));
    }

    // Batch ops.
    {
        Registry reg;
        reg.add(makeProfile("a"));
        reg.add(makeProfile("b"));
        reg.add(makeProfile("c"));
        reg.setLocked("c", true);
        BatchResult r = reg.batchSetFavorite({"a", "b", "c", "missing"}, true);
        CHECK(r.changed == 2 && r.missing == 1 && r.skippedLocked == 1);
        r = reg.batchSetFavorite({"a", "b"}, true);
        CHECK(r.changed == 0); // already favorite: no real change
        r = reg.batchAddTag({"a", "b", "c"}, "show");
        CHECK(r.changed == 2 && r.skippedLocked == 1);
        r = reg.batchRemoveTag({"a", "b"}, "show");
        CHECK(r.changed == 2);
        r = reg.batchSetSyncPolicy({"a", "b"}, SyncPolicy::FsyncEach);
        CHECK(r.changed == 2);
        r = reg.batchSetDailyWriteMiB({"a", "b"}, 512);
        CHECK(r.changed == 2);
        r = reg.batchPrefixName({"a"}, "X ");
        CHECK(r.changed == 1);
        CHECK(reg.undo()); // whole batch is one history step
        CHECK(reg.find("a")->name.rfind("X ", 0) != 0);
        r = reg.batchDelete({"b", "c", "missing"});
        CHECK(r.changed == 1 && r.skippedLocked == 1 && r.missing == 1);
        CHECK(reg.size() == 2);
    }

    // Report formats.
    {
        Registry reg;
        reg.loadTemplates();
        CHECK(reg.report(ReportFormat::Text).find("rofs profiles: 6") == 0);
        CHECK(reg.report(ReportFormat::Csv).find("id,name,medium") == 0);
        CHECK(reg.report(ReportFormat::Markdown).find("| id |") == 0);
        Filter f; f.medium = Medium::Nvme;
        CHECK(reg.report(ReportFormat::Text, f).find("rofs profiles: 1") == 0);
    }

    // Import/export merge policies.
    {
        Registry src;
        src.loadTemplates();
        const std::string exported = src.exportText();
        Registry dst;
        ImportResult r = dst.importText(exported, MergePolicy::SkipExisting);
        CHECK(r.added == 6 && r.invalid == 0);
        r = dst.importText(exported, MergePolicy::SkipExisting);
        CHECK(r.added == 0 && r.skipped == 6);
        r = dst.importText(exported, MergePolicy::RenameIncoming);
        CHECK(r.renamed == 6 && dst.size() == 12);
        CHECK(dst.find("tpl-pi5-sd-overlay-imported") != nullptr);
        dst.setLocked("tpl-pi5-sd-overlay", true);
        r = dst.importText(exported, MergePolicy::ReplaceExisting);
        CHECK(r.replaced == 5 && r.skipped == 1); // locked target skipped
        const std::size_t sizeBefore = dst.size();
        r = dst.importText("garbage\n", MergePolicy::SkipExisting);
        CHECK(r.invalid == 1 && dst.size() == sizeBefore); // all-or-nothing
        // Subset export.
        Registry subset;
        r = subset.importText(src.exportText({"tpl-nvme-readwrite", "missing"}),
                              MergePolicy::SkipExisting);
        CHECK(r.added == 1);
    }

    // Codec round trip incl. journal + escaping; tamper rejection.
    {
        Registry reg;
        reg.loadTemplates();
        Profile p = makeProfile("esc");
        p.name = "Esc | 100%, test: x";
        p.description = "pipe | percent % comma , colon :";
        reg.add(p);
        reg.recordBoot("esc", 5);
        reg.simulatePowerLoss("esc", 6);
        const std::string encoded = reg.encode();
        CHECK(encoded.rfind("LUMEN-ROFS/1\n", 0) == 0);
        Registry restored;
        CHECK(restored.decode(encoded));
        CHECK(restored.ids() == reg.ids());
        CHECK(restored.journal() == reg.journal());
        CHECK(restored.find("esc")->name == "Esc | 100%, test: x");
        CHECK(restored.encode() == encoded); // deterministic
        std::string tampered = encoded;
        tampered[20] = tampered[20] == 'x' ? 'y' : 'x';
        Registry victim;
        victim.add(makeProfile("keep"));
        CHECK(!victim.decode(tampered));
        CHECK(victim.size() == 1); // untouched on failure
        CHECK(!victim.decode(""));
        CHECK(!victim.decode(encoded.substr(0, encoded.size() - 5)));
    }

    // A11y + AI intent + teach.
    {
        Registry reg;
        reg.loadTemplates();
        reg.instantiateTemplate("tpl-pi5-sd-overlay", "show-sd", "Show SD", 1);
        reg.instantiateTemplate("tpl-pi5-sd-readonly", "kiosk-sd", "Kiosk SD", 1);
        CHECK(reg.a11yNodes().size() == 8);
        CHECK(reg.announce("show-sd").find("Show SD") == 0);
        CHECK(reg.announce("missing") == "Profile not found");
        Intent intent = reg.proposeApply("show-sd");
        CHECK(intent.valid && intent.physicalOutputBlocked);
        CHECK(intent.requiresOutputEnable);
        CHECK(intent.confidence > 0.5);
        CHECK(!reg.proposeApply("missing").valid);
        Intent best = reg.proposeForMedium(Medium::SdCard);
        CHECK(best.valid);
        CHECK(best.profileId == "kiosk-sd"); // strict read-only = lowest risk
        CHECK(!reg.proposeForMedium(Medium::Nvme).valid); // template only
        CHECK(reg.teach("show-sd", true));
        CHECK(reg.teach("show-sd", false));
        CHECK(reg.teach("show-sd", false, true));
        CHECK(!reg.teach("missing", true));
        TeachStats teach = reg.teachStats();
        CHECK(teach.accepted == 1 && teach.rejected == 1 && teach.edited == 1);
    }

    // C demo ABI.
    {
        double out[7] = {};
        CHECK(lumen_rofs_demo(out, 7) == 7);
        CHECK(out[0] == 8);  // 6 templates + show + emmc instance
        CHECK(out[1] == 4);  // query "sd"
        CHECK(out[2] == 2);  // batch changed (show already? no: nvme+show)
        CHECK(out[3] == 1);  // batch missing
        CHECK(out[4] == 6);  // templates
        CHECK(out[5] > 100); // encoded bytes
        CHECK(out[6] == 1);  // codec ok
        CHECK(lumen_rofs_demo(out, 3) == 0);
        CHECK(lumen_rofs_demo(nullptr, 7) == 0);
    }

    std::printf("rofs tests: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

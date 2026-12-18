#include "lumen/updroll/updroll.hpp"
#include "lumen/updroll/updroll_c.h"

#include <cmath>
#include <iostream>
#include <string>

using namespace lumen::updroll;
static int failures = 0, checks = 0;
#define CHECK(cond) do { ++checks; if (!(cond)) { ++failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)

static Package pkg(std::string id, std::string version, double health = 0.9) {
    Package p;
    p.id = std::move(id);
    p.name = "Pkg " + p.id;
    p.version = std::move(version);
    p.description = "demo package";
    p.tags = {"pi", "stable"};
    p.sizeMiB = 512; p.minFreeMiB = 128;
    p.checksum = "0123456789abcdef";
    p.signatureVerified = true;
    p.healthScore = health;
    p.createdDay = 1; p.updatedDay = 1;
    return p;
}

int main() {
    // Names / parsing / versions.
    CHECK(slotName(Slot::A) == "A" && slotName(Slot::None) == "none");
    CHECK(parseSlot("b") == Slot::B && !parseSlot("c"));
    CHECK(otherSlot(Slot::A) == Slot::B && otherSlot(Slot::None) == Slot::None);
    CHECK(parseChannel("beta") == Channel::Beta && !parseChannel("nightly"));
    CHECK(parseState("quarantined") == State::Quarantined && !parseState("booted"));
    CHECK(parseSource("removable-media") == Source::RemovableMedia);
    CHECK(compareVersions("1.2.3", "1.2.3") == 0);
    CHECK(compareVersions("1.10.0", "1.9.9") == 1);
    CHECK(compareVersions("0.9.0", "1.0.0") == -1);
    CHECK(!compareVersions("1.02.0", "1.2.0"));
    CHECK(!validVersion("1.2") && validVersion("10.0.7"));
    CHECK(validChecksum("0123456789abcdef") && !validChecksum("0123456789ABCDEF"));
    CHECK(!validChecksum("abc"));

    // Validation taxonomy.
    CHECK(validPackage(pkg("ok-1", "1.0.0")));
    Package bad = pkg("Bad Id", "1.0");
    bad.sizeMiB = 0; bad.checksum = "zz"; bad.healthScore = 2.0;
    bad.bootAttempts = 1; bad.bootSuccesses = 2; bad.builtin = true;
    bad.state = State::Active; // no slot
    const auto issues = validatePackage(bad);
    CHECK(issues.size() >= 7);
    bool sawActive = false;
    for (const Issue& i : issues) if (i.code == IssueCode::ActiveWithoutSlot) sawActive = true;
    CHECK(sawActive);
    CHECK(issueCodeName(IssueCode::DuplicateSlot) == "duplicate-slot");
    Package dupSlotA = pkg("a1", "1.0.0"); dupSlotA.slot = Slot::A; dupSlotA.state = State::Active;
    Package dupSlotB = pkg("a2", "1.0.0"); dupSlotB.slot = Slot::A; dupSlotB.state = State::Previous;
    CHECK(validateSet({dupSlotA, dupSlotB}).size() == 1);
    Policy badPolicy; badPolicy.maxBootAttempts = 9; badPolicy.minHealthScore = -1;
    CHECK(validatePolicy(badPolicy).size() == 2);
    CHECK(policyPresets().size() == 4);
    CHECK(builtinTemplates().size() == 6);

    // Registry CRUD + guards.
    Registry reg;
    CHECK(reg.loadTemplates() == 6);
    CHECK(reg.loadTemplates() == 0);
    CHECK(reg.add(pkg("base", "1.0.0")));
    CHECK(!reg.add(pkg("base", "1.0.0")));            // duplicate id
    Package slotted = pkg("raw", "1.0.0");
    slotted.slot = Slot::A; slotted.state = State::Active;
    CHECK(!reg.add(slotted));                          // raw slot occupants refused
    CHECK(reg.rename("base", "Base | 100%"));
    CHECK(reg.duplicate("tpl-stable-pi", "copy-1"));
    CHECK(reg.find("copy-1") && !reg.find("copy-1")->isTemplate);
    CHECK(reg.setLocked("copy-1", true));
    CHECK(!reg.rename("copy-1", "Nope"));              // locked
    CHECK(!reg.remove("copy-1"));
    CHECK(reg.setLocked("copy-1", false));
    CHECK(reg.remove("copy-1"));
    CHECK(reg.addTag("base", "show") && !reg.addTag("base", "show"));
    CHECK(reg.removeTag("base", "show"));
    CHECK(reg.setHealthScore("base", 0.87654));
    CHECK(std::abs(reg.find("base")->healthScore - 0.877) < 1e-9);
    CHECK(reg.setHealthScore("base", 0.95));

    // A/B flow: install, stage, activate, boot marking, confirm.
    CHECK(reg.activeSlot() == Slot::None);
    CHECK(!reg.checkStage("base", 4096).eligible);    // no active yet
    CHECK(reg.installInitial("base", Slot::A, 1));
    CHECK(reg.activePackage() && reg.activePackage()->id == "base");
    CHECK(reg.activeConfirmed());
    CHECK(!reg.remove("base"));                        // slot occupant protected
    CHECK(reg.instantiateTemplate("tpl-stable-pi", "upd", "Update", "1.1.0", 2));
    CHECK(reg.checkStage("upd", 4096).eligible);
    CHECK(reg.checkStage("upd", 4096).targetSlot == Slot::B);
    CHECK(!reg.checkStage("upd", 100).eligible);       // free space
    CHECK(!reg.checkStage("tpl-beta-pi", 4096).eligible); // template
    CHECK(reg.stage("upd", 4096, 2));
    CHECK(reg.find("upd")->state == State::Staged && reg.find("upd")->slot == Slot::B);
    CHECK(reg.activateStaged(3));
    CHECK(reg.activeSlot() == Slot::B && reg.previousSlot() == Slot::A);
    CHECK(reg.previousPackage() && reg.previousPackage()->id == "base");
    CHECK(!reg.activeConfirmed());
    BootOutcome out = reg.markBootAttempt(3);
    CHECK(out.recorded && out.activeId == "upd");
    out = reg.markBootSuccess(3);
    CHECK(out.recorded && !out.confirmed);             // window = 2
    reg.markBootAttempt(4);
    out = reg.markBootSuccess(4);
    CHECK(out.confirmed && reg.activeConfirmed());
    CHECK(reg.find("upd")->bootAttempts == 2 && reg.find("upd")->bootSuccesses == 2);
    CHECK(!reg.markBootSuccess(4).recorded);           // no pending attempt

    // Rollback checks: downgrade blocked, unsigned blocked, recovery exempt.
    CHECK(reg.add(pkg("old", "0.5.0")));
    CHECK(!reg.checkStage("old", 4096).eligible);
    Package recovery = pkg("rec", "0.5.0"); recovery.channel = Channel::Recovery;
    CHECK(reg.add(recovery));
    CHECK(reg.checkStage("rec", 4096).eligible);
    Package unsignedPkg = pkg("unsig", "2.0.0"); unsignedPkg.signatureVerified = false;
    CHECK(reg.add(unsignedPkg));
    CHECK(!reg.checkStage("unsig", 4096).eligible);
    CHECK(reg.applyPolicyPreset("recovery"));
    CHECK(reg.checkStage("unsig", 4096).eligible);     // signature optional
    CHECK(reg.applyPolicyPreset("balanced"));
    CHECK(!reg.applyPolicyPreset("nope"));
    Package sick = pkg("sick", "2.0.0", 0.2);
    CHECK(reg.add(sick));
    CHECK(!reg.checkStage("sick", 4096).eligible);     // health floor

    // Failure marking -> rollback advised -> rollback quarantines failed.
    CHECK(reg.checkRollback().eligible);
    CHECK(reg.proposeRollback().valid && reg.proposeRollback().physicalOutputBlocked);
    for (int day = 5; day <= 7; ++day) {
        reg.markBootAttempt(day);
        out = reg.markBootFailure(day);
    }
    CHECK(out.consecutiveFailures == 3 && out.rollbackAdvised);
    CHECK(reg.rollback(8));
    CHECK(reg.activeSlot() == Slot::A && reg.previousSlot() == Slot::None);
    CHECK(reg.find("upd")->state == State::Quarantined && reg.find("upd")->slot == Slot::None);
    CHECK(reg.activeConfirmed() && reg.consecutiveFailures() == 0);
    CHECK(!reg.checkRollback().eligible);              // nothing to roll back to
    CHECK(!reg.rollback(9));

    // Staging evicts previous occupant (model A/B write-inactive semantics).
    CHECK(reg.instantiateTemplate("tpl-hotfix-pi", "fix", "Hotfix", "1.0.1", 9));
    CHECK(reg.stage("fix", 4096, 9));
    CHECK(reg.activateStaged(10));                     // B active, A previous(base)
    CHECK(reg.instantiateTemplate("tpl-show-pi", "show", "Show", "2.0.0", 11));
    CHECK(reg.stage("show", 8192, 11));                // writes A, evicts base
    CHECK(reg.find("base")->slot == Slot::None &&
          reg.find("base")->state == State::Available);
    CHECK(reg.previousSlot() == Slot::None);
    CHECK(reg.undo());                                 // undo staging
    CHECK(reg.find("base")->state == State::Previous);
    CHECK(reg.redo());
    CHECK(reg.find("show")->state == State::Staged);

    // Search / filter / sort / stats / batch / report.
    Filter f; f.query = "stable";
    CHECK(reg.search(f).size() >= 4);
    Filter bySlot; bySlot.slot = Slot::B;
    CHECK(reg.search(bySlot).size() == 1);
    Filter signedOnly; signedOnly.signedOnly = true;
    CHECK(reg.search(signedOnly).size() < reg.size());
    Filter sorted; sorted.sort = SortKey::Version; sorted.ascending = false;
    const auto byVersion = reg.search(sorted);
    CHECK(!byVersion.empty() && reg.find(byVersion.front())->version == "2.0.0");
    const Stats stats = reg.stats();
    CHECK(stats.templates == 6 && stats.activeId == "fix" && stats.quarantined == 1);
    CHECK(!reg.tags().empty() && !reg.channels().empty() && !reg.states().empty());
    const BatchResult batch = reg.batchSetFavorite({"fix", "base", "missing"}, true);
    CHECK(batch.changed == 2 && batch.missing == 1);
    CHECK(reg.batchAddTag({"fix", "missing"}, "pinned").changed == 1);
    CHECK(reg.batchRemoveTag({"fix"}, "pinned").changed == 1);
    CHECK(reg.batchPrefixName({"base"}, "★ ").changed == 1);
    const BatchResult del = reg.batchDelete({"fix", "sick", "missing"});
    CHECK(del.changed == 1 && del.skippedLocked == 1 && del.missing == 1); // fix slotted
    CHECK(reg.report(ReportFormat::Csv).find("id,name,version") == 0);
    CHECK(reg.report(ReportFormat::Markdown).find("| id |") == 0);
    CHECK(reg.report(ReportFormat::Text).find("active slot B") != std::string::npos);
    CHECK(reg.validateAll().empty());
    CHECK(reg.a11yNodes().size() == reg.size());
    CHECK(reg.announce("fix").find("Hotfix") != std::string::npos);
    CHECK(reg.announce("nope") == "Package not found");
    CHECK(reg.proposeStage("show", 8192).valid == false); // already staged
    CHECK(reg.teach("fix", true) && reg.teach("fix", false, true));
    CHECK(reg.teachStats().accepted == 1 && reg.teachStats().edited == 1);

    // Codec round-trip + tamper rejection.
    const std::string encoded = reg.encode();
    Registry restored;
    CHECK(restored.decode(encoded));
    CHECK(restored.ids() == reg.ids());
    CHECK(restored.activeSlot() == reg.activeSlot());
    CHECK(restored.previousSlot() == reg.previousSlot());
    CHECK(restored.policy() == reg.policy());
    CHECK(restored.report(ReportFormat::Csv) == reg.report(ReportFormat::Csv));
    std::string tampered = encoded;
    tampered[tampered.size() / 2] = tampered[tampered.size() / 2] == 'x' ? 'y' : 'x';
    Registry victim;
    CHECK(!victim.decode(tampered));
    CHECK(!victim.decode("garbage"));
    CHECK(victim.empty());

    // Import/export merge policies; import never installs into a slot.
    Registry other;
    const ImportResult imp = other.importText(reg.exportText(), MergePolicy::SkipExisting);
    CHECK(imp.added == static_cast<int>(reg.size()) && imp.invalid == 0);
    CHECK(other.activeSlot() == Slot::None);
    CHECK(other.find("fix")->state == State::Available && other.find("fix")->slot == Slot::None);
    const ImportResult again = other.importText(reg.exportText(), MergePolicy::SkipExisting);
    CHECK(again.added == 0 && again.skipped == static_cast<int>(reg.size()));
    const ImportResult renamed = other.importText(reg.exportText({"base"}),
                                                  MergePolicy::RenameIncoming);
    CHECK(renamed.renamed == 1 && other.find("base-2") != nullptr);
    const ImportResult replaced = other.importText(reg.exportText({"base"}),
                                                   MergePolicy::ReplaceExisting);
    CHECK(replaced.replaced == 1);
    CHECK(other.importText("junk", MergePolicy::SkipExisting).invalid == 1);

    // C demo surface.
    double values[7] = {};
    CHECK(lumen_updroll_demo(values, 7) == 7);
    CHECK(values[0] == 8 && values[1] == 6 && values[2] == 2 && values[3] == 1);
    CHECK(values[4] == 6 && values[5] > 0 && values[6] == 1);
    CHECK(lumen_updroll_demo(values, 3) == 0);
    CHECK(lumen_updroll_demo(nullptr, 7) == 0);

    std::cout << "updroll tests: " << (checks - failures) << "/" << checks << " passed\n";
    return failures ? 1 : 0;
}

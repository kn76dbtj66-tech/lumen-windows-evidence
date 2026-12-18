// M17.04 filedlg tests — deterministic, demo model only, no filesystem.
#include "lumen/filedlg/filedlg.hpp"
#include "lumen/filedlg/filedlg_c.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace lumen::filedlg;

static int failures = 0;
static int checks = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        ++checks;                                                       \
        if (!(cond)) {                                                  \
            ++failures;                                                 \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond);  \
        }                                                               \
    } while (0)

static DialogPreset preset(const std::string& id, DialogKind kind = DialogKind::OpenFile,
                           Platform platform = Platform::Windows) {
    DialogPreset p;
    p.id = id;
    p.name = "Preset " + id;
    p.kind = kind;
    p.platform = platform;
    p.title = "Choose file";
    p.initialDir = platform == Platform::Windows ? "C:/Demo/Shows" : "/home/demo/shows";
    p.overwritePrompt = kind == DialogKind::SaveFile;
    if (kind == DialogKind::SaveFile) p.defaultName = "show.lumen";
    if (kind != DialogKind::PickFolder)
        p.filters = {{"LUMEN show", {"lumen", "lshow"}}, {"All files", {"*"}}};
    return p;
}
static bool hasIssue(const std::vector<Issue>& v, IssueCode c) {
    for (const auto& i : v) if (i.code == c) return true;
    return false;
}

int main() {
    // ---- path normalization / validation ----
    CHECK(normalizePath("c:\\Demo\\.\\Shows\\..\\Gala\\show.LUMEN", Platform::Windows) ==
          std::optional<std::string>("C:/Demo/Gala/show.LUMEN"));
    CHECK(normalizePath("/home//demo/./shows/", Platform::Portable) ==
          std::optional<std::string>("/home/demo/shows"));
    CHECK(normalizePath("/", Platform::Portable) == std::optional<std::string>("/"));
    CHECK(normalizePath("C:/", Platform::Windows) == std::optional<std::string>("C:/"));
    CHECK(normalizePath("\\\\server\\share\\shows\\a.lumen", Platform::Windows) ==
          std::optional<std::string>("//server/share/shows/a.lumen"));
    CHECK(!normalizePath("/../etc/passwd", Platform::Portable));       // root escape
    CHECK(!normalizePath("C:/../secret", Platform::Windows));
    CHECK(!normalizePath("relative/path", Platform::Portable));
    CHECK(!normalizePath("C:relative", Platform::Windows));
    CHECK(!normalizePath("/home/demo\\shows", Platform::Portable));    // backslash
    CHECK(!normalizePath("C:/Demo/CON.txt", Platform::Windows));       // reserved
    CHECK(!normalizePath("C:/Demo/com1", Platform::Windows));
    CHECK(!normalizePath("C:/Demo/bad|name.lumen", Platform::Windows));
    CHECK(!normalizePath("C:/Demo/trail. /x", Platform::Windows));
    CHECK(normalizePath("/home/demo/CON.txt", Platform::Portable).has_value());
    CHECK(isReservedName("nul") && isReservedName("LPT9.dat") && !isReservedName("console"));
    CHECK(isAbsolutePath("D:/x", Platform::Windows));
    CHECK(!isAbsolutePath("/x", Platform::Windows));  // no drive/share root
    CHECK(!normalizePath("/x", Platform::Windows));
    CHECK(parentOf("C:/Demo/shows/a.lumen") == "C:/Demo/shows");
    CHECK(parentOf("C:/a.lumen") == "C:/");
    CHECK(parentOf("/a.lumen") == "/");
    CHECK(fileNameOf("/home/demo/a.lumen") == "a.lumen");
    CHECK(stemOf("/home/demo/a.tar.gz") == "a.tar");
    CHECK(extensionOf("/home/demo/A.LUMEN") == "lumen");
    CHECK(extensionOf("/home/demo/.hidden") == "");
    CHECK(joinPath("/home/demo", "a.lumen", Platform::Portable) ==
          std::optional<std::string>("/home/demo/a.lumen"));
    CHECK(!joinPath("/home/demo", "../a", Platform::Portable));
    FileFilter showFilter{"Show", {"lumen", "lshow"}};
    CHECK(matchesFilter("/x/a.LSHOW", showFilter));
    CHECK(!matchesFilter("/x/a.json", showFilter));
    CHECK(matchesFilter("/x/a.json", FileFilter{"All", {"*"}}));
    CHECK(ensureExtension("/x/gala", showFilter) == "/x/gala.lumen");
    CHECK(ensureExtension("/x/gala.lshow", showFilter) == "/x/gala.lshow");
    CHECK(ensureExtension("/x/gala.json", showFilter) == "/x/gala.json.lumen");

    // ---- validation taxonomy ----
    CHECK(validatePreset(preset("ok-1")).empty());
    {
        DialogPreset p = preset("Bad Id");
        CHECK(hasIssue(validatePreset(p), IssueCode::BadId));
        p = preset("ok-2"); p.initialDir = "C:\\Demo";
        CHECK(hasIssue(validatePreset(p), IssueCode::BadInitialDir));
        p = preset("ok-3"); p.defaultName = "x.lumen";
        CHECK(hasIssue(validatePreset(p), IssueCode::DefaultNameNotSave));
        p = preset("ok-4", DialogKind::PickFolder);
        p.filters = {{"F", {"lumen"}}};
        CHECK(hasIssue(validatePreset(p), IssueCode::FiltersOnFolder));
        p = preset("ok-5"); p.selectedFilter = 9;
        CHECK(hasIssue(validatePreset(p), IssueCode::BadSelectedFilter));
        p = preset("ok-6"); p.filters = {{"F", {"LUMEN", "lumen", "lumen"}}};
        auto v = validatePreset(p);
        CHECK(hasIssue(v, IssueCode::BadExtension));
        CHECK(hasIssue(v, IssueCode::DuplicateExtension));
        p = preset("ok-7"); p.overwritePrompt = true;
        CHECK(hasIssue(validatePreset(p), IssueCode::OverwriteNotSave));
        p = preset("ok-8"); p.builtin = true;
        CHECK(hasIssue(validatePreset(p), IssueCode::BuiltinNotTemplate));
    }

    // ---- registry, templates, recents ----
    Registry reg;
    reg.loadTemplates();
    CHECK(reg.size() == 6);
    CHECK(reg.recentSize() == 3);
    CHECK(reg.stats().templates == 6);
    CHECK(reg.stats().platformsCovered == 4);
    CHECK(reg.stats().saveDialogs == 2 && reg.stats().folderDialogs == 1);
    reg.loadTemplates();  // idempotent
    CHECK(reg.size() == 6 && reg.recentSize() == 3);
    CHECK(reg.instantiateTemplate("tpl-open-show", "my-open", "My Open", 5));
    CHECK(!reg.instantiateTemplate("tpl-open-show", "my-open", "Dup", 5));
    CHECK(!reg.add(preset("my-open")));
    CHECK(reg.add(preset("locked-1")));
    {
        Registry r2;
        DialogPreset locked = preset("locked-1");
        locked.locked = true;
        CHECK(r2.add(locked));
        CHECK(!r2.remove("locked-1"));
        auto b = r2.batchDelete({"locked-1", "missing"});
        CHECK(b.changed == 0 && b.skippedLocked == 1 && b.missing == 1);
    }
    CHECK(reg.recentPlaces(Platform::Windows, 10).size() == 1);
    CHECK(reg.recentPlaces(Platform::Windows, 10)[0].pinned);
    CHECK(!reg.removeRecent("recent-shows"));  // pinned
    CHECK(reg.touchRecent("recent-fixtures", 20));
    CHECK(reg.findRecent("recent-fixtures")->lastUsedDay == 20);
    CHECK(!reg.addRecent({"recent-dup", "Dup", "/home/demo/lumen/fixtures",
                          Platform::Portable, false, 1, 0}));
    {
        Registry r3;
        for (int i = 0; i < 5; ++i)
            CHECK(r3.addRecent({"place-" + std::to_string(i), "Place",
                                "/home/demo/p" + std::to_string(i), Platform::Portable,
                                i == 0, i, 0}));
        CHECK(r3.pruneRecents(2) == 3);
        CHECK(r3.recentSize() == 2);
        CHECK(r3.findRecent("place-0") != nullptr);  // pinned survives
        CHECK(r3.findRecent("place-4") != nullptr);  // most recent survives
    }

    // ---- simulated outcomes ----
    {
        auto ok = reg.simulate("my-open", {"c:\\Demo\\gala.lumen"}, 0);
        CHECK(ok.accepted && ok.paths.size() == 1 && ok.paths[0] == "C:/Demo/gala.lumen");
        CHECK(!reg.simulate("my-open", {}, 0).accepted);                    // cancel
        CHECK(!reg.simulate("my-open", {"C:/a.lumen", "C:/b.lumen"}, 0).accepted);
        CHECK(!reg.simulate("my-open", {"C:/a.json"}, 0).accepted);         // filter
        CHECK(reg.simulate("my-open", {"C:/a.json"}, 1).accepted);          // all files
        CHECK(!reg.simulate("my-open", {"C:/a.lumen"}, 9).accepted);
        CHECK(!reg.simulate("missing", {"C:/a.lumen"}, 0).accepted);
        CHECK(reg.instantiateTemplate("tpl-save-show", "my-save", "My Save", 6));
        auto saved = reg.simulate("my-save", {"C:/Demo/gala"}, 0);
        CHECK(saved.accepted && saved.paths[0] == "C:/Demo/gala.lumen");
        auto multi = reg.simulate("tpl-import-fixtures",
                                  {"/home/demo/a.lfix", "/home/demo/a.lfix",
                                   "/home/demo/b.json"}, 0);
        CHECK(multi.accepted && multi.paths.size() == 2);  // deduped
        auto folder = reg.simulate("tpl-pick-backup-folder", {"/home/demo/backup"}, 0);
        CHECK(folder.accepted && folder.paths[0] == "/home/demo/backup");
        DialogOutcome bad{true, {"relative/path.lumen"}, 0};
        CHECK(hasIssue(validateOutcome(*reg.find("my-open"), bad),
                       IssueCode::OutcomeBadPath));
        DialogOutcome cancelled{false, {"C:/a.lumen"}, 0};
        CHECK(hasIssue(validateOutcome(*reg.find("my-open"), cancelled),
                       IssueCode::OutcomeCancelledWithPaths));
    }

    // ---- search / filter / sort / batch ----
    {
        Filter f; f.query = "show";
        CHECK(reg.search(f).size() >= 4);
        f = Filter{}; f.kind = DialogKind::SaveFile;
        CHECK(reg.search(f).size() == 3);  // 2 templates + my-save
        f = Filter{}; f.platform = Platform::EmbeddedPi;
        CHECK(reg.search(f).size() == 1);
        f = Filter{}; f.extension = "CSV";
        CHECK(reg.search(f).size() == 1);
        f = Filter{}; f.templatesOnly = true; f.sort = SortKey::Name;
        auto sorted = reg.search(f);
        CHECK(sorted.size() == 6 && sorted[0].name <= sorted[1].name);
        auto b = reg.batchSetFavorite({"tpl-open-show", "my-open", "missing"}, true);
        CHECK(b.changed == 2 && b.missing == 1);
        b = reg.batchSetFavorite({"tpl-open-show"}, true);
        CHECK(b.changed == 0);  // already set
        b = reg.batchPrefixName({"my-open"}, "★ ");
        CHECK(b.changed == 1 && reg.find("my-open")->name.rfind("★ ", 0) == 0);
        CHECK(reg.undo());
        CHECK(reg.find("my-open")->name.rfind("★ ", 0) != 0);
        CHECK(reg.redo());
        CHECK(reg.find("my-open")->name.rfind("★ ", 0) == 0);
    }

    // ---- import/export, report, stats, a11y, AI ----
    {
        Registry other;
        CHECK(other.add(preset("imported-1")));
        auto incoming = other.exportPresets(false);
        auto r = reg.importPresets(incoming, MergePolicy::SkipExisting);
        CHECK(r.added == 1);
        r = reg.importPresets(incoming, MergePolicy::SkipExisting);
        CHECK(r.skipped == 1 && r.added == 0);
        r = reg.importPresets(incoming, MergePolicy::RenameIncoming);
        CHECK(r.renamed == 1 && reg.find("imported-1-2") != nullptr);
        std::vector<DialogPreset> invalid{preset("Bad Id")};
        std::size_t before = reg.size();
        r = reg.importPresets(invalid, MergePolicy::ReplaceExisting);
        CHECK(r.invalid == 1 && reg.size() == before);
        CHECK(reg.report(ReportFormat::Text).find("recent places") != std::string::npos);
        CHECK(reg.report(ReportFormat::Csv).rfind("id,name,kind", 0) == 0);
        CHECK(reg.report(ReportFormat::Markdown).find("| id |") == 0);
        CHECK(reg.stats().mostRecentPlaceId == "recent-fixtures");
        CHECK(reg.a11yTree().size() == 1 + reg.size() + reg.recentSize());
        auto proposal = reg.proposeDialog(DialogKind::SaveFile, Platform::Windows);
        CHECK(proposal.has_value() && proposal->physicalOutputBlocked &&
              proposal->requiresUserConfirm && proposal->confidence > 0.5);
        CHECK(!Registry().proposeDialog(DialogKind::OpenFile, Platform::Windows));
    }

    // ---- codec round-trip + tamper ----
    {
        std::string encoded = reg.encode();
        CHECK(encoded.rfind("LUMEN-FILEDLG/1\n", 0) == 0);
        Registry restored;
        CHECK(restored.decode(encoded));
        CHECK(restored.ids() == reg.ids());
        CHECK(restored.recentIds() == reg.recentIds());
        CHECK(restored.presets() == reg.presets());
        CHECK(restored.recents() == reg.recents());
        CHECK(restored.encode() == encoded);  // deterministic
        std::string tampered = encoded;
        tampered[20] = tampered[20] == 'a' ? 'b' : 'a';
        Registry victim;
        CHECK(!victim.decode(tampered));
        CHECK(victim.empty());
        CHECK(!victim.decode("LUMEN-FILEDLG/1\nchecksum|deadbeef\n"));
        CHECK(!victim.decode(""));
    }

    // ---- C demo ----
    {
        double out[7] = {};
        CHECK(lumen_filedlg_demo(out, 7) == 7);
        CHECK(out[0] == 8 && out[1] == 4 && out[2] == 2 && out[3] == 1 &&
              out[4] == 6 && out[5] > 100 && out[6] == 1);
        CHECK(lumen_filedlg_demo(out, 3) == 0);
        CHECK(lumen_filedlg_demo(nullptr, 7) == 0);
    }

    std::printf("filedlg: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

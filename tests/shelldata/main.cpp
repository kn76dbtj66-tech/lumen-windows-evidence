// S02.91 shelldata tests (model only). CHECK PASS n/n.
#include "lumen/shelldata/shelldata.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace lumen::shelldata;

static int g_total = 0, g_pass = 0;
#define CHECK(cond)                                                            \
    do {                                                                       \
        ++g_total;                                                             \
        if (cond) ++g_pass;                                                    \
        else std::printf("FAIL line %d: %s\n", __LINE__, #cond);               \
    } while (0)

static Preset make(const char* id, const char* name, Kind kind = Kind::Workspace) {
    Preset p;
    p.id = id; p.name = name; p.group = "Shows"; p.kind = kind;
    if (kind != Kind::Theme) p.panels = {"main", "inspector"};
    return p;
}
static bool has(const std::vector<std::string>& v, const std::string& s) {
    return std::find(v.begin(), v.end(), s) != v.end();
}
static Registry seed() {
    Registry r;
    r.loadTemplates();
    Preset show = make("show-main", "Show | Main, 100%");
    show.tags = {"live", "tour"};
    show.panels = {"playback", "masters", "cue-list", "stage-3d"};
    show.monitors = 2;
    show.description = "Main touring workspace";
    r.add(show);
    Preset locked = make("locked-ws", "Locked WS");
    locked.locked = true;
    r.add(locked);
    return r;
}

int main() {
    // Templates: Photon factory set.
    auto templates = builtinTemplates();
    CHECK(templates.size() == 7);
    bool allValid = true, allTemplate = true;
    for (const Preset& p : templates) {
        allValid = allValid && validPreset(p);
        allTemplate = allTemplate && p.isTemplate && p.builtin;
    }
    CHECK(allValid && allTemplate);
    Registry r = seed();
    CHECK(r.size() == 9);
    CHECK(r.loadTemplates() == 0); // idempotent: existing ids skipped
    const Preset* photon = r.find("theme-photon");
    CHECK(photon && photon->accent == "#22d3ee" && photon->background == "#111318" &&
          photon->radius == 4 && photon->favorite);
    CHECK(r.find("nope") == nullptr);
    CHECK(kindName(Kind::Layout) == "layout");
    CHECK(parseKind("THEME") == Kind::Theme && !parseKind("laser"));
    CHECK(validColor("#22d3ee") && validColor("#ABCDEF") && !validColor("22d3ee") &&
          !validColor("#22d3e") && !validColor("#22d3eg"));

    // Validation rejects.
    CHECK(!r.add(make("show-main", "Dup")));                 // duplicate id
    CHECK(!r.add(make("Bad Id!", "Bad")));                   // slug
    CHECK(!r.add(make("x1", "")));                           // empty name
    Preset bad = make("x2", "X");
    bad.scale = 3.5; CHECK(!r.add(bad));                     // scale range
    bad.scale = 1.2345; CHECK(!r.add(bad));                  // scale quantization
    bad.scale = std::nan(""); CHECK(!r.add(bad));            // non-finite
    bad.scale = 1.25; bad.accent = "cyan"; CHECK(!r.add(bad)); // color
    bad.accent = "#22d3ee"; bad.panels = {"a", "a"}; CHECK(!r.add(bad)); // dup panels
    bad.panels = {}; CHECK(!r.add(bad));                     // workspace needs panels
    Preset themeBad = make("x3", "T", Kind::Theme);
    themeBad.panels = {"main"}; CHECK(!r.add(themeBad));     // theme has no panels
    bad.panels = {"main"}; bad.tags = {"Live"}; CHECK(!r.add(bad)); // tag slug lowercase
    bad.tags = {"live", "live"}; CHECK(!r.add(bad));         // dup tags
    bad.tags = {}; bad.monitors = 9; CHECK(!r.add(bad));     // monitors range
    bad.monitors = 1; bad.radius = 17; CHECK(!r.add(bad));   // radius range
    CHECK(r.size() == 9);                                    // nothing slipped in

    // CRUD + locked safety + duplicate/instantiate.
    CHECK(r.rename("show-main", "Show Main Renamed"));
    CHECK(!r.rename("locked-ws", "Nope"));
    CHECK(!r.remove("locked-ws"));
    CHECK(r.duplicate("show-main", "show-copy"));
    CHECK(r.find("show-copy") && !r.find("show-copy")->builtin);
    CHECK(!r.duplicate("show-main", "show-copy"));
    CHECK(r.instantiateTemplate("layout-dual", "booth", "Booth Layout", 10));
    const Preset* booth = r.find("booth");
    CHECK(booth && !booth->isTemplate && !booth->builtin && booth->updatedDay == 10 &&
          booth->monitors == 2);
    CHECK(!r.instantiateTemplate("show-main", "booth2", "X", 1)); // not a template
    CHECK(!r.instantiateTemplate("layout-dual", "booth", "X", 1)); // dup id
    CHECK(r.remove("show-copy"));
    CHECK(!r.remove("show-copy"));

    // Single edits.
    CHECK(r.setFavorite("ws-live", true));
    CHECK(!r.setFavorite("locked-ws", true));
    CHECK(r.setScale("show-main", 1.5) && r.find("show-main")->scale == 1.5);
    CHECK(!r.setScale("show-main", 0.25));
    CHECK(r.setAccent("theme-light", "#0ea5e9"));
    CHECK(!r.setAccent("theme-light", "blue"));
    CHECK(r.addTag("show-main", "festival"));
    CHECK(!r.addTag("show-main", "festival"));
    CHECK(r.removeTag("show-main", "festival"));
    CHECK(!r.removeTag("show-main", "festival"));
    CHECK(r.setGroup("show-main", "Touring"));
    CHECK(r.setPanels("booth", {"main", "cue-list", "inspector"}));
    CHECK(r.movePanel("booth", 2, 0) && r.find("booth")->panels.front() == "inspector");
    CHECK(!r.movePanel("booth", 0, 9));
    CHECK(r.recordUse("show-main", 20) && r.find("show-main")->usageCount == 1 &&
          r.find("show-main")->updatedDay == 20);
    CHECK(r.setLocked("show-main", true));
    CHECK(!r.setFavorite("show-main", false)); // locked now
    CHECK(r.setLocked("show-main", false));    // unlock always allowed
    CHECK(r.move("booth", 0) && r.ids().front() == "booth");
    CHECK(!r.move("booth", 99));

    // Search / filter / sort.
    Filter f;
    f.query = "PHOTON";
    CHECK(r.search(f).size() == 3); // three Photon themes
    f = Filter{}; f.kind = Kind::Theme;
    CHECK(r.search(f).size() == 3);
    f = Filter{}; f.tag = "LIVE";
    CHECK(has(r.search(f), "show-main") && has(r.search(f), "ws-live"));
    f = Filter{}; f.group = "themes"; f.favoritesOnly = true;
    CHECK(r.search(f) == std::vector<std::string>{"theme-photon"});
    f = Filter{}; f.templatesOnly = true;
    CHECK(r.search(f).size() == 7);
    f = Filter{}; f.builtinOnly = true; f.minMonitors = 2;
    CHECK(r.search(f) == std::vector<std::string>{"layout-dual"});
    f = Filter{}; f.minPanels = 4;
    CHECK(has(r.search(f), "show-main") && !has(r.search(f), "theme-photon"));
    f = Filter{}; f.query = "stage-3d"; // panel id search
    CHECK(has(r.search(f), "show-main"));
    f = Filter{}; f.sort = SortKey::Name;
    auto byName = r.search(f);
    CHECK(std::is_sorted(byName.begin(), byName.end(),
          [&r](const std::string& a, const std::string& b) {
              return r.find(a)->name < r.find(b)->name;
          }));
    f = Filter{}; f.sort = SortKey::Usage; f.ascending = false;
    CHECK(r.search(f).front() == "show-main"); // only used preset
    f = Filter{}; f.sort = SortKey::Kind;
    CHECK(r.find(r.search(f).front())->kind == Kind::Workspace);
    CHECK(r.find(r.search(f).back())->kind == Kind::Theme);
    f = Filter{}; f.ascending = false;
    CHECK(r.search(f).front() == r.ids().back()); // reversed registry order
    CHECK(r.groups().size() >= 4);
    bool photonTag = false;
    for (auto& [tag, count] : r.tags()) if (tag == "photon") photonTag = count == 3;
    CHECK(photonTag);
    Stats s = r.stats();
    CHECK(s.total == r.size() && s.themes == 3 && s.templates == 7 &&
          s.mostUsedId == "show-main" && s.averageScale > 1.0);

    // Batch ops (locked skipped, missing counted, dup ids once).
    BatchResult b = r.batchSetFavorite({"ws-programmer", "locked-ws", "ghost", "ws-programmer"}, true);
    CHECK(b.changed == 1 && b.missing == 1 && b.skippedLocked == 1);
    b = r.batchAddTag({"ws-live", "ws-programmer"}, "booth");
    CHECK(b.changed == 2);
    b = r.batchAddTag({"ws-live"}, "booth");
    CHECK(b.changed == 0); // already present: no-op
    b = r.batchRemoveTag({"ws-live", "ws-programmer"}, "booth");
    CHECK(b.changed == 2);
    b = r.batchMoveGroup({"booth"}, "Booth");
    CHECK(b.changed == 1 && r.find("booth")->group == "Booth");
    b = r.batchPrefixName({"booth"}, "★ ");
    CHECK(b.changed == 1 && r.find("booth")->name.rfind("★ ", 0) == 0);
    CHECK(r.undo() && r.find("booth")->name.rfind("★ ", 0) != 0);
    CHECK(r.redo() && r.find("booth")->name.rfind("★ ", 0) == 0);
    b = r.batchDelete({"booth", "locked-ws", "ghost"});
    CHECK(b.changed == 1 && b.skippedLocked == 1 && b.missing == 1);
    CHECK(r.find("booth") == nullptr && r.find("locked-ws") != nullptr);

    // Report formats.
    const std::string text = r.report(ReportFormat::Text);
    CHECK(text.find("Shell presets:") == 0 && text.find("theme-photon") != std::string::npos);
    const std::string csv = r.report(ReportFormat::Csv);
    CHECK(csv.find("id,name,kind,group,") == 0);
    CHECK(csv.find("#22d3ee") != std::string::npos);
    Filter themes; themes.kind = Kind::Theme;
    const std::string md = r.report(ReportFormat::Markdown, themes);
    CHECK(md.find("| ID | Name |") == 0);
    CHECK(md.find("Photon Dark") != std::string::npos);
    CHECK(md.find("Show Main") == std::string::npos); // filter applied

    // Codec round-trip incl. escaped name characters.
    CHECK(r.rename("show-main", "Show | Main, 100%"));
    const std::string encoded = r.encode();
    Registry restored;
    CHECK(restored.decode(encoded));
    CHECK(restored.ids() == r.ids());
    CHECK(restored.find("show-main")->name == "Show | Main, 100%");
    CHECK(restored.find("show-main")->tags == r.find("show-main")->tags);
    CHECK(restored.find("locked-ws")->locked);
    CHECK(restored.encode() == encoded); // deterministic
    std::string tampered = encoded;
    tampered[tampered.find("Show")] = 'X';
    Registry victim = seed();
    const std::size_t victimSize = victim.size();
    CHECK(!victim.decode(tampered));            // checksum catches it
    CHECK(victim.size() == victimSize);         // all-or-nothing
    CHECK(!victim.decode("not a profile"));
    CHECK(!victim.decode(""));
    Registry empty;
    Registry empty2;
    CHECK(empty2.decode(empty.encode()) && empty2.empty());

    // Export subset + import merge policies.
    const std::string subset = r.exportText({"theme-photon", "show-main", "ghost", "theme-photon"});
    Registry target;
    ImportResult ir = target.importText(subset, MergePolicy::SkipExisting);
    CHECK(ir.added == 2 && ir.invalid == 0 && target.size() == 2);
    ir = target.importText(subset, MergePolicy::SkipExisting);
    CHECK(ir.added == 0 && ir.skipped == 2);
    CHECK(target.rename("show-main", "Local Edit"));
    ir = target.importText(subset, MergePolicy::ReplaceExisting);
    CHECK(ir.replaced == 2 && target.find("show-main")->name == "Show | Main, 100%");
    ir = target.importText(subset, MergePolicy::RenameIncoming);
    CHECK(ir.renamed == 2 && target.find("show-main-2") != nullptr &&
          target.find("theme-photon-2") != nullptr);
    ir = target.importText(subset, MergePolicy::RenameIncoming);
    CHECK(ir.renamed == 2 && target.find("show-main-3") != nullptr);
    CHECK(target.setLocked("theme-photon", true));
    ir = target.importText(subset, MergePolicy::ReplaceExisting);
    CHECK(ir.replaced == 1 && ir.skipped == 1); // locked target protected
    const std::size_t targetSize = target.size();
    ir = target.importText(tampered, MergePolicy::SkipExisting);
    CHECK(ir.invalid == 1 && ir.added == 0 && target.size() == targetSize);
    CHECK(target.undo()); // import was undoable (last successful merge)

    // A11y + AI intent + Teach.
    CHECK(r.a11yNodes().size() == r.size());
    CHECK(r.announce("theme-photon").find("Photon Dark") == 0);
    CHECK(r.announce("ghost") == "Preset not found");
    Intent intent = r.proposeApply("ws-live");
    CHECK(intent.valid && intent.physicalOutputBlocked && intent.requiresOutputEnable &&
          intent.confidence > 0.0);
    CHECK(!r.proposeApply("ghost").valid);
    r.teach(true); r.teach(false, true);
    TeachStats teach = r.teachStats();
    CHECK(teach.accepted == 1 && teach.rejected == 1 && teach.edited == 1);

    // Undo/redo basics on a fresh registry.
    Registry u;
    CHECK(!u.undo() && !u.redo());
    CHECK(u.loadTemplates() == 7 && u.canUndo());
    CHECK(u.undo() && u.empty() && u.canRedo());
    CHECK(u.redo() && u.size() == 7);

    std::printf("CHECK PASS %d/%d\n", g_pass, g_total);
    return g_pass == g_total ? 0 : 1;
}

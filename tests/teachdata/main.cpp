// S29.91 teachdata tests (model only, synthetic data). CHECK PASS n/n.
#include "lumen/teachdata/teachdata.hpp"
#include "lumen/teachdata/teachdata_c.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace lumen::teachdata;

static int g_total = 0, g_pass = 0;
#define CHECK(cond)                                                            \
    do {                                                                       \
        ++g_total;                                                             \
        if (cond) ++g_pass;                                                    \
        else std::printf("FAIL line %d: %s\n", __LINE__, #cond);               \
    } while (0)

static Example make(const char* id, const char* name) {
    Example e;
    e.id = id; e.name = name; e.session = "Session A";
    e.situation = Situation::Chorus;
    e.styleTags = {"pop"};
    e.palette = {"#22d3ee"};
    e.source = Source::UserTeach;
    return e;
}
static bool has(const std::vector<std::string>& v, const std::string& s) {
    return std::find(v.begin(), v.end(), s) != v.end();
}
static bool hasIssue(const std::vector<Issue>& v, IssueCode code) {
    for (const Issue& i : v) if (i.code == code) return true;
    return false;
}
static Registry seed() {
    Registry r;
    r.loadTemplates();
    Example chorus = make("teach-chorus-01", "Chorus | Teach, 100%");
    chorus.styleTags = {"pop", "chorus"};
    chorus.palette = {"#22d3ee", "#f472b6"};
    chorus.energy = 0.85; chorus.rating = 5;
    chorus.feedback = Feedback::Accepted;
    chorus.feedbackNote = "Approved";
    chorus.description = "Synthetic teach example";
    r.add(chorus);
    Example locked = make("locked-ex", "Locked Example");
    locked.session = "Session B";
    locked.situation = Situation::Verse;
    locked.rating = 2;
    locked.feedback = Feedback::Rejected;
    locked.feedbackNote = "Too dark";
    locked.locked = true;
    r.add(locked);
    return r;
}

// Perf bench (S29.91 depth pilot): synthetic registry, no real data.
// Run: <test-binary> --bench [N]  (default N=5000). Prints measured ms
// per operation; budgets are asserted by the caller/ledger evidence,
// not here, so a loaded CI host cannot flake the normal test run.
static int bench(int n) {
    Registry big;
    for (int i = 0; i < n; ++i) {
        Example e = make(("ex-" + std::to_string(i)).c_str(),
                         ("Example " + std::to_string(i)).c_str());
        e.session = "Session " + std::to_string(i % 25);
        e.situation = static_cast<Situation>(i % 10);
        e.styleTags = {"pop", "tag" + std::to_string(i % 40)};
        e.energy = (i % 100) / 100.0;
        e.rating = i % 6;
        e.feedback = i % 3 == 0 ? Feedback::Accepted : Feedback::None;
        if (e.feedback == Feedback::Accepted) e.feedbackNote = "ok";
        e.usageCount = i % 50;
        if (!big.add(e)) { std::printf("BENCH FAIL add %d\n", i); return 1; }
    }
    using Clock = std::chrono::steady_clock;
    auto ms = [](Clock::time_point a, Clock::time_point b) {
        return std::chrono::duration<double, std::milli>(b - a).count();
    };
    auto t0 = Clock::now();
    Filter f; f.query = "example 499"; f.sort = SortKey::Rating;
    f.ascending = false;
    std::size_t hits = 0;
    for (int k = 0; k < 20; ++k) hits += big.search(f).size();
    auto t1 = Clock::now();
    Filter all; all.sort = SortKey::Energy; all.ascending = false;
    std::size_t sorted = 0;
    for (int k = 0; k < 20; ++k) sorted += big.search(all).size();
    auto t2 = Clock::now();
    std::vector<std::string> ids = big.ids();
    BatchResult br = big.batchSetRating(ids, 4);
    auto t3 = Clock::now();
    std::string encoded = big.encode();
    auto t4 = Clock::now();
    Registry restored;
    bool okDecode = restored.decode(encoded);
    auto t5 = Clock::now();
    std::string csv = big.report(ReportFormat::Csv);
    auto t6 = Clock::now();
    Registry target;
    ImportResult imp = target.importText(encoded, MergePolicy::SkipExisting);
    auto t7 = Clock::now();
    Intent intent;
    for (int k = 0; k < 1000; ++k)
        intent = big.proposeForSituation(Situation::Chorus, 4);
    auto t8 = Clock::now();
    std::printf("BENCH teachdata N=%d search_query_sort x20 %.3f ms "
                "(%.3f ms/op, hits %zu)\n", n, ms(t0, t1), ms(t0, t1) / 20,
                hits);
    std::printf("BENCH teachdata N=%d search_sort_all x20 %.3f ms "
                "(%.3f ms/op, sorted %zu)\n", n, ms(t1, t2),
                ms(t1, t2) / 20, sorted);
    std::printf("BENCH teachdata N=%d batch_rating_all %.3f ms "
                "(changed %d)\n", n, ms(t2, t3), br.changed);
    std::printf("BENCH teachdata N=%d encode %.3f ms (%zu bytes)\n", n,
                ms(t3, t4), encoded.size());
    std::printf("BENCH teachdata N=%d decode %.3f ms (ok %d, size %zu)\n",
                n, ms(t4, t5), okDecode ? 1 : 0, restored.size());
    std::printf("BENCH teachdata N=%d report_csv %.3f ms (%zu bytes)\n", n,
                ms(t5, t6), csv.size());
    std::printf("BENCH teachdata N=%d import_skip %.3f ms (added %d)\n", n,
                ms(t6, t7), imp.added);
    std::printf("BENCH teachdata N=%d propose_situation x1000 %.3f ms "
                "(%.4f ms/op, valid %d)\n", n, ms(t7, t8),
                ms(t7, t8) / 1000, intent.valid ? 1 : 0);
    return (okDecode && imp.added == n && intent.valid) ? 0 : 1;
}

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--bench") == 0)
        return bench(argc > 2 ? std::atoi(argv[2]) : 5000);
    // Names / parsing round-trips.
    CHECK(situationName(Situation::PreChorus) == "pre-chorus");
    CHECK(parseSituation("drop") == Situation::Drop);
    CHECK(!parseSituation("Drop"));
    CHECK(!parseSituation(""));
    CHECK(feedbackName(Feedback::Edited) == "edited");
    CHECK(parseFeedback("accepted") == Feedback::Accepted);
    CHECK(!parseFeedback("ok"));
    CHECK(sourceName(Source::UserTeach) == "user-teach");
    CHECK(parseSource("synthetic") == Source::Synthetic);
    CHECK(!parseSource("external-dataset")); // provenance blocked by design
    CHECK(validColor("#22d3ee") && validColor("#ABCDEF"));
    CHECK(!validColor("22d3ee") && !validColor("#22d3e") && !validColor("#22d3eg"));

    // Templates: synthetic factory set.
    auto templates = builtinTemplates();
    CHECK(templates.size() == 6);
    bool allValid = true, allTemplate = true, allSynthetic = true;
    for (const Example& e : templates) {
        allValid = allValid && validExample(e);
        allTemplate = allTemplate && e.isTemplate && e.builtin;
        allSynthetic = allSynthetic && e.source == Source::Synthetic;
    }
    CHECK(allValid && allTemplate && allSynthetic);

    Registry r = seed();
    CHECK(r.size() == 8);
    CHECK(r.loadTemplates() == 0); // idempotent
    CHECK(r.find("tpl-chorus-pop") && r.find("tpl-chorus-pop")->favorite &&
          r.find("tpl-chorus-pop")->rating == 5);
    CHECK(r.find("nope") == nullptr);
    CHECK(r.validateAll().empty());

    // Validation taxonomy.
    Example bad = make("Bad ID!", "");
    bad.session = "";
    bad.styleTags = {"Pop", "pop", "pop"};
    bad.palette = {"red", "#22d3ee", "#22D3EE"};
    bad.energy = 1.5; bad.intensity = -0.1; bad.movement = 2.0;
    bad.confidence = std::nan("");
    bad.tempoBpm = 301; bad.rating = 6;
    bad.feedbackNote = "orphan note";
    bad.builtin = true; bad.isTemplate = false;
    bad.updatedDay = -1; bad.usageCount = -5;
    auto issues = validateExample(bad);
    CHECK(hasIssue(issues, IssueCode::BadId));
    CHECK(hasIssue(issues, IssueCode::BadName));
    CHECK(hasIssue(issues, IssueCode::BadSession));
    CHECK(hasIssue(issues, IssueCode::BadStyleTag));
    CHECK(hasIssue(issues, IssueCode::DuplicateStyleTag));
    CHECK(hasIssue(issues, IssueCode::BadPalette));
    CHECK(hasIssue(issues, IssueCode::DuplicatePalette));
    CHECK(hasIssue(issues, IssueCode::EnergyOutOfRange));
    CHECK(hasIssue(issues, IssueCode::IntensityOutOfRange));
    CHECK(hasIssue(issues, IssueCode::MovementOutOfRange));
    CHECK(hasIssue(issues, IssueCode::ConfidenceOutOfRange));
    CHECK(hasIssue(issues, IssueCode::TempoOutOfRange));
    CHECK(hasIssue(issues, IssueCode::RatingOutOfRange));
    CHECK(hasIssue(issues, IssueCode::FeedbackNoteWithoutFeedback));
    CHECK(hasIssue(issues, IssueCode::BuiltinNotTemplate));
    CHECK(hasIssue(issues, IssueCode::DayOutOfRange));
    CHECK(hasIssue(issues, IssueCode::UsageOutOfRange));
    CHECK(issueCodeName(IssueCode::DuplicateId) == "duplicate-id");
    Example emptyPalette = make("x1", "X");
    emptyPalette.palette.clear();
    CHECK(hasIssue(validateExample(emptyPalette), IssueCode::PaletteSize));
    Example manyTags = make("x2", "X");
    for (int i = 0; i < 17; ++i) manyTags.styleTags.push_back("tag" + std::to_string(i));
    CHECK(hasIssue(validateExample(manyTags), IssueCode::TooManyStyleTags));
    auto dupSet = validateSet({make("dup", "A"), make("dup", "B"), make("ok", "C")});
    CHECK(dupSet.size() == 1 && dupSet[0].first == "dup" &&
          hasIssue(dupSet[0].second, IssueCode::DuplicateId));

    // CRUD + locked safety + quantization.
    CHECK(!r.add(make("teach-chorus-01", "Duplicate")));
    CHECK(!r.add(bad));
    Example quant = make("quant-ex", "Quant");
    quant.energy = 0.12349;
    CHECK(r.add(quant));
    CHECK(r.find("quant-ex")->energy == 0.123);
    CHECK(r.remove("quant-ex"));
    CHECK(!r.remove("locked-ex"));
    CHECK(!r.rename("locked-ex", "New"));
    CHECK(!r.setRating("locked-ex", 5));
    CHECK(r.setLocked("locked-ex", false));
    CHECK(r.setRating("locked-ex", 3));
    CHECK(r.setLocked("locked-ex", true));
    CHECK(!r.setRating("teach-chorus-01", 6));
    CHECK(!r.setEnergy("teach-chorus-01", 1.2));
    CHECK(r.setEnergy("teach-chorus-01", 0.85)); // no-op ok
    CHECK(!r.setTemplate("tpl-chorus-pop", false)); // builtin must stay template
    CHECK(r.duplicate("teach-chorus-01", "teach-chorus-02"));
    CHECK(r.find("teach-chorus-02")->name == "Chorus | Teach, 100% copy");
    CHECK(!r.find("teach-chorus-02")->isTemplate);
    CHECK(r.remove("teach-chorus-02"));
    CHECK(r.addStyleTag("teach-chorus-01", "bright"));
    CHECK(r.addStyleTag("teach-chorus-01", "bright")); // no-op
    CHECK(!r.addStyleTag("teach-chorus-01", "Bad Tag"));
    CHECK(r.removeStyleTag("teach-chorus-01", "bright"));
    CHECK(!r.removeStyleTag("teach-chorus-01", "bright"));
    CHECK(!r.setFeedback("teach-chorus-01", Feedback::None, "orphan"));
    CHECK(r.setFeedback("teach-chorus-01", Feedback::Accepted, "Approved"));
    CHECK(r.recordUse("teach-chorus-01", 20));
    CHECK(r.find("teach-chorus-01")->usageCount == 1 &&
          r.find("teach-chorus-01")->updatedDay == 20);
    CHECK(!r.recordUse("locked-ex", 21));

    // Instantiate template: unrated, no feedback, editable.
    CHECK(r.instantiateTemplate("tpl-drop-edm", "teach-drop-01", "Drop Teach", 22));
    const Example* drop = r.find("teach-drop-01");
    CHECK(drop && !drop->isTemplate && !drop->builtin && drop->rating == 0 &&
          drop->feedback == Feedback::None && drop->updatedDay == 22);
    CHECK(!r.instantiateTemplate("teach-chorus-01", "x3", "X", 1)); // not a template
    CHECK(!r.instantiateTemplate("tpl-drop-edm", "teach-drop-01", "Dup", 1));
    CHECK(r.remove("teach-drop-01"));

    // Search / filter / sort.
    Filter q; q.query = "CHORUS";
    auto chorusHits = r.search(q);
    CHECK(has(chorusHits, "tpl-chorus-pop") && has(chorusHits, "teach-chorus-01"));
    Filter byTag; byTag.tag = "EDM";
    CHECK(r.search(byTag) == std::vector<std::string>{"tpl-drop-edm"});
    Filter bySession; bySession.session = "session b";
    CHECK(r.search(bySession) == std::vector<std::string>{"locked-ex"});
    Filter bySituation; bySituation.situation = Situation::Chorus;
    CHECK(r.search(bySituation).size() == 2);
    Filter byFeedback; byFeedback.feedback = Feedback::Rejected;
    CHECK(r.search(byFeedback) == std::vector<std::string>{"locked-ex"});
    Filter fav; fav.favoritesOnly = true;
    CHECK(r.search(fav) == std::vector<std::string>{"tpl-chorus-pop"});
    Filter tpl; tpl.templatesOnly = true;
    CHECK(r.search(tpl).size() == 6);
    Filter rated; rated.minRating = 5;
    CHECK(r.search(rated).size() == 3); // chorus tpl, drop tpl, teach-chorus-01
    Filter energy; energy.minEnergy = 0.9;
    CHECK(r.search(energy) == std::vector<std::string>{"tpl-drop-edm"});
    Filter sortRating; sortRating.sort = SortKey::Rating; sortRating.ascending = false;
    auto byRating = r.search(sortRating);
    CHECK(r.find(byRating.front())->rating == 5);
    CHECK(r.find(byRating.back())->rating == 3);
    Filter sortName; sortName.sort = SortKey::Name;
    auto byName = r.search(sortName);
    CHECK(byName.front() == "tpl-ballad-bridge");
    CHECK(r.sessions().size() == 3); // Factory Teach, Session A, Session B
    CHECK(has([&] { std::vector<std::string> v; for (auto& p : r.styleTags()) v.push_back(p.first); return v; }(), "chorus"));
    CHECK(r.situations().size() == 6);

    // Stats.
    Stats st = r.stats();
    CHECK(st.total == 8 && st.templates == 6 && st.favorites == 1);
    CHECK(st.rated == 8 && st.accepted == 7 && st.rejected == 1);
    CHECK(st.sessions == 3 && st.situationsCovered == 6);
    CHECK(st.mostUsedId == "teach-chorus-01");
    CHECK(st.bestRatedId == "tpl-chorus-pop"); // rating 5, confidence 0.8, id tie-break
    CHECK(st.averageEnergy > 0.0 && st.averageRating > 4.0);
    Registry empty;
    CHECK(empty.stats().total == 0 && empty.stats().mostUsedId.empty() &&
          empty.stats().bestRatedId.empty() && empty.stats().averageRating == 0.0);

    // Batch ops (locked-safe, real-change counting, dedup ids).
    BatchResult b1 = r.batchSetFavorite(
        {"tpl-verse-pop", "teach-chorus-01", "locked-ex", "missing", "tpl-verse-pop"}, true);
    CHECK(b1.changed == 2 && b1.missing == 1 && b1.skippedLocked == 1);
    BatchResult b2 = r.batchSetFavorite({"tpl-verse-pop"}, true);
    CHECK(b2.changed == 0); // already favorite
    BatchResult b3 = r.batchAddStyleTag({"teach-chorus-01", "locked-ex"}, "live");
    CHECK(b3.changed == 1 && b3.skippedLocked == 1);
    BatchResult b4 = r.batchRemoveStyleTag({"teach-chorus-01"}, "live");
    CHECK(b4.changed == 1);
    BatchResult b5 = r.batchAddStyleTag({"teach-chorus-01"}, "Bad Tag");
    CHECK(b5.changed == 0 && b5.missing == 1);
    BatchResult b6 = r.batchMoveSession({"teach-chorus-01"}, "Session C");
    CHECK(b6.changed == 1 && r.find("teach-chorus-01")->session == "Session C");
    CHECK(r.batchMoveSession({"teach-chorus-01"}, "Session A").changed == 1);
    BatchResult b7 = r.batchSetRating({"teach-chorus-01", "locked-ex"}, 4);
    CHECK(b7.changed == 1 && b7.skippedLocked == 1);
    CHECK(r.batchSetRating({"teach-chorus-01"}, 5).changed == 1);
    CHECK(r.batchSetRating({"teach-chorus-01"}, 9).missing == 1);
    BatchResult b8 = r.batchPrefixName({"teach-chorus-01"}, "★ ");
    CHECK(b8.changed == 1);
    CHECK(r.batchPrefixName({"teach-chorus-01"}, "★ ").changed == 0);
    CHECK(r.rename("teach-chorus-01", "Chorus | Teach, 100%"));
    BatchResult b9 = r.batchDelete({"locked-ex", "missing"});
    CHECK(b9.changed == 0 && b9.skippedLocked == 1 && b9.missing == 1);

    // Reports.
    std::string csv = r.report(ReportFormat::Csv);
    CHECK(csv.rfind("id,name,session,situation", 0) == 0);
    CHECK(csv.find("\"Chorus | Teach, 100%\"") != std::string::npos);
    std::string md = r.report(ReportFormat::Markdown);
    CHECK(md.find("Chorus \\| Teach, 100%") != std::string::npos);
    std::string text = r.report(ReportFormat::Text);
    CHECK(text.rfind("Teach/Director examples: 8", 0) == 0);
    Filter onlyChorus; onlyChorus.situation = Situation::Chorus;
    CHECK(r.report(ReportFormat::Text, onlyChorus).rfind("Teach/Director examples: 2", 0) == 0);

    // Codec round-trip + corruption rejection (all-or-nothing).
    std::string encoded = r.encode();
    CHECK(encoded.rfind("LUMEN-TEACHDATA/1\n", 0) == 0);
    CHECK(r.encode() == encoded); // deterministic
    Registry restored;
    CHECK(restored.decode(encoded));
    CHECK(restored.ids() == r.ids());
    CHECK(restored.report(ReportFormat::Csv) == csv);
    CHECK(restored.find("teach-chorus-01")->name == "Chorus | Teach, 100%");
    CHECK(!restored.canUndo());
    std::string corrupt = encoded;
    corrupt[20] = corrupt[20] == 'a' ? 'b' : 'a';
    Registry victim = seed();
    std::vector<std::string> victimIds = victim.ids();
    CHECK(!victim.decode(corrupt));
    CHECK(victim.ids() == victimIds); // untouched
    CHECK(!victim.decode(""));
    CHECK(!victim.decode("LUMEN-TEACHDATA/1\nchecksum=00000000\n"));
    Registry emptyRt;
    CHECK(emptyRt.decode(empty.encode()) && emptyRt.empty());

    // Import/export merge policies.
    std::string subset = r.exportText({"teach-chorus-01", "missing", "teach-chorus-01"});
    Registry target;
    ImportResult imp1 = target.importText(subset, MergePolicy::SkipExisting);
    CHECK(imp1.added == 1 && target.size() == 1);
    ImportResult imp2 = target.importText(subset, MergePolicy::SkipExisting);
    CHECK(imp2.added == 0 && imp2.skipped == 1);
    target.setRating("teach-chorus-01", 1);
    ImportResult imp3 = target.importText(subset, MergePolicy::ReplaceExisting);
    CHECK(imp3.replaced == 1 && target.find("teach-chorus-01")->rating == 5);
    ImportResult imp4 = target.importText(subset, MergePolicy::RenameIncoming);
    CHECK(imp4.renamed == 1 && target.find("teach-chorus-01-2") != nullptr);
    ImportResult imp5 = target.importText(subset, MergePolicy::RenameIncoming);
    CHECK(imp5.renamed == 1 && target.find("teach-chorus-01-3") != nullptr);
    target.setLocked("teach-chorus-01", true);
    ImportResult imp6 = target.importText(subset, MergePolicy::ReplaceExisting);
    CHECK(imp6.replaced == 0 && imp6.skipped == 1);
    ImportResult imp7 = target.importText("garbage\n", MergePolicy::SkipExisting);
    CHECK(imp7.invalid == 1 && target.size() == 3);
    CHECK(target.undo()); // undoes rename -3? history: last change was rename imp5... locked is later
    CHECK(target.find("teach-chorus-01") && !target.find("teach-chorus-01")->locked);

    // Undo/redo.
    Registry u = seed();
    CHECK(u.canUndo());
    std::size_t beforeSize = u.size();
    CHECK(u.add(make("undo-ex", "Undo")));
    CHECK(u.size() == beforeSize + 1);
    CHECK(u.undo() && u.size() == beforeSize && !u.find("undo-ex"));
    CHECK(u.canRedo());
    CHECK(u.redo() && u.find("undo-ex"));
    CHECK(u.undo());
    CHECK(u.add(make("undo-ex2", "Undo2"))); // new mutation clears redo
    CHECK(!u.canRedo());
    Registry fresh;
    CHECK(!fresh.undo() && !fresh.redo());
    // Reorder + undo.
    std::vector<std::string> origIds = u.ids();
    CHECK(u.move(origIds.back(), 0));
    CHECK(u.ids().front() == origIds.back());
    CHECK(u.undo() && u.ids() == origIds);
    CHECK(!u.move("missing", 0));
    CHECK(!u.move(origIds[0], 999));

    // A11y.
    auto nodes = r.a11yNodes();
    CHECK(nodes.size() == r.size());
    CHECK(nodes[0].role == "teach-template");
    CHECK(r.announce("teach-chorus-01").find("rating 5/5") != std::string::npos);
    CHECK(r.announce("missing") == "Teach example not found");

    // AI intent preview: always blocked physical output.
    Intent intent = r.proposeApply("teach-chorus-01");
    CHECK(intent.valid && intent.physicalOutputBlocked && intent.requiresOutputEnable);
    CHECK(intent.exampleId == "teach-chorus-01" && intent.confidence > 0.9);
    CHECK(intent.explanation.find("blocked") != std::string::npos);
    Intent rejected = r.proposeApply("locked-ex");
    CHECK(!rejected.valid && rejected.physicalOutputBlocked);
    Intent missing = r.proposeApply("missing");
    CHECK(!missing.valid && missing.physicalOutputBlocked && missing.confidence == 0.0);
    Intent forChorus = r.proposeForSituation(Situation::Chorus, 5);
    CHECK(forChorus.valid && forChorus.physicalOutputBlocked);
    Intent forVerse = r.proposeForSituation(Situation::Verse, 4);
    CHECK(forVerse.valid && forVerse.exampleId == "tpl-verse-pop"); // rejected locked-ex never proposed
    Intent none = r.proposeForSituation(Situation::Ambient, 0);
    CHECK(!none.valid && none.physicalOutputBlocked);

    // Teach feedback counters.
    Registry t = seed();
    CHECK(t.teach("teach-chorus-01", true));
    CHECK(t.teach("teach-chorus-01", false, true));
    CHECK(t.find("teach-chorus-01")->feedback == Feedback::Edited);
    CHECK(t.teachStats().accepted == 1 && t.teachStats().edited == 1 &&
          t.teachStats().rejected == 0);
    CHECK(!t.teach("locked-ex", true));
    CHECK(!t.teach("missing", true));
    CHECK(t.teachStats().accepted == 1);

    // AI hooks, all six, explicit (S29.91 depth pilot).
    {
        Registry ai = seed();
        // read: search + stats + examples are the AI read surface.
        Filter readFilter; readFilter.situation = Situation::Chorus;
        CHECK(ai.search(readFilter).size() == 2 && ai.stats().total == 8);
        // suggest: best for situation, rejected never proposed.
        Intent suggest = ai.proposeForSituation(Situation::Verse, 0);
        CHECK(suggest.valid && suggest.exampleId == "tpl-verse-pop");
        // preview: proposeApply, blocked, no mutation.
        int usageBefore = ai.find("teach-chorus-01")->usageCount;
        Intent preview = ai.proposeApply("teach-chorus-01");
        CHECK(preview.valid && preview.physicalOutputBlocked &&
              ai.find("teach-chorus-01")->usageCount == usageBefore);
        // apply: validated undoable intent, usage recorded, TX blocked.
        Intent applied = ai.applyIntent("teach-chorus-01", 30);
        CHECK(applied.valid && applied.physicalOutputBlocked &&
              applied.requiresOutputEnable);
        CHECK(ai.find("teach-chorus-01")->usageCount == usageBefore + 1 &&
              ai.find("teach-chorus-01")->updatedDay == 30);
        CHECK(applied.explanation.find("Applied validated undoable") !=
              std::string::npos);
        CHECK(ai.undo() &&
              ai.find("teach-chorus-01")->usageCount == usageBefore);
        CHECK(ai.redo() &&
              ai.find("teach-chorus-01")->usageCount == usageBefore + 1);
        // apply refusals mutate nothing: rejected, locked, missing, day.
        CHECK(!ai.applyIntent("locked-ex", 31).valid); // rejected + locked
        CHECK(ai.find("locked-ex")->usageCount == 0);
        Example lockedOk = make("locked-ok", "Locked Ok");
        lockedOk.feedback = Feedback::Accepted;
        lockedOk.feedbackNote = "ok";
        lockedOk.locked = true;
        CHECK(ai.add(lockedOk));
        Intent lockedApply = ai.applyIntent("locked-ok", 31);
        CHECK(!lockedApply.valid && lockedApply.physicalOutputBlocked &&
              lockedApply.explanation.find("locked") != std::string::npos);
        CHECK(ai.find("locked-ok")->usageCount == 0);
        CHECK(!ai.applyIntent("missing", 31).valid);
        int usageNow = ai.find("teach-chorus-01")->usageCount;
        CHECK(!ai.applyIntent("teach-chorus-01", -1).valid);
        CHECK(ai.find("teach-chorus-01")->usageCount == usageNow);
        // teach: accept/reject/edit counters (also covered above).
        CHECK(ai.teach("teach-chorus-01", true) &&
              ai.teachStats().accepted == 1);
        // explain: inputs + verdict + confidence + envelope + counters.
        std::string explain = ai.explainIntent("teach-chorus-01");
        CHECK(explain.find("rating 5/5") != std::string::npos);
        CHECK(explain.find("intent valid") != std::string::npos);
        CHECK(explain.find("confidence 1.000") != std::string::npos);
        CHECK(explain.find("physical output blocked") != std::string::npos);
        CHECK(explain.find("Teach counters accepted 1") != std::string::npos);
        CHECK(ai.explainIntent("locked-ex").find("intent invalid") !=
              std::string::npos);
        CHECK(ai.explainIntent("missing").find("not found") !=
              std::string::npos);
    }

    // C ABI demo.
    double out[7] = {0, 0, 0, 0, 0, 0, 0};
    CHECK(lumen_teachdata_demo(out, 7) == 7);
    CHECK(out[0] == 8 && out[1] == 2 && out[2] == 2 && out[3] == 1 && out[4] == 6);
    CHECK(out[5] > 0 && out[6] == 1.0);
    CHECK(lumen_teachdata_demo(nullptr, 7) == 0);
    CHECK(lumen_teachdata_demo(out, 6) == 0);
    CHECK(lumen_teachdata_demo(out, 0) == 0);

    std::printf("CHECK PASS %d/%d\n", g_pass, g_total);
    return g_pass == g_total ? 0 : 1;
}

// S30.91 copdata tests (local model only). CHECK PASS n/n.
#include "lumen/copdata/copdata.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

using namespace lumen::copdata;

static int g_total = 0, g_pass = 0;
#define CHECK(cond)                                                            \
    do {                                                                       \
        ++g_total;                                                             \
        if (cond) ++g_pass;                                                    \
        else std::printf("FAIL line %d: %s\n", __LINE__, #cond);               \
    } while (0)

static std::string rewrap(std::string payload) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "C|%08x\n", checksum(payload));
    return payload + buf;
}
static std::string payloadOf(const std::string& blob) {
    return blob.substr(0, blob.rfind("\nC|") + 1);
}
static std::string replaced(std::string s, const std::string& from,
                            const std::string& to) {
    std::size_t pos = s.find(from);
    if (pos != std::string::npos) s.replace(pos, from.size(), to);
    return s;
}

int main() {
    Registry reg = demoRegistry();
    const Entry* patch = reg.find("PATCH-BASICS");
    CHECK(reg.size() == 6 && patch && !reg.find("ghost"));
    CHECK(reg.validateAll().ok() && reg.validateAll().score() == 100);
    CHECK(validate(*patch).ok() && patch->actions.size() == 2 && patch->favorite);

    // Stats.
    const Stats st = reg.stats();
    CHECK(st.entries == 6 && st.articles == 3 && st.recipes == 3);
    CHECK(st.templates == 2 && st.favorites == 2 && st.locked == 1);
    CHECK(st.actions == 9 && st.presets == 7 && st.keywords == 18 && st.intents == 12);
    CHECK(st.confirmationActions == 6 && st.blockedActions == 9);
    CHECK(st.totalUsage == 2760 && st.totalHelpful == 460);
    CHECK(st.byTopic[static_cast<std::size_t>(Topic::Patch)] == 1);
    CHECK(st.byTopic[static_cast<std::size_t>(Topic::Safety)] == 1);
    CHECK(st.byTopic[static_cast<std::size_t>(Topic::Other)] == 0);
    CHECK(std::fabs(st.averageRating() - 260.0 / 60.0) < 1e-9);
    CHECK(Registry{}.stats().averageRating() == 0.0);

    // Names / parsing / ids / keywords / actions / presets / tokenize.
    for (std::size_t i = 0; i < kTopicCount; ++i) {
        auto t = static_cast<Topic>(i);
        CHECK(parseTopic(topicName(t)) == t);
    }
    CHECK(parseTopic("AI-COPILOT") == Topic::AiCopilot && !parseTopic("laser"));
    CHECK(parseEntryKind("Recipe") == EntryKind::Recipe && !parseEntryKind("video"));
    for (std::size_t i = 0; i < kActionKindCount; ++i) {
        auto k = static_cast<ActionKind>(i);
        CHECK(parseActionKind(actionKindName(k)) == k);
    }
    CHECK(parsePresetKind("Checklist") == PresetKind::Checklist && !parsePresetKind("x"));
    CHECK(entryKindName(EntryKind::Article) == "article");
    CHECK(issueName(Issue::PhysicalOutputNotBlocked) == "physical-output-not-blocked");
    CHECK(corruptionName(Corruption::ChecksumMismatch) == "checksum-mismatch");
    CHECK(severityName(Severity::Fatal) == "fatal");
    CHECK(validId("cue-1_a") && !validId("-x") && !validId("bad id") && !validId(""));
    CHECK(!validId(std::string(49, 'a')) && validId(std::string(48, 'a')));
    CHECK(validKeyword("dmx-512") && !validKeyword("bad kw") && !validKeyword(""));
    CHECK(hasKeyword(*patch, "PATCH") && !hasKeyword(*patch, "jazz"));
    CHECK(findAction(*patch, "EXPLAIN-PATCH") && !findAction(*patch, "ghost"));
    CHECK(findPreset(*patch, "concise-it") && !findPreset(*patch, "ghost"));
    CHECK(tokenize("Vai, alla CUE! 512") ==
          std::vector<std::string>({"vai", "alla", "cue", "512"}));
    CHECK(tokenize("  --  ").empty());

    // Keyword scoring: title5 + keyword4 + intent3 + id2 + topic1 = 15.
    CHECK(scoreEntry(*patch, "patch") == 15);
    CHECK(scoreEntry(*patch, "universo") == 4); // exact keyword only
    CHECK(scoreEntry(*patch, "zzz") == 0);
    CHECK(scoreEntry(*patch, "") == 0);

    // Validation taxonomy.
    Entry e = *patch;
    e.title.clear(); CHECK(validate(e).has(Issue::EmptyTitle));
    e = *patch; e.title = std::string(97, 'x');
    CHECK(validate(e).has(Issue::TitleTooLong));
    e = *patch; e.id = "bad id"; CHECK(validate(e).has(Issue::BadId));
    e = *patch; e.schemaVersion = 99;
    CHECK(validate(e).fatal() && validate(e).has(Issue::BadSchema));
    e = *patch; e.summary.clear(); CHECK(validate(e).has(Issue::EmptySummary));
    e = *patch; e.summary = std::string(513, 'x');
    CHECK(validate(e).has(Issue::SummaryTooLong));
    e = *patch; e.author = std::string(65, 'x');
    CHECK(validate(e).has(Issue::AuthorTooLong));
    e = *patch; e.locale = "fr"; CHECK(validate(e).has(Issue::BadLocale));
    e = *patch; e.title = std::string("a\x01") + "b";
    CHECK(validate(e).has(Issue::ControlChars));
    e = *patch; e.modifiedMin = e.createdMin - 1;
    CHECK(validate(e).has(Issue::TimeOrder));
    e = *patch; e.createdMin = -5; e.modifiedMin = -1;
    CHECK(validate(e).has(Issue::NegativeTime));
    e = *patch; e.difficulty = 6;
    CHECK(validate(e).has(Issue::DifficultyOutOfRange));
    e = *patch; e.ratingTenths = 51; CHECK(validate(e).has(Issue::RatingOutOfRange));
    e = *patch; e.helpfulVotes = -1; CHECK(validate(e).has(Issue::VotesOutOfRange));
    e = *patch; e.usageCount = 1000001;
    CHECK(validate(e).has(Issue::UsageOutOfRange));
    e = *reg.find("template-help"); e.usageCount = 5;
    CHECK(validate(e).ok() && validate(e).has(Issue::TemplateWithUsage) &&
          validate(e).score() == 97);
    e = *patch; e.keywords.assign(17, "t");
    CHECK(validate(e).has(Issue::TooManyKeywords));
    e = *patch; e.keywords.clear();
    CHECK(validate(e).ok() && validate(e).has(Issue::NoKeywords));
    e = *patch; e.keywords = {"bad kw"}; CHECK(validate(e).has(Issue::BadKeyword));
    e = *patch; e.keywords = {"Patch", "patch"};
    CHECK(validate(e).has(Issue::DuplicateKeyword));
    e = *patch; e.intents.assign(33, "x");
    CHECK(validate(e).has(Issue::TooManyIntents));
    e = *reg.find("cue-playback"); e.intents.clear();
    CHECK(validate(e).ok() && validate(e).has(Issue::NoIntents));
    e = *patch; e.intents = {""}; CHECK(validate(e).has(Issue::EmptyIntent));
    e = *patch; e.intents = {std::string(97, 'x')};
    CHECK(validate(e).has(Issue::IntentTooLong));
    e = *patch; e.intents = {"Vai", "vai"};
    CHECK(validate(e).has(Issue::DuplicateIntent));
    e = *patch; e.actions.assign(33, patch->actions[0]);
    CHECK(validate(e).has(Issue::TooManyActions));
    e = *reg.find("cue-playback"); e.actions.clear();
    CHECK(validate(e).ok() && validate(e).has(Issue::NoActions));
    e = *patch; e.actions.push_back(patch->actions[0]);
    CHECK(validate(e).has(Issue::DuplicateActionId));
    e = *patch; e.actions[0].id = "bad id";
    CHECK(validate(e).has(Issue::BadActionId));
    e = *patch; e.actions[0].target.clear();
    CHECK(validate(e).has(Issue::EmptyTarget));
    e = *patch; e.actions[0].target = std::string(65, 'x');
    CHECK(validate(e).has(Issue::TargetTooLong));
    e = *patch; e.actions[0].confidencePermille = 1001;
    CHECK(validate(e).has(Issue::ConfidenceOutOfRange));
    e = *patch; e.actions[0].confidencePermille = 100;
    CHECK(validate(e).ok() && validate(e).has(Issue::LowConfidenceAction));
    e = *patch; e.actions[0].physicalOutputBlocked = false;
    CHECK(validate(e).fatal() && validate(e).has(Issue::PhysicalOutputNotBlocked) &&
          !validate(e).ok());
    e = *reg.find("cue-playback"); e.actions[1].requiresConfirmation = false;
    CHECK(validate(e).has(Issue::UnsafeApplyIntent) && !validate(e).ok());
    e = *reg.find("cue-playback"); e.actions[1].undoable = false;
    CHECK(validate(e).has(Issue::UnsafeApplyIntent));
    e = *patch; e.presets.assign(65, patch->presets[0]);
    CHECK(validate(e).has(Issue::TooManyPresets));
    e = *patch; e.presets.push_back(patch->presets[0]);
    CHECK(validate(e).has(Issue::DuplicatePresetId));
    e = *patch; e.presets[0].id = "bad id";
    CHECK(validate(e).has(Issue::BadPresetId));
    e = *patch; e.presets[0].name.clear();
    CHECK(validate(e).has(Issue::EmptyPresetName));
    e = *patch; e.presets[0].name = std::string(65, 'x');
    CHECK(validate(e).has(Issue::PresetNameTooLong));
    e = *patch; e.presets[0].verbosity = 0;
    CHECK(validate(e).has(Issue::PresetVerbosityOutOfRange));
    e = *patch; e.presets[0].maxTokens = 8193;
    CHECK(validate(e).has(Issue::PresetTokensOutOfRange));

    // Registry add/remove, locked protection.
    Registry r2 = reg;
    CHECK(r2.add(*patch) == AddResult::DuplicateId);
    Entry bad = *patch; bad.id = "new-entry"; bad.title.clear();
    CHECK(r2.add(bad) == AddResult::Invalid && r2.size() == 6);
    Entry unsafe = *patch; unsafe.id = "unsafe-entry";
    unsafe.actions[0].physicalOutputBlocked = false;
    CHECK(r2.add(unsafe) == AddResult::Invalid && r2.size() == 6);
    Entry fresh = *patch; fresh.id = "new-entry"; fresh.favorite = false;
    CHECK(r2.add(fresh) == AddResult::Added && r2.size() == 7);
    CHECK(!r2.remove("safety-output")); // locked
    CHECK(!r2.remove("ghost"));
    CHECK(r2.remove("NEW-ENTRY") && r2.size() == 6);

    // Clone / instantiate / extract template.
    auto cloned = reg.clone("patch-basics", "patch-copy", "Patch Copy", 29200000);
    CHECK(cloned && cloned->usageCount == 840 && !cloned->locked &&
          cloned->createdMin == 29200000 && cloned->actions.size() == 2);
    CHECK(!reg.clone("ghost", "x1", "X", 1) &&
          !reg.clone("patch-basics", "bad id", "X", 1));
    CHECK(!reg.clone("patch-basics", "x1", "", 1) &&
          !reg.clone("patch-basics", "x1", "X", -1));
    auto inst = reg.instantiateTemplate("template-diagnosi", "diag-1", "Diagnosi 1",
                                        29200000);
    CHECK(inst && !inst->isTemplate && inst->usageCount == 0 &&
          inst->helpfulVotes == 0 && !inst->favorite);
    CHECK(!reg.instantiateTemplate("patch-basics", "x1", "X", 1)); // not template
    auto extr = reg.extractTemplate("cue-playback", "cue-template", "Cue Template",
                                    29200000);
    CHECK(extr && extr->isTemplate && extr->usageCount == 0 && !extr->locked);
    auto extrLocked = reg.extractTemplate("safety-output", "safety-t", "Safety T",
                                          29200000);
    CHECK(extrLocked && extrLocked->isTemplate && !extrLocked->locked);

    // Search / filter / sort.
    Query q; q.text = "patch";
    auto hits = reg.search(q);
    CHECK(hits.size() == 1 && hits[0].id == "patch-basics" && hits[0].score == 15);
    q = Query{}; q.text = "cue";
    hits = reg.search(q);
    CHECK(hits.size() == 1 && hits[0].id == "cue-playback" && hits[0].score == 16);
    q = Query{}; q.kind = EntryKind::Recipe;
    CHECK(reg.search(q).size() == 3);
    q = Query{}; q.topic = Topic::Safety;
    hits = reg.search(q);
    CHECK(hits.size() == 1 && hits[0].id == "safety-output");
    q = Query{}; q.locale = "EN";
    CHECK(reg.search(q).size() == 2);
    q = Query{}; q.keyword = "CUE";
    CHECK(reg.search(q).size() == 1);
    q = Query{}; q.favoritesOnly = true;
    CHECK(reg.search(q).size() == 2);
    q = Query{}; q.templatesOnly = true;
    CHECK(reg.search(q).size() == 2);
    q = Query{}; q.unlockedOnly = true;
    CHECK(reg.search(q).size() == 5);
    q = Query{}; q.confirmationOnly = true;
    CHECK(reg.search(q).size() == 4); // cue, fx, diagnosi, help
    q = Query{}; q.minRatingTenths = 45;
    CHECK(reg.search(q).size() == 2); // patch 46, safety 50
    q = Query{}; q.maxDifficulty = 1;
    CHECK(reg.search(q).size() == 2); // safety, template-help
    q = Query{}; q.text = "patch"; q.minScore = 16;
    CHECK(reg.search(q).empty());
    q = Query{}; q.sortBy = SortBy::Usage; // descending default
    hits = reg.search(q);
    CHECK(hits.size() == 6 && hits[0].id == "safety-output" &&
          hits[4].id == "template-diagnosi" && hits[5].id == "template-help"); // 0 tie
    q.ascending = true;
    hits = reg.search(q);
    CHECK(hits[0].id == "template-diagnosi" && hits[5].id == "safety-output");
    q = Query{}; q.sortBy = SortBy::Title; q.ascending = true;
    hits = reg.search(q);
    CHECK(hits[0].id == "template-help" && hits[5].id == "template-diagnosi");
    q = Query{}; q.sortBy = SortBy::Rating;
    CHECK(reg.search(q)[0].id == "safety-output");
    q = Query{}; q.sortBy = SortBy::Difficulty; q.ascending = true;
    CHECK(reg.search(q)[0].id == "safety-output"); // diff1 tie, id < template-help
    q = Query{}; q.sortBy = SortBy::Updated;
    CHECK(reg.search(q)[0].id == "template-help");
    CHECK(matchesQuery(*patch, Query{}));

    // Import merge policies.
    Registry r3 = reg;
    auto imp = r3.importEntries(demoImportEntries(), ConflictPolicy::Skip);
    CHECK(imp.added == 2 && imp.skipped == 0 && r3.size() == 8);
    CHECK(imp.finalIds.size() == 2 && imp.finalIds[0] == "programmer-color");
    imp = r3.importEntries(demoImportEntries(), ConflictPolicy::Skip);
    CHECK(imp.added == 0 && imp.skipped == 2 && r3.size() == 8);
    Entry renamedTitle = *patch; renamedTitle.title = "Patch rinominato";
    imp = r3.importEntries({renamedTitle}, ConflictPolicy::Replace);
    CHECK(imp.replaced == 1 && r3.find("patch-basics")->title == "Patch rinominato");
    Entry lockedAttack = *reg.find("safety-output");
    lockedAttack.title = "Manomesso"; lockedAttack.locked = false;
    imp = r3.importEntries({lockedAttack}, ConflictPolicy::Replace);
    CHECK(imp.replaced == 0 && imp.skipped == 1 &&
          r3.find("safety-output")->locked);
    imp = r3.importEntries({*patch}, ConflictPolicy::Rename);
    CHECK(imp.added == 1 && imp.renamed == 1 && imp.finalIds[0] == "patch-basics-2");
    imp = r3.importEntries({*patch}, ConflictPolicy::Rename);
    CHECK(imp.finalIds[0] == "patch-basics-3");
    Entry invalid = *patch; invalid.id = "bad-entry"; invalid.locale = "fr";
    imp = r3.importEntries({invalid}, ConflictPolicy::Skip);
    CHECK(imp.rejected == 1 && !r3.contains("bad-entry"));
    auto exported = reg.exportSelection({"cue-playback", "ghost", "CUE-PLAYBACK",
                                         "patch-basics"});
    CHECK(exported.size() == 2 && exported[0].id == "cue-playback");

    // Batch ops (locked protected).
    Registry r4 = reg;
    BatchReport br = r4.batchSetFavorite(
        {"cue-playback", "patch-basics", "safety-output", "ghost"}, true);
    CHECK(br.requested == 4 && br.changed == 1 && br.unchanged == 1 &&
          br.skippedLocked == 1 && br.notFound == 1);
    CHECK(r4.find("cue-playback")->favorite);
    br = r4.batchAddKeyword({"cue-playback", "safety-output", "ghost"}, "live");
    CHECK(br.changed == 1 && br.skippedLocked == 1 && br.notFound == 1 &&
          hasKeyword(*r4.find("cue-playback"), "live"));
    br = r4.batchAddKeyword({"cue-playback"}, "live");
    CHECK(br.unchanged == 1 && br.changed == 0);
    br = r4.batchAddKeyword({"cue-playback", "patch-basics"}, "bad kw");
    CHECK(br.invalid == 2 && br.changed == 0);
    br = r4.batchSetTopic({"cue-playback", "safety-output"}, Topic::Programmer);
    CHECK(br.changed == 1 && br.skippedLocked == 1 &&
          r4.find("cue-playback")->topic == Topic::Programmer);
    br = r4.batchSetTopic({"cue-playback"}, Topic::Programmer);
    CHECK(br.unchanged == 1);
    br = r4.batchRemove({"fx-sinus", "safety-output", "ghost"});
    CHECK(br.changed == 1 && br.skippedLocked == 1 && br.notFound == 1 &&
          r4.size() == 5 && r4.contains("safety-output"));

    // AI intent preview: explainable, never applied, output blocked.
    IntentPreview pv = reg.previewIntent("come faccio il patch");
    CHECK(pv.matched && !pv.applied && pv.physicalOutputBlocked);
    CHECK(pv.entryId == "patch-basics" && pv.actionId == "explain-patch");
    CHECK(pv.actionKind == ActionKind::Explain && pv.target == "patch-page");
    CHECK(pv.score == 26 && pv.confidencePermille == 664); // come5+faccio3+il3+patch15
    CHECK(!pv.requiresConfirmation && !pv.undoable);
    CHECK(pv.matchedIntent == "come faccio il patch");
    CHECK(!pv.reasons.empty() && !pv.explanation.empty());
    CHECK(std::find(pv.matchedKeywords.begin(), pv.matchedKeywords.end(), "patch") !=
          pv.matchedKeywords.end());
    pv = reg.previewIntent("vai alla prossima cue");
    CHECK(pv.matched && pv.entryId == "cue-playback" &&
          pv.actionId == "preview-cue" && pv.score == 25 &&
          pv.confidencePermille == 642);
    CHECK(pv.requiresConfirmation && pv.undoable && pv.physicalOutputBlocked &&
          !pv.applied);
    pv = reg.previewIntent("xyzzy plugh");
    CHECK(!pv.matched && pv.confidencePermille == 0 && pv.physicalOutputBlocked &&
          pv.requiresConfirmation && !pv.applied && pv.entryId.empty());
    pv = Registry{}.previewIntent("patch");
    CHECK(!pv.matched && pv.physicalOutputBlocked);

    // Codec round-trips + escaping.
    const std::string single = encodeEntry(*patch);
    CHECK(classify(single) == Corruption::Ok);
    auto dec = decodeEntry(single);
    CHECK(dec && *dec == *patch);
    CHECK(encodeEntry(*dec) == single); // deterministic
    const std::string bundle = encodeBundle(reg);
    CHECK(classify(bundle) == Corruption::Ok);
    auto decBundle = decodeBundle(bundle);
    CHECK(decBundle && *decBundle == reg.entries());
    CHECK(encodeBundle(*decBundle) == bundle);
    CHECK(!decodeEntry(bundle) && !decodeBundle(single));
    Entry esc = *patch;
    esc.id = "esc-entry";
    esc.title = "A|B\\C";
    esc.summary = "Pipe | e backslash \\ nel testo.";
    auto decEsc = decodeEntry(encodeEntry(esc));
    CHECK(decEsc && *decEsc == esc);
    CHECK(checksum("") == 2166136261u);

    // Corruption classification.
    CHECK(classify("") == Corruption::Empty);
    CHECK(classify(rewrap("XXXX\n")) == Corruption::BadMagic);
    CHECK(classify(rewrap("LCB9|0\n")) == Corruption::UnsupportedSchema);
    CHECK(classify(bundle.substr(0, bundle.size() - 5)) == Corruption::Truncated);
    CHECK(classify(rewrap(replaced(payloadOf(bundle), "LCB1|6", "LCB1|7"))) ==
          Corruption::Truncated);
    std::string flipped = bundle;
    flipped[10] = (flipped[10] == 'a' ? 'b' : 'a');
    CHECK(classify(flipped) == Corruption::ChecksumMismatch);
    CHECK(classify(rewrap("LCB1|1\nZ|foo\n")) == Corruption::MalformedLine);
    CHECK(classify(rewrap(replaced(payloadOf(single), "|0|0|1|", "|9|0|1|"))) ==
          Corruption::UnknownEnum);
    CHECK(classify(rewrap(replaced(payloadOf(single), "29000000", "abc"))) ==
          Corruption::BadNumber);
    CHECK(classify(rewrap(replaced(payloadOf(single), "|2|46|", "|9|46|"))) ==
          Corruption::OutOfRange);
    CHECK(classify(rewrap(replaced(payloadOf(single), "|0|0|1|", "|0|0|2|"))) ==
          Corruption::UnsupportedSchema);
    CHECK(classify(encodeBundle(std::vector<Entry>{*patch, *patch})) ==
          Corruption::DuplicateId);
    CHECK(classify(bundle + "extra\n") == Corruption::TrailingData);
    CHECK(!decodeBundle(flipped) && !decodeEntry(""));
    // Unsafe action (output not blocked) cannot round-trip through codec.
    Entry unsafeCodec = *patch;
    unsafeCodec.actions[0].physicalOutputBlocked = false;
    CHECK(classify(encodeEntry(unsafeCodec)) == Corruption::OutOfRange);

    std::printf("CHECK PASS %d/%d\n", g_pass, g_total);
    return g_pass == g_total ? 0 : 1;
}

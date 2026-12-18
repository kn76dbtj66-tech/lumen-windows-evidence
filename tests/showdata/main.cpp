// S03.91 showdata tests (model only). CHECK PASS n/n.
#include "lumen/showdata/showdata.hpp"

#include <cmath>
#include <cstdio>
#include <string>

using namespace lumen::showdata;

static int g_total = 0, g_pass = 0;
#define CHECK(cond)                                                            \
    do {                                                                       \
        ++g_total;                                                             \
        if (cond) ++g_pass;                                                    \
        else std::printf("FAIL line %d: %s\n", __LINE__, #cond);               \
    } while (0)

// Strip the checksum trailer, mutate the payload, re-wrap with a fresh one.
static std::string rewrap(std::string payload) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "C|%08x\n", checksum(payload));
    return payload + buf;
}
static std::string payloadOf(const std::string& blob) {
    std::size_t pos = blob.rfind("\nC|");
    return blob.substr(0, pos + 1);
}
static std::string replaced(std::string s, const std::string& from, const std::string& to) {
    std::size_t pos = s.find(from);
    if (pos != std::string::npos) s.replace(pos, from.size(), to);
    return s;
}

int main() {
    Registry reg = demoRegistry();
    const Profile* arena = reg.find("ARENA-ROCK");
    CHECK(reg.size() == 6 && arena && !reg.find("ghost"));
    CHECK(reg.validateAll().ok() && reg.validateAll().score() == 100);
    CHECK(validate(*arena).ok() && arena->presets.size() == 3 && arena->favorite);

    // Stats.
    const Stats st = reg.stats();
    CHECK(st.profiles == 6 && st.templates == 2 && st.favorites == 1 && st.locked == 1);
    CHECK(st.presets == 15 && st.tags == 14);
    CHECK(st.totalCues == 1140 && st.totalFixtures == 544);
    CHECK(st.byCategory[static_cast<std::size_t>(Category::Theatre)] == 2);
    CHECK(st.byCategory[static_cast<std::size_t>(Category::Broadcast)] == 0);
    CHECK(std::fabs(st.averageRating() - 257.0 / 60.0) < 1e-9);
    CHECK(Registry{}.stats().averageRating() == 0.0);

    // Names / parsing / ids / tags / presets.
    for (std::size_t i = 0; i < kCategoryCount; ++i) {
        auto c = static_cast<Category>(i);
        CHECK(parseCategory(categoryName(c)) == c);
    }
    CHECK(parseCategory("THEATRE") == Category::Theatre && !parseCategory("laser"));
    CHECK(parsePresetKind("Fx") == PresetKind::Fx && !parsePresetKind("smoke"));
    CHECK(presetKindName(PresetKind::Position) == "position");
    CHECK(issueName(Issue::DuplicateTag) == "duplicate-tag");
    CHECK(corruptionName(Corruption::ChecksumMismatch) == "checksum-mismatch");
    CHECK(severityName(Severity::Warning) == "warning");
    CHECK(validId("show-1_a") && !validId("-x") && !validId("bad id") && !validId(""));
    CHECK(!validId(std::string(49, 'a')) && validId(std::string(48, 'a')));
    CHECK(hasTag(*arena, "ROCK") && !hasTag(*arena, "jazz"));
    CHECK(findPreset(*arena, "COL-WARM") && !findPreset(*arena, "ghost"));

    // Validation taxonomy.
    Profile p = *arena;
    p.title.clear(); CHECK(validate(p).has(Issue::EmptyTitle));
    p = *arena; p.title = std::string(97, 'x'); CHECK(validate(p).has(Issue::TitleTooLong));
    p = *arena; p.id = "bad id"; CHECK(validate(p).has(Issue::BadId));
    p = *arena; p.schemaVersion = 99;
    CHECK(validate(p).fatal() && validate(p).has(Issue::BadSchema) && !validate(p).ok());
    p = *arena; p.author = std::string(65, 'x'); CHECK(validate(p).has(Issue::AuthorTooLong));
    p = *arena; p.venue = std::string(65, 'x'); CHECK(validate(p).has(Issue::VenueTooLong));
    p = *arena; p.title = std::string("a\x01") + "b"; CHECK(validate(p).has(Issue::ControlChars));
    p = *arena; p.modifiedMin = p.createdMin - 1; CHECK(validate(p).has(Issue::TimeOrder));
    p = *arena; p.createdMin = -5; p.modifiedMin = -1; CHECK(validate(p).has(Issue::NegativeTime));
    p = *arena; p.fixtureCount = 10001; CHECK(validate(p).has(Issue::FixturesOutOfRange));
    p = *arena; p.universeCount = 257; CHECK(validate(p).has(Issue::UniversesOutOfRange));
    p = *arena; p.cueCount = -1; CHECK(validate(p).has(Issue::CuesOutOfRange));
    p = *arena; p.sizeBytes = std::int64_t{1} << 31; CHECK(validate(p).has(Issue::SizeOutOfRange));
    p = *arena; p.ratingTenths = 51; CHECK(validate(p).has(Issue::RatingOutOfRange));
    p = *arena; p.tags.assign(17, "t"); CHECK(validate(p).has(Issue::TooManyTags));
    p = *arena; p.tags = {"bad tag"}; CHECK(validate(p).has(Issue::BadTag));
    p = *arena; p.tags = {"Rock", "rock"}; CHECK(validate(p).has(Issue::DuplicateTag));
    p = *arena; p.presets.clear();
    CHECK(validate(p).ok() && validate(p).has(Issue::NoPresets) && validate(p).score() == 97);
    p = *arena; p.presets.push_back(p.presets[0]); CHECK(validate(p).has(Issue::DuplicatePresetId));
    p = *arena; p.presets[0].id = "bad id"; CHECK(validate(p).has(Issue::BadPresetId));
    p = *arena; p.presets[0].name.clear(); CHECK(validate(p).has(Issue::EmptyPresetName));
    p = *arena; p.presets[0].name = std::string(65, 'x');
    CHECK(validate(p).has(Issue::PresetNameTooLong));
    p = *arena; p.presets[0].fixtureCount = 10001;
    CHECK(validate(p).has(Issue::PresetFixturesOutOfRange) && !validate(p).ok());
    p = *arena; p.presets[0].fixtureCount = 121; // > profile fixtures: warning only
    CHECK(validate(p).ok() && validate(p).has(Issue::PresetFixturesOutOfRange));
    p = *arena; p.presets[0].valueCount = -1; CHECK(validate(p).has(Issue::PresetValuesOutOfRange));
    p = *reg.find("template-club"); p.cueCount = 5;
    CHECK(validate(p).ok() && validate(p).has(Issue::TemplateWithCues));
    p = *arena; p.presets.assign(513, arena->presets[0]);
    CHECK(validate(p).has(Issue::TooManyPresets));

    // Registry add/remove, locked protection.
    Registry r2 = reg;
    CHECK(r2.add(*arena) == AddResult::DuplicateId);
    Profile bad = *arena; bad.id = "new-show"; bad.title.clear();
    CHECK(r2.add(bad) == AddResult::Invalid && r2.size() == 6);
    Profile fresh = *arena; fresh.id = "new-show"; fresh.locked = false;
    CHECK(r2.add(fresh) == AddResult::Added && r2.size() == 7);
    CHECK(!r2.remove("teatro-opera")); // locked
    CHECK(!r2.remove("ghost"));
    CHECK(r2.remove("NEW-SHOW") && r2.size() == 6);

    // Clone / template instantiate / extract.
    auto cloned = reg.clone("arena-rock", "arena-copy", "Arena Copy", 29200000);
    CHECK(cloned && cloned->cueCount == 340 && !cloned->locked &&
          cloned->createdMin == 29200000 && cloned->presets.size() == 3);
    CHECK(!reg.clone("ghost", "x1", "X", 1) && !reg.clone("arena-rock", "bad id", "X", 1));
    CHECK(!reg.clone("arena-rock", "x1", "", 1) && !reg.clone("arena-rock", "x1", "X", -1));
    auto inst = reg.instantiateTemplate("template-club", "club-2026", "Club 2026", 29200000);
    CHECK(inst && !inst->isTemplate && inst->cueCount == 0 && !inst->favorite &&
          inst->presets.size() == 4 && validate(*inst).ok());
    CHECK(!reg.instantiateTemplate("arena-rock", "x1", "X", 1)); // not a template
    auto extr = reg.extractTemplate("arena-rock", "template-arena", "Template Arena", 29200000);
    CHECK(extr && extr->isTemplate && extr->cueCount == 0 && extr->venue.empty() &&
          validate(*extr).ok());
    CHECK(!reg.extractTemplate("template-club", "x1", "X", 1)); // already a template

    // Search / filter / sort.
    Query q; q.text = "teatro";
    CHECK(reg.search(q) == std::vector<std::string>({"template-teatro", "teatro-opera"}));
    q = Query{}; q.text = "TOURING"; // tag match
    CHECK(reg.search(q) == std::vector<std::string>({"tour-festival", "arena-rock"}));
    q = Query{}; q.category = Category::Theatre; q.sortBy = SortBy::Title; q.ascending = true;
    CHECK(reg.search(q) == std::vector<std::string>({"teatro-opera", "template-teatro"}));
    q = Query{}; q.tag = "Template"; CHECK(reg.search(q).size() == 2);
    q = Query{}; q.favoritesOnly = true;
    CHECK(reg.search(q) == std::vector<std::string>({"arena-rock"}));
    q = Query{}; q.templatesOnly = true; CHECK(reg.search(q).size() == 2);
    q = Query{}; q.showsOnly = true; CHECK(reg.search(q).size() == 4);
    q = Query{}; q.unlockedOnly = true; CHECK(reg.search(q).size() == 5);
    q = Query{}; q.minFixtures = 100; CHECK(reg.search(q).size() == 2);
    q = Query{}; q.minRatingTenths = 45; CHECK(reg.search(q).size() == 2);
    q = Query{}; q.maxSizeBytes = 300000; CHECK(reg.search(q).size() == 2);
    q = Query{}; q.text = "no-such-show"; CHECK(reg.search(q).empty());
    q = Query{}; q.sortBy = SortBy::Fixtures; q.ascending = true;
    CHECK(reg.search(q).front() == "template-club" && reg.search(q).back() == "tour-festival");
    q = Query{}; q.sortBy = SortBy::Rating; // descending
    CHECK(reg.search(q).front() == "arena-rock" && reg.search(q).back() == "corporate-gala");
    q = Query{}; q.sortBy = SortBy::Title; q.ascending = true;
    CHECK(reg.search(q).front() == "arena-rock" && reg.search(q).back() == "template-teatro");
    q = Query{}; q.sortBy = SortBy::Size; q.ascending = true;
    CHECK(reg.search(q).front() == "template-teatro");
    q = Query{}; q.sortBy = SortBy::Cues; CHECK(reg.search(q).front() == "tour-festival");
    q = Query{}; q.sortBy = SortBy::Created; q.ascending = true;
    CHECK(reg.search(q).front() == "arena-rock");
    CHECK(matchesQuery(*arena, Query{}));
    {   // Deterministic id tie-break on equal sort keys.
        Registry ties;
        Profile a = *arena; a.id = "bbb"; a.locked = false;
        Profile b = *arena; b.id = "aaa"; b.locked = false;
        ties.add(a); ties.add(b);
        Query tq; tq.sortBy = SortBy::Rating;
        CHECK(ties.search(tq) == std::vector<std::string>({"aaa", "bbb"}));
    }

    // Import policies + export selection.
    Registry imp = reg;
    auto rep = imp.importProfiles(demoImportProfiles(), ConflictPolicy::Skip);
    CHECK(rep.added == 2 && rep.finalIds.size() == 2 && imp.size() == 8);
    CHECK(imp.find("club-night-live") && imp.find("broadcast-special"));
    Profile dup = *arena; dup.title = "Arena Changed"; dup.locked = false;
    rep = imp.importProfiles({dup}, ConflictPolicy::Skip);
    CHECK(rep.skipped == 1 && imp.find("arena-rock")->title == "Arena Rock Live");
    rep = imp.importProfiles({dup}, ConflictPolicy::Replace);
    CHECK(rep.replaced == 1 && imp.find("arena-rock")->title == "Arena Changed");
    Profile lockedDup = *reg.find("teatro-opera"); lockedDup.title = "Hacked"; lockedDup.locked = false;
    rep = imp.importProfiles({lockedDup}, ConflictPolicy::Replace);
    CHECK(rep.skipped == 1 && imp.find("teatro-opera")->title == "Teatro Opera 2026");
    rep = imp.importProfiles({dup}, ConflictPolicy::Rename);
    CHECK(rep.renamed == 1 && rep.finalIds[0] == "arena-rock-2" && imp.contains("arena-rock-2"));
    rep = imp.importProfiles({dup}, ConflictPolicy::Rename);
    CHECK(rep.finalIds[0] == "arena-rock-3");
    Profile invalid = dup; invalid.id = "broken"; invalid.ratingTenths = 99;
    rep = imp.importProfiles({invalid}, ConflictPolicy::Skip);
    CHECK(rep.rejected == 1 && !imp.contains("broken"));
    {   // Rename truncates a max-length id to fit the suffix.
        Registry longReg;
        Profile lp = *arena; lp.id = std::string(48, 'a'); lp.locked = false;
        longReg.add(lp);
        auto lr = longReg.importProfiles({lp}, ConflictPolicy::Rename);
        CHECK(lr.renamed == 1 && lr.finalIds[0].size() == 48 &&
              lr.finalIds[0].substr(46) == "-2");
    }
    auto sel = reg.exportSelection({"tour-festival", "ARENA-ROCK", "arena-rock", "ghost"});
    CHECK(sel.size() == 2 && sel[0].id == "tour-festival" && sel[1].id == "arena-rock");

    // Codec round-trips.
    const std::string single = encodeProfile(*arena);
    CHECK(classify(single) == Corruption::Ok);
    auto back = decodeProfile(single);
    CHECK(back && *back == *arena);
    const std::string bundle = encodeBundle(reg);
    CHECK(classify(bundle) == Corruption::Ok);
    auto bundleBack = decodeBundle(bundle);
    CHECK(bundleBack && *bundleBack == reg.profiles());
    CHECK(!decodeProfile(bundle) && !decodeBundle(single)); // header kind enforced
    auto emptyBundle = decodeBundle(encodeBundle(std::vector<Profile>{}));
    CHECK(emptyBundle && emptyBundle->empty());
    Profile esc = *arena; esc.id = "esc-show"; esc.title = "A|B\\C"; esc.author = "X|Y";
    esc.presets[0].name = "P|1\\2";
    auto escBack = decodeProfile(encodeProfile(esc));
    CHECK(escBack && *escBack == esc);
    CHECK(encodeProfile(*arena) == single); // deterministic
    CHECK(checksum("") == 2166136261u);

    // Corruption classification.
    CHECK(classify("") == Corruption::Empty);
    CHECK(classify("hello\n") == Corruption::BadMagic);
    CHECK(classify(replaced(single, "LSF1", "LSF9")) == Corruption::UnsupportedSchema);
    CHECK(classify("LSF1\n") == Corruption::Truncated);
    CHECK(classify(payloadOf(single)) == Corruption::Truncated);
    CHECK(classify(replaced(single, "Arena", "ArenX")) == Corruption::ChecksumMismatch);
    CHECK(classify(single + "X|1\n") == Corruption::TrailingData);
    CHECK(!decodeProfile(replaced(single, "Arena", "ArenX")));
    std::string payload = payloadOf(single);
    CHECK(classify(rewrap(payload + "Z|foo\n")) == Corruption::MalformedLine);
    CHECK(classify(rewrap(replaced(payload, "concert", "laserxx"))) == Corruption::UnknownEnum);
    CHECK(classify(rewrap(replaced(payload, "|120|8|340|", "|abc|8|340|"))) ==
          Corruption::BadNumber);
    CHECK(classify(rewrap(replaced(payload, "|48|1|0|0", "|99|1|0|0"))) ==
          Corruption::OutOfRange);
    CHECK(classify(rewrap(replaced(payload, "|1|29000000|", "|9|29000000|"))) ==
          Corruption::UnsupportedSchema);
    CHECK(classify(encodeBundle({*arena, *arena})) == Corruption::DuplicateId);
    CHECK(!decodeBundle(encodeBundle({*arena, *arena})));
    // Tag/preset line before any profile, and a second profile in LSF1.
    CHECK(classify(rewrap("LSF1\nT|rock\n")) == Corruption::MalformedLine);
    std::string twoProfiles = "LSF1\n" + payload.substr(5) +
        replaced(payload.substr(5), "arena-rock", "arena-copy");
    CHECK(classify(rewrap(twoProfiles)) == Corruption::MalformedLine);
    // Bad escape.
    CHECK(classify(rewrap(replaced(payload, "Arena Rock Live", "Arena \\q Live"))) ==
          Corruption::MalformedLine);

    std::printf("CHECK PASS %d/%d\n", g_pass, g_total);
    return g_pass == g_total ? 0 : 1;
}

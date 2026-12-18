// showdiff tests (M12.05): self-contained CHECK counter, prints PASS n/n.
#include "lumen/showdiff/showdiff.hpp"
#include "lumen/showdiff/showdiff_c.h"

#include <cstdio>
#include <string>

using namespace lumen::showdiff;
static int checks = 0, failures = 0;
#define CHECK(cond) do { ++checks; if (!(cond)) { ++failures; \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); } } while (0)

static ShowDocument mustParse(const std::string& text) {
    auto r = parseShow(text);
    CHECK(r.ok());
    return r.ok() ? *r.value : ShowDocument{};
}

static const char* kBase = R"({
  "name":"Tour","activeSequenceId":1,
  "profiles":[{"id":10,"name":"Wash"}],
  "fixtures":[{"id":1,"name":"Front","profileId":10,"address":1},
              {"id":2,"name":"Back","profileId":10,"address":17}],
  "presets":[{"id":1,"type":"COLOR","name":"Red","values":{"1":255}}],
  "cues":[{"id":1,"name":"Intro","fade":3,"presetId":1}],
  "sequences":[{"id":1,"name":"Main"}],
  "executors":[{"id":1,"name":"Exec 1","sequenceId":1}],
  "stageObjects":[{"id":1,"name":"Truss","fixtureId":1,"x":0}]
})";
// Ours: rename fixture 1, cue fade 3->5, move truss x 0->2.
static const char* kOurs = R"({
  "name":"Tour","activeSequenceId":1,
  "profiles":[{"id":10,"name":"Wash"}],
  "fixtures":[{"id":1,"name":"Front L","profileId":10,"address":1},
              {"id":2,"name":"Back","profileId":10,"address":17}],
  "presets":[{"id":1,"type":"COLOR","name":"Red","values":{"1":255}}],
  "cues":[{"id":1,"name":"Intro","fade":5,"presetId":1}],
  "sequences":[{"id":1,"name":"Main"}],
  "executors":[{"id":1,"name":"Exec 1","sequenceId":1}],
  "stageObjects":[{"id":1,"name":"Truss","fixtureId":1,"x":2}]
})";
// Theirs: fixture 1 address 1->33, cue fade 3->8 (conflict), add fixture 3,
// delete the truss (delete-vs-modify vs ours).
static const char* kTheirs = R"({
  "name":"Tour","activeSequenceId":1,
  "profiles":[{"id":10,"name":"Wash"}],
  "fixtures":[{"id":1,"name":"Front","profileId":10,"address":33},
              {"id":2,"name":"Back","profileId":10,"address":17},
              {"id":3,"name":"Side","profileId":10,"address":49}],
  "presets":[{"id":1,"type":"COLOR","name":"Red","values":{"1":255}}],
  "cues":[{"id":1,"name":"Intro","fade":8,"presetId":1}],
  "sequences":[{"id":1,"name":"Main"}],
  "executors":[{"id":1,"name":"Exec 1","sequenceId":1}],
  "stageObjects":[]
})";

int main() {
    // ---- JSON parser/serializer
    auto j = parseJson(R"({"b":1,"a":[true,null,"xé",-2.5e2]})");
    CHECK(j.ok());
    CHECK(j.value->dump() == R"({"a":[true,null,"xé",-250],"b":1})");
    CHECK(parseJson(R"({"a":1,"a":2})").error.code == ErrorCode::Parse);
    CHECK(parseJson("[1,]").error.code == ErrorCode::Parse);
    CHECK(parseJson("{} garbage").error.code == ErrorCode::Parse);
    CHECK(parseJson("\"\\ud83d\\ude00\"").value->asString() == "\xF0\x9F\x98\x80");
    CHECK(parseJson("\"\\ud83d\"").error.code == ErrorCode::Parse);
    std::string deep(200, '[');
    CHECK(parseJson(deep).error.code == ErrorCode::TooDeep);
    CHECK(parseJson(std::string(kMaxInputBytes + 1, ' ')).error.code ==
          ErrorCode::TooLarge);
    auto eq1 = parseJson(R"({"a":1,"b":2})"), eq2 = parseJson(R"({"b":2,"a":1})");
    CHECK(*eq1.value == *eq2.value); // object order-insensitive

    // ---- parse model: envelope, preset identity, settings, unknown section
    ShowDocument base = mustParse(kBase);
    CHECK(base.name() == "Tour");
    CHECK(base.entityCount() == 8);
    CHECK(base.find("presets", "COLOR#1") != nullptr);
    CHECK(base.find("fixtures", "1")->label() == "Front");
    ShowDocument env = mustParse(
        std::string(R"({"format":"lumen","version":1,"checksum":"x","payload":)") +
        kBase + "}");
    CHECK(env == base);
    ShowDocument unknown = mustParse(
        R"({"name":"X","customThings":[{"id":"a","v":1}],"stage":{"w":10}})");
    CHECK(unknown.find("customThings", "a") != nullptr);
    CHECK(unknown.settings.count("stage") == 1);
    CHECK(parseShow(R"({"fixtures":[{"name":"no id"}]})").error.code ==
          ErrorCode::InvalidDocument);
    CHECK(parseShow("[1]").error.code == ErrorCode::InvalidDocument);
    // Canonical round-trip is stable.
    CHECK(mustParse(serializeShow(base)) == base);
    CHECK(serializeShow(mustParse(serializeShow(base))) == serializeShow(base));

    // ---- validation
    CHECK(validateShow(base).ok());
    ShowDocument dup = mustParse(
        R"({"fixtures":[{"id":1},{"id":1}],"executors":[{"id":1,"sequenceId":9}]})");
    auto dupReport = validateShow(dup);
    CHECK(dupReport.issues.size() == 1); // dup only; sequences absent, non-strict
    CHECK(dupReport.issues[0].kind == ValidationIssue::Kind::DuplicateId);
    CHECK(validateShow(dup, true).issues.size() == 2); // + dangling strict
    ShowDocument dangling = mustParse(
        R"({"fixtures":[{"id":1,"profileId":77}],"profiles":[{"id":10}],
            "presets":[{"id":1,"type":"COLOR","values":{"9":1}}]})");
    auto dReport = validateShow(dangling);
    CHECK(dReport.issues.size() == 2);
    CHECK(dReport.issues[0].kind == ValidationIssue::Kind::DanglingReference);

    // ---- diff
    ShowDocument ours = mustParse(kOurs), theirs = mustParse(kTheirs);
    auto diff = diffShows(base, theirs);
    CHECK(diff.ok());
    CHECK(diff.value->stats.added == 1);    // fixture 3
    CHECK(diff.value->stats.removed == 1);  // truss
    CHECK(diff.value->stats.changed == 2);  // fixture 1 address, cue fade
    CHECK(diff.value->stats.fieldChanges == 2);
    CHECK(diff.value->stats.unchanged == 5);
    bool sawAddress = false;
    for (const DiffEntry& e : diff.value->entries)
        if (e.section == "fixtures" && e.id == "1")
            sawAddress = e.fieldChanges.size() == 1 &&
                         e.fieldChanges[0].field == "address" &&
                         e.fieldChanges[0].oldValue->asNumber() == 1 &&
                         e.fieldChanges[0].newValue->asNumber() == 33;
    CHECK(sawAddress);
    // Deterministic ordering: (section,id) sorted, settings first-class.
    ShowDocument renamed = mustParse(R"({"name":"Other"})");
    auto sdiff = diffShows(mustParse(R"({"name":"Tour"})"), renamed);
    CHECK(sdiff.value->entries.size() == 1 &&
          sdiff.value->entries[0].section == "settings" &&
          sdiff.value->entries[0].fieldChanges[0].newValue->asString() == "Other");
    CHECK(diffShows(base, base).value->entries.empty());
    CHECK(diffShows(dup, base).error.code == ErrorCode::DuplicateId);
    CHECK(explainDiff(*diff.value).find("address: 1 -> 33") != std::string::npos);

    // ---- patch round-trip
    auto patch = makePatch(base, theirs);
    CHECK(patch.ok() && patch.value->ops.size() == 4);
    auto applied = applyPatch(base, *patch.value);
    CHECK(applied.ok() && *applied.value == theirs);
    auto patchJson = patchToJson(*patch.value);
    auto patchBack = patchFromJson(*parseJson(patchJson.dump()).value);
    CHECK(patchBack.ok());
    CHECK(*applyPatch(base, *patchBack.value).value == theirs);
    Patch bad;
    bad.ops.push_back({PatchOp::Kind::Remove, "fixtures", "99",
                       std::nullopt, {}});
    CHECK(applyPatch(base, bad).error.code == ErrorCode::InvalidPatch);

    // ---- three-way merge, policy ours
    MergeOptions oursPolicy;
    auto merged = merge3(base, ours, theirs, oursPolicy);
    CHECK(merged.ok() && merged.value->ok);
    const ShowDocument& m = merged.value->document;
    // Disjoint fixture-1 fields auto-merged: ours name + theirs address.
    CHECK(m.find("fixtures", "1")->fields.at("name").asString() == "Front L");
    CHECK(m.find("fixtures", "1")->fields.at("address").asNumber() == 33);
    CHECK(m.find("fixtures", "3") != nullptr);          // theirs addition kept
    CHECK(m.find("cues", "1")->fields.at("fade").asNumber() == 5); // ours wins
    CHECK(m.find("stageObjects", "1") != nullptr);      // delete-vs-modify: ours
    CHECK(merged.value->stats.conflicts == 2);
    CHECK(merged.value->stats.unresolved == 0);
    CHECK(merged.value->stats.autoMergedEntities == 1); // fixture 1
    bool sawBoth = false, sawDelete = false;
    for (const Conflict& c : merged.value->conflicts) {
        if (c.kind == ConflictKind::BothModified && c.section == "cues" &&
            c.field == "fade" && c.base->asNumber() == 3 &&
            c.ours->asNumber() == 5 && c.theirs->asNumber() == 8 &&
            c.resolved && c.resolution == "ours") sawBoth = true;
        if (c.kind == ConflictKind::DeleteVsModify &&
            c.section == "stageObjects" && c.field.empty()) sawDelete = true;
    }
    CHECK(sawBoth && sawDelete);
    CHECK(merged.value->validation.ok());
    // Undo: inverse patch returns exactly to ours; forward reaches merged.
    CHECK(*applyPatch(m, merged.value->inverse).value == ours);
    CHECK(*applyPatch(ours, merged.value->forward).value == m);

    // Policy theirs flips both conflicts.
    MergeOptions theirsPolicy;
    theirsPolicy.policy = MergePolicy::Theirs;
    auto mergedT = merge3(base, ours, theirs, theirsPolicy);
    CHECK(mergedT.value->document.find("cues", "1")
              ->fields.at("fade").asNumber() == 8);
    CHECK(mergedT.value->document.find("stageObjects", "1") == nullptr);

    // Manual: resolve fade with a custom value, leave truss unresolved.
    MergeOptions manual;
    manual.policy = MergePolicy::Manual;
    manual.manual[conflictKey("cues", "1", "fade")] =
        {ManualResolution::Choice::Custom, JsonValue(6)};
    auto mergedM = merge3(base, ours, theirs, manual);
    CHECK(!mergedM.value->ok);
    CHECK(mergedM.value->stats.unresolved == 1);
    CHECK(mergedM.value->document.find("cues", "1")
              ->fields.at("fade").asNumber() == 6);
    // Unresolved delete-vs-modify keeps the base entity.
    CHECK(mergedM.value->document.find("stageObjects", "1")
              ->fields.at("x").asNumber() == 0);
    manual.manual[conflictKey("stageObjects", "1", "")] =
        {ManualResolution::Choice::Theirs, JsonValue()};
    auto mergedM2 = merge3(base, ours, theirs, manual);
    CHECK(mergedM2.value->ok);
    CHECK(mergedM2.value->document.find("stageObjects", "1") == nullptr);

    // Add/add: same id added both sides, one field diverges.
    ShowDocument empty = mustParse("{}");
    ShowDocument addO = mustParse(R"({"fixtures":[{"id":1,"name":"A","address":1}]})");
    ShowDocument addT = mustParse(R"({"fixtures":[{"id":1,"name":"B","address":1}]})");
    auto addMerged = merge3(empty, addO, addT, oursPolicy);
    CHECK(addMerged.value->stats.conflicts == 1);
    CHECK(addMerged.value->conflicts[0].kind == ConflictKind::AddAdd);
    CHECK(addMerged.value->document.find("fixtures", "1")
              ->fields.at("name").asString() == "A");
    // Convergent + one-sided changes never conflict.
    auto conv = merge3(base, ours, ours, oursPolicy);
    CHECK(conv.value->ok && conv.value->stats.conflicts == 0 &&
          conv.value->document == ours);
    auto oneSide = merge3(base, base, theirs, oursPolicy);
    CHECK(oneSide.value->document == theirs);
    CHECK(merge3(dup, ours, theirs).error.code == ErrorCode::DuplicateId);
    CHECK(explainMerge(*merged.value).find("delete-vs-modify") !=
          std::string::npos);
    // Merge JSON shape carries document + both patches.
    auto mj = mergeToJson(*merged.value);
    CHECK(mj.find("document") && mj.find("inversePatch") &&
          mj.find("conflicts")->asArray().size() == 2);

    // ---- C ABI
    char buf[65536];
    const int need = lumen_showdiff_diff(kBase, kTheirs, buf, sizeof buf);
    CHECK(need > 0 && buf[need] == '\0');
    CHECK(std::string(buf).find("\"added\":1") != std::string::npos);
    CHECK(lumen_showdiff_diff(kBase, kTheirs, nullptr, 0) == need);
    const int mneed = lumen_showdiff_merge3(kBase, kOurs, kTheirs, 2,
        R"({"cues/1/fade":{"choice":"custom","value":6},)"
        R"("stageObjects/1/":{"choice":"ours"}})", buf, sizeof buf);
    CHECK(mneed > 0);
    CHECK(std::string(buf).find("\"ok\":true") != std::string::npos);
    CHECK(lumen_showdiff_validate(kBase, 1, buf, sizeof buf) > 0);
    CHECK(std::string(buf).find("\"ok\":true") != std::string::npos);
    CHECK(lumen_showdiff_diff("{bad", kBase, buf, sizeof buf) < 0);
    CHECK(lumen_showdiff_last_error(buf, sizeof buf) > 0);
    CHECK(lumen_showdiff_apply_patch(kBase, R"({"ops":[]})",
                                     buf, sizeof buf) > 0);
    CHECK(mustParse(buf) == base);

    std::printf("PASS %d/%d\n", checks - failures, checks);
    return failures ? 1 : 0;
}

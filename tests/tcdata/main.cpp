#include "lumen/tcdata/tcdata.hpp"

#include <chrono>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

using lumen::tcdata::Cue;
using lumen::tcdata::CueFilter;
using lumen::tcdata::CueRegistry;
using lumen::tcdata::CueTemplatePreset;
using lumen::tcdata::EncodeProfile;
using lumen::tcdata::ProfilePreset;
using lumen::tcdata::SortDirection;
using lumen::tcdata::SortField;
using lumen::tcdata::Timecode;

namespace {

int checks = 0;
int passed = 0;

#define CHECK(...)                                                            \
    do {                                                                      \
        ++checks;                                                             \
        if ((__VA_ARGS__)) {                                                  \
            ++passed;                                                         \
        } else {                                                              \
            std::cerr << "FAIL line " << __LINE__ << ": " << #__VA_ARGS__    \
                      << '\n';                                                \
        }                                                                     \
    } while (false)

void test_profiles_and_timecodes() {
    const std::vector<ProfilePreset> presets = {
        ProfilePreset::Film24,       ProfilePreset::Pal25,
        ProfilePreset::Ntsc30,       ProfilePreset::Ntsc2997,
        ProfilePreset::Ntsc2997Drop, ProfilePreset::Film60};

    for (const auto preset : presets) {
        const auto profile = lumen::tcdata::profile_preset(preset);
        const auto encoded = lumen::tcdata::encode_profile(profile);
        EncodeProfile decoded;
        CHECK(!encoded.empty());
        CHECK(lumen::tcdata::decode_profile(encoded, decoded));
        CHECK(decoded == profile);
    }

    EncodeProfile named;
    CHECK(lumen::tcdata::profile_preset("ntsc2997-drop", named));
    CHECK(named == lumen::tcdata::profile_preset(ProfilePreset::Ntsc2997Drop));
    CHECK(!lumen::tcdata::profile_preset("unknown", named));

    std::string encoded;
    const Timecode ordinary{1, 2, 3, 4};
    CHECK(lumen::tcdata::encode_timecode(ordinary, {30, 1, false}, encoded));
    CHECK(encoded == "01:02:03:04");
    Timecode decoded_timecode;
    CHECK(lumen::tcdata::decode_timecode(encoded, {30, 1, false},
                                         decoded_timecode));
    CHECK(decoded_timecode == ordinary);

    const EncodeProfile drop{30000, 1001, true};
    CHECK(lumen::tcdata::encode_timecode({0, 10, 0, 0}, drop, encoded));
    CHECK(encoded == "00:10:00;00");
    CHECK(!lumen::tcdata::encode_timecode({0, 1, 0, 0}, drop, encoded));
    CHECK(!lumen::tcdata::valid_profile({25, 1, true}));
    CHECK(!lumen::tcdata::decode_timecode("00:00:00:00", drop,
                                          decoded_timecode));
}

void test_registry() {
    CueRegistry registry;
    Cue first{"cue-2", "House Lights", {0, 1, 0, 0}, true,
              {"lighting", "house"}};
    Cue second{"cue-1", "Audio Start", {0, 0, 10, 0}, false, {"audio"}};
    CHECK(registry.add(first));
    CHECK(registry.add(second));
    CHECK(registry.size() == 2);
    CHECK(registry.find("cue-2") != nullptr);
    CHECK(registry.find("missing") == nullptr);
    CHECK(!registry.add(first));

    Cue replacement = first;
    replacement.label = "House Lights Warm";
    CHECK(registry.upsert(replacement));
    CHECK(registry.find("cue-2")->label == "House Lights Warm");

    CueFilter text_filter;
    text_filter.text = "HOUSE";
    auto results = registry.query(text_filter, SortField::Label);
    CHECK(results.size() == 1);
    CHECK(results.front().id == "cue-2");

    CueFilter tags_filter;
    tags_filter.enabled = false;
    tags_filter.tags_any = {"AUDIO"};
    results = registry.query(tags_filter);
    CHECK(results.size() == 1);
    CHECK(results.front().id == "cue-1");

    results = registry.query({}, SortField::Timecode,
                             SortDirection::Ascending);
    CHECK(results.size() == 2);
    CHECK(results.front().id == "cue-1");

    CueFilter range_filter;
    range_filter.from = Timecode{0, 0, 0, 0};
    range_filter.through = Timecode{0, 0, 20, 0};
    results = registry.query(range_filter);
    CHECK(results.size() == 1);
    CHECK(results.front().id == "cue-1");

    const std::string exported = registry.export_text();
    CueRegistry restored;
    CHECK(restored.import_text(exported));
    CHECK(restored.export_text() == exported);
    CHECK(restored.profile() == registry.profile());
    CHECK(restored.size() == registry.size());

    const std::string before_bad_import = restored.export_text();
    CHECK(!restored.import_text("bad header\n"));
    CHECK(restored.export_text() == before_bad_import);

    CHECK(restored.erase(std::string_view("cue-1")));
    CHECK(restored.size() == 1);
    CHECK(!restored.erase("cue-1"));
}

void test_templates_and_escaping() {
    CueRegistry registry;
    auto templated = lumen::tcdata::cue_template(
        CueTemplatePreset::Intermission, "pause");
    CHECK(lumen::tcdata::cue_template_name(CueTemplatePreset::Intermission) ==
          "intermission");
    CHECK(registry.add(templated));

    Cue escaped{"line\tid", "Two\nLines", {0, 0, 1, 0}, true,
                {"tag\\name", "with\ttab"}};
    CHECK(registry.add(escaped));
    const auto exported = registry.export_text();
    CueRegistry imported;
    CHECK(imported.import_text(exported));
    CHECK(imported.export_text() == exported);
    CHECK(imported.find("line\tid") != nullptr);
    CHECK(imported.find("line\tid")->label == "Two\nLines");
}

void test_depth() {
    using namespace lumen::tcdata;
    CueRegistry reg(profile_preset(ProfilePreset::Ntsc2997Drop));
    std::string err;
    CHECK(reg.add({"open", "Opening", {0,0,0,0}, true, {"opening"}}, &err));
    CHECK(reg.add({"act", "Act", {0,20,0,0}, true, {}}, &err));
    CHECK(reg.add({"finale", "Finale", {1,0,0,0}, false, {"finale"}}, &err));
    // locked/favorite/note/tags
    CHECK(reg.set_favorite("open", true, &err));
    CHECK(reg.set_note("open", "house to half", &err));
    CHECK(reg.set_tags("act", {"act", "late"}, &err));
    CHECK(reg.find("act")->tags.size() == 2);
    CHECK(reg.set_locked("open", true, &err));
    CHECK(!reg.erase("open"));
    Cue edit = *reg.find("open"); edit.label = "Nope";
    CHECK(!reg.upsert(edit, &err));
    CHECK(!reg.set_note("open", "x", &err));
    CHECK(!reg.move_cue("open", 2, &err));
    CHECK(!reg.rename_cue("open", "open2", &err));
    CHECK(!reg.set_profile(profile_preset(ProfilePreset::Pal25), &err));
    CHECK(reg.duplicate_cue("open", "open-copy", &err));
    CHECK(!reg.find("open-copy")->locked);
    CHECK(reg.set_locked("open", false, &err));
    CHECK(reg.erase("open-copy"));
    // order/move/rename
    CHECK(reg.move_cue("finale", 0, &err));
    CHECK(reg.registry_order().front() == "finale");
    auto by_reg = reg.query({}, SortField::Registry);
    CHECK(by_reg.front().id == "finale");
    CHECK(reg.rename_cue("act", "act1", &err));
    CHECK(reg.find("act1") != nullptr && reg.find("act") == nullptr);
    CHECK(!reg.rename_cue("act1", "open", &err));
    // favorites/locked filters + favorite sort
    CueFilter fav; fav.favorites_only = true;
    CHECK(reg.query(fav).size() == 1);
    CHECK(reg.set_locked("finale", true, &err));
    CueFilter locked; locked.locked_only = true;
    CHECK(reg.query(locked).size() == 1);
    auto by_fav = reg.query({}, SortField::Favorite);
    CHECK(by_fav.front().id == "open");
    // batch counted, locked-safe, shift over drop-frame boundary
    CHECK(reg.add({"edge", "Edge", {0,0,59,0}, true, {}}, &err));
    auto batch = reg.batch_cues({"open", "finale", "missing", "open"},
                                "add-tag", "show", 0, &err);
    CHECK(batch.valid && batch.changed == 1 && batch.locked == 1 &&
          batch.missing == 1 && batch.skipped == 1);
    batch = reg.batch_cues({"edge"}, "shift-seconds", "", 1, &err);
    CHECK(batch.changed == 1);
    CHECK(reg.find("edge")->timecode == (Timecode{0,1,0,2}));
    batch = reg.batch_cues({"open", "act1"}, "prefix-label", ">> ", 0, &err);
    CHECK(batch.changed == 2);
    batch = reg.batch_cues({"act1"}, "disable", "", 0, &err);
    CHECK(batch.changed == 1 && !reg.find("act1")->enabled);
    batch = reg.batch_cues({"finale"}, "lock", "", 0, &err);
    CHECK(batch.changed == 1 && !reg.find("finale")->locked);
    CHECK(!reg.batch_cues({"open"}, "bogus", "", 0, &err).valid);
    CHECK(!reg.batch_cues({"open"}, "add-tag", "", 0, &err).valid);
    // user templates
    CHECK(reg.add_template_from_cue("tpl-open", "Opening tpl", "open", &err));
    CHECK(reg.find_template("tpl-open") != nullptr);
    CHECK(reg.apply_user_template("tpl-open", "open-again", &err));
    CHECK(reg.find("open-again")->label == reg.find("open")->label);
    CHECK(reg.rename_template("tpl-open", "Opening v2", &err));
    CHECK(reg.erase_template("tpl-open", &err));
    CHECK(!reg.erase_template("tpl-open", &err));
    // stats/diagnostics/report
    const auto stats = reg.stats();
    CHECK(stats.cues == reg.size() && stats.favorites == 2);
    CHECK(stats.issue_count == stats.diagnostics.size());
    auto report = reg.report(0, &err);
    CHECK(report && report->find("TX OFF") != std::string::npos);
    report = reg.report(1, &err);
    CHECK(report && report->starts_with("id,label,timecode"));
    report = reg.report(2, &err);
    CHECK(report && report->find("| TC |") != std::string::npos);
    CHECK(!reg.report(9, &err).has_value());
    // codec v2 roundtrip meta/order/templates; v1 decodes; safety refused
    CHECK(reg.add_template_from_cue("tpl-f", "Finale tpl", "finale", &err));
    CHECK(reg.set_locked("finale", true, &err));
    const std::string exported = reg.export_text();
    CHECK(exported.starts_with("LUMEN-TCDATA\t2\n"));
    CHECK(exported.find("S\tnoDevice\t1\ttxOff\t1") != std::string::npos);
    CueRegistry restored;
    CHECK(restored.import_text(exported, &err));
    CHECK(restored.export_text() == exported);
    CHECK(restored.find("finale")->locked);
    CHECK(restored.find("open")->favorite);
    CHECK(restored.find_template("tpl-f") != nullptr);
    CHECK(restored.registry_order() == reg.registry_order());
    const std::string v1 =
        "LUMEN-TCDATA\t1\nP\tTC1|25|1|0\n"
        "C\tlegacy\tLegacy\t00:00:10:00\t1\told\n";
    CueRegistry legacy;
    CHECK(legacy.import_text(v1, &err));
    CHECK(legacy.size() == 1 && legacy.profile().fps_num == 25);
    std::string unsafe = exported;
    const auto at = unsafe.find("txOff\t1");
    unsafe.replace(at, 7, "txOff\t0");
    CueRegistry guarded;
    CHECK(!guarded.import_text(unsafe, &err));
    CHECK(guarded.size() == 0);
    // import policies (same profile), locked never replaced
    CueRegistry incoming(profile_preset(ProfilePreset::Ntsc2997Drop));
    CHECK(incoming.add({"open", "Incoming Open", {0,0,5,2}, true, {}}, &err));
    CHECK(incoming.add({"newcue", "New", {0,5,0,2}, true, {}}, &err));
    const std::string payload = incoming.export_text();
    ImportResult ir;
    const std::string before = reg.export_text();
    CHECK(!reg.import_policy(payload, ImportPolicy::Reject, &ir, &err));
    CHECK(reg.export_text() == before);
    CueRegistry skip = reg;
    CHECK(skip.import_policy(payload, ImportPolicy::SkipExisting, &ir, &err));
    CHECK(ir.added == 1 && ir.skipped == 1 && skip.find("newcue"));
    CueRegistry repl = reg;
    CHECK(repl.import_policy(payload, ImportPolicy::ReplaceUnlocked, &ir, &err));
    CHECK(ir.replaced == 1 && ir.added == 1);
    CHECK(repl.find("open")->label == "Incoming Open");
    CueRegistry ren = reg;
    CHECK(ren.import_policy(payload, ImportPolicy::RenameIncoming, &ir, &err));
    CHECK(ir.renamed == 1 && ren.find("open-import") != nullptr);
    CueRegistry other_profile;
    CHECK(!other_profile.import_policy(payload, ImportPolicy::SkipExisting,
                                       &ir, &err));
    // AI propose/preview/teach
    CueRequest request; request.purpose = "encore"; request.tags = {"opening"};
    request.favorite = true;
    auto proposal = propose_cue(reg, request);
    CHECK(proposal.valid && proposal.score > 50);
    CHECK(proposal.cue.id == "ai-encore");
    CHECK(preview_cue(reg, proposal.cue).find("preview ok") == 0);
    CHECK(preview_cue(reg, *reg.find("open")).find("preview refused") == 0);
    TeachFeedback teach; teach.rejected = 1;
    teach.rejected_signatures.push_back(cue_signature(proposal.cue));
    auto variant = propose_cue(reg, request, teach);
    CHECK(variant.valid && !(variant.cue.timecode == proposal.cue.timecode));
    CueRequest custom; custom.purpose = "mystery";
    CHECK(propose_cue(reg, custom).valid);
}

int bench() {
    using namespace lumen::tcdata;
    using Clock = std::chrono::steady_clock;
    for (int n : {1000, 5000}) {
        CueRegistry reg(profile_preset(ProfilePreset::Ntsc2997Drop));
        std::string err;
        for (int i = 0; i < n; ++i) {
            Cue cue; cue.id = "cue-" + std::to_string(i);
            cue.label = "Cue " + std::to_string(i);
            cue.timecode = {static_cast<std::uint32_t>(i / 3600),
                            static_cast<std::uint32_t>((i / 60) % 60),
                            static_cast<std::uint32_t>(i % 60), 2};
            cue.tags = {"bench", "tag" + std::to_string(i % 17)};
            cue.favorite = i % 10 == 0;
            reg.add(std::move(cue), &err);
        }
        const auto run = [&](const char* name, auto fn) {
            const auto t0 = Clock::now(); fn();
            const double ms = std::chrono::duration<double, std::milli>(
                Clock::now() - t0).count();
            std::cout << "BENCH N=" << n << ' ' << name << ' ' << ms
                      << " ms/op\n";
        };
        run("search", [&] { CueFilter f; f.text = "cue-99";
                            volatile std::size_t x = reg.query(f).size();
                            (void)x; });
        run("registry", [&] { volatile std::size_t x =
                                  reg.query({}, SortField::Registry).size();
                              (void)x; });
        run("propose", [&] { CueRequest r; r.purpose = "finale";
                             r.tags = {"bench"};
                             volatile int x = propose_cue(reg, r).score;
                             (void)x; });
        run("batch", [&] { std::vector<std::string> ids;
                           for (int i = 0; i < n; i += 10)
                               ids.push_back("cue-" + std::to_string(i));
                           reg.batch_cues(ids, "add-tag", "benched", 0, &err); });
        run("report-csv", [&] { volatile std::size_t x =
                                    reg.report(1, &err)->size(); (void)x; });
        std::string exported;
        run("export", [&] { exported = reg.export_text(); });
        run("import", [&] { CueRegistry r2; r2.import_text(exported, &err); });
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--bench") return bench();
    test_profiles_and_timecodes();
    test_registry();
    test_templates_and_escaping();
    test_depth();
    std::cout << "CHECK PASS " << passed << '/' << checks << '\n';
    return passed == checks ? 0 : 1;
}

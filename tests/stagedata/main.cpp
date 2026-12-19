#include "lumen/stagedata/stagedata.hpp"

#include <chrono>
#include <cstring>
#include <iostream>
#include <string>

using namespace lumen::stagedata;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            ++failures;                                                       \
            std::cerr << "CHECK failed at line " << __LINE__ << ": "          \
                      << #expression << '\n';                                 \
        }                                                                     \
    } while (false)

Fixture make_fixture(std::string id, std::string name, double x,
                     std::uint16_t address) {
    Fixture fixture;
    fixture.id = std::move(id);
    fixture.name = std::move(name);
    fixture.template_id = "wash-template";
    fixture.type = "LED";
    fixture.universe = 1;
    fixture.address = address;
    fixture.x_mm = x;
    fixture.y_mm = 250.0;
    fixture.rotation_deg = 0.0;
    return fixture;
}

}  // namespace


namespace {
int bench() {
    using Clock = std::chrono::steady_clock;
    for (const std::size_t n : {1000U, 5000U}) {
        StagePlotRegistry reg;
        FixtureTemplate tpl;
        tpl.id = "wash-template"; tpl.name = "Wash"; tpl.type = "wash";
        tpl.channels = 16;
        (void)reg.set_template(tpl);
        for (std::size_t i = 0; i < n; ++i) {
            StagePlot plot;
            plot.id = "plot-" + std::to_string(i);
            plot.name = "Plot " + std::to_string(i);
            plot.width_mm = 12000; plot.height_mm = 8000;
            plot.tags = {"show", "bench"};
            plot.favorite = i % 10 == 0;
            for (int f = 0; f < 4; ++f) {
                Fixture fx;
                fx.id = "f" + std::to_string(f);
                fx.name = "Wash " + std::to_string(f);
                fx.template_id = "wash-template"; fx.type = "wash";
                fx.universe = 1;
                fx.address = static_cast<std::uint16_t>(1 + f * 16);
                fx.x_mm = 1000.0 * (f + 1); fx.y_mm = 2000;
                plot.fixtures.push_back(fx);
            }
            (void)reg.set_plot(plot);
        }
        reg.set_order(registry_order(reg));
        auto time_it = [&](const char* label, auto&& fn) {
            double best = 1e18;
            for (int run = 0; run < 3; ++run) {
                const auto t0 = Clock::now();
                fn();
                const auto t1 = Clock::now();
                best = std::min(best, std::chrono::duration<double, std::milli>(
                                          t1 - t0).count());
            }
            std::cout << "bench N=" << n << ' ' << label << ' ' << best
                      << " ms/op\n";
        };
        time_it("search", [&] {
            SearchQuery q; q.text = "plot 99"; q.tags_any = {"show"};
            (void)search_entries_ex(reg, q);
        });
        time_it("registry", [&] { (void)registry_order(reg); });
        time_it("propose", [&] {
            (void)propose_plot(reg, PlotRequest{"concert", {"show"}, true});
        });
        time_it("batch100", [&] {
            auto copy = reg;
            std::vector<std::string> ids;
            for (int i = 0; i < 100; ++i)
                ids.push_back("plot:plot-" + std::to_string(i));
            (void)batch_entries(copy, ids, "add-tag", "serata", 0);
        });
        time_it("report-csv", [&] { (void)report(reg, 1); });
        std::string encoded;
        time_it("export", [&] {
            auto e = encode_registry(reg);
            encoded = e ? *e.value : std::string{};
        });
        time_it("import", [&] { (void)decode_registry(encoded); });
    }
    std::cout << "bench done best-of-3 (sync import/report/export at "
                 "N=5000 declared, TX OFF)\n";
    return 0;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--bench") == 0) return bench();
    Fixture first = make_fixture("f1", "Wash\tLeft", 10.0, 1);
    first.notes = "near % mark\nfront";
    Fixture second = make_fixture("f2", "Spot Right", 20.0, 20);

    StagePlot plot;
    plot.id = "main-stage";
    plot.name = "Main Stage";
    plot.width_mm = 12000.0;
    plot.height_mm = 8000.0;
    plot.fixtures = {first, second};

    const auto exported = export_plot(plot);
    CHECK(exported);
    const auto imported = import_plot(*exported.value);
    CHECK(imported);
    CHECK(*imported.value == plot);

    const auto malformed = import_plot(
        "LUMEN_STAGEPLOT\t1\nP\tbad%Q0\tName\t12000\t8000\n");
    CHECK(!malformed);

    StagePlot duplicate_plot = plot;
    duplicate_plot.fixtures.push_back(first);
    CHECK(!export_plot(duplicate_plot));

    FixtureFilter filter;
    filter.text = "wash";
    const auto matches = search(plot, filter);
    CHECK(matches.size() == 1);
    CHECK(matches.front().id == "f1");

    filter = {};
    filter.type = "led";
    filter.sort = SortField::X;
    filter.descending = true;
    const auto sorted = search(plot, filter);
    CHECK(sorted.size() == 2);
    CHECK(sorted.front().id == "f2");
    CHECK(sorted.back().id == "f1");

    FixtureTemplate fixture_template;
    fixture_template.id = "wash-template";
    fixture_template.name = "Wash";
    fixture_template.type = "LED";
    fixture_template.channels = 8;
    fixture_template.width_mm = 300.0;
    fixture_template.height_mm = 300.0;

    Preset preset;
    preset.id = "pair";
    preset.name = "Pair";
    preset.fixtures = {first, second};

    StagePlotRegistry registry;
    CHECK(registry.set_template(fixture_template));
    CHECK(registry.set_preset(preset));
    CHECK(registry.set_plot(plot));
    CHECK(registry.find_plot("main-stage") != nullptr);
    CHECK(registry.apply_preset("main-stage", "pair"));
    CHECK(registry.find_plot("main-stage")->fixtures == preset.fixtures);

    const auto profile_data = encode_profile(registry.profile());
    CHECK(profile_data);
    const auto decoded_profile = decode_profile(*profile_data.value);
    CHECK(decoded_profile);
    CHECK(*decoded_profile.value == registry.profile());

    CHECK(!registry.erase_plot("missing"));
    CHECK(registry.erase_plot("main-stage"));
    CHECK(registry.find_plot("main-stage") == nullptr);


    // ---- Depth S16.91 ----
    {
        StagePlotRegistry reg;
        CHECK(reg.set_template(fixture_template));
        FixtureTemplate beam_tpl = fixture_template;
        beam_tpl.id = "beam-template"; beam_tpl.name = "Beam";
        beam_tpl.type = "beam"; beam_tpl.channels = 14;
        beam_tpl.locked = true; beam_tpl.tags = {"beam"};
        CHECK(reg.set_template(beam_tpl));
        StagePlot main_plot = plot;
        main_plot.tags = {"concert", "show"};
        main_plot.favorite = true;
        main_plot.note = "seed";
        CHECK(reg.set_plot(main_plot));
        Preset front = preset;
        front.tags = {"show"}; front.favorite = true;
        CHECK(reg.set_preset(front));
        reg.set_order(registry_order(reg));
        CHECK(registry_order(reg).size() == 4U);

        // meta locked-safe
        set_note(reg, EntryKind::Plot, "main-stage", "nota serata");
        CHECK(reg.find_plot("main-stage")->note == "nota serata");
        set_tags(reg, EntryKind::Plot, "main-stage", {"Live", "FOH", "live"});
        CHECK(reg.find_plot("main-stage")->tags.size() == 2U);
        bool threw = false;
        try { set_tags(reg, EntryKind::Plot, "main-stage", {"bad tag!"}); }
        catch (const std::invalid_argument&) { threw = true; }
        CHECK(threw);
        threw = false;
        try { set_note(reg, EntryKind::Template, "beam-template", "x"); }
        catch (const std::invalid_argument&) { threw = true; }
        CHECK(threw);
        threw = false;
        try { remove_entry(reg, EntryKind::Template, "beam-template"); }
        catch (const std::invalid_argument&) { threw = true; }
        CHECK(threw);
        CHECK(!reg.erase_template("beam-template"));
        FixtureTemplate tamper = beam_tpl; tamper.channels = 20;
        CHECK(!reg.set_template(tamper));
        set_locked(reg, EntryKind::Template, "beam-template", false);
        set_favorite(reg, EntryKind::Template, "beam-template", true);
        CHECK(reg.find_template("beam-template")->favorite);
        set_locked(reg, EntryKind::Template, "beam-template", true);

        // search filters/sort
        SearchQuery q; q.text = "main";
        CHECK(search_entries_ex(reg, q).size() == 1U);
        q = {}; q.kind = EntryKind::Template;
        CHECK(search_entries_ex(reg, q).size() == 2U);
        q = {}; q.tags_any = {"show"};
        CHECK(search_entries_ex(reg, q).size() == 1U);  // plot retagged
        q = {}; q.favorites_only = true;
        CHECK(search_entries_ex(reg, q).size() == 3U);
        q = {}; q.locked_only = true;
        CHECK(search_entries_ex(reg, q).size() == 1U);
        q = {}; q.order = SortOrder::NameDescending;
        const auto desc = search_entries_ex(reg, q);
        CHECK(desc.front().name > desc.back().name);
        CHECK(favorite_tag_hits(reg, {"show"}) == 1U);

        // order/move/duplicate/rename rewrites references
        move_entry(reg, EntryKind::Template, "wash-template", 0);
        CHECK(registry_order(reg).front() == "template:wash-template");
        duplicate_entry(reg, EntryKind::Template, "beam-template",
                        "beam-copy");
        CHECK(reg.find_template("beam-copy") != nullptr);
        CHECK(!reg.find_template("beam-copy")->locked);
        rename_entry(reg, EntryKind::Template, "wash-template",
                     "wash-v2");
        CHECK(reg.find_plot("main-stage")->fixtures[0].template_id ==
              "wash-v2");
        CHECK(reg.find_preset("pair")->fixtures[0].template_id == "wash-v2");
        threw = false;
        try { rename_entry(reg, EntryKind::Plot, "main-stage", "pair"); }
        catch (...) { threw = true; }
        CHECK(!threw);  // different kind may reuse id
        rename_entry(reg, EntryKind::Plot, "pair", "main-stage");
        threw = false;
        try { duplicate_entry(reg, EntryKind::Plot, "main-stage",
                              "main-stage"); }
        catch (const std::invalid_argument&) { threw = true; }
        CHECK(threw);

        // user templates / instantiate
        add_preset_from_plot(reg, "main-stage", "captured");
        CHECK(reg.find_preset("captured")->fixtures.size() == 2U);
        add_template_from_fixture(reg, "main-stage", "f1", "from-fixture");
        CHECK(reg.find_template("from-fixture")->channels == 8);
        StagePlot empty_plot;
        empty_plot.id = "empty"; empty_plot.name = "Empty";
        CHECK(reg.set_plot(empty_plot));
        instantiate_preset(reg, "empty", "captured");
        CHECK(reg.find_plot("empty")->fixtures.size() == 2U);
        set_locked(reg, EntryKind::Plot, "empty", true);
        threw = false;
        try { instantiate_preset(reg, "empty", "captured"); }
        catch (const std::invalid_argument&) { threw = true; }
        CHECK(threw);
        set_locked(reg, EntryKind::Plot, "empty", false);

        // batch counted
        auto batch = batch_entries(
            reg, {"plot:main-stage", "template:beam-template",
                  "plot:missing", "plot:main-stage"},
            "add-tag", "serata", 0);
        CHECK(batch.valid && batch.changed == 1U && batch.locked == 1U &&
              batch.missing == 1U && batch.skipped == 1U);
        batch = batch_entries(reg, {"plot:main-stage", "preset:pair"},
                              "prefix-note", "LIVE", 0);
        CHECK(batch.changed == 2U);
        CHECK(reg.find_plot("main-stage")->note.rfind("LIVE", 0) == 0U);
        batch = batch_entries(reg, {"template:beam-template"}, "lock",
                              "", 0);
        CHECK(batch.changed == 1U);
        CHECK(!reg.find_template("beam-template")->locked);
        threw = false;
        try { (void)batch_entries(reg, {"plot:main-stage"}, "explode",
                                  "", 0); }
        catch (const std::invalid_argument&) { threw = true; }
        CHECK(threw);

        // stats/diagnostics/report
        StagePlot bad_plot;
        bad_plot.id = "bad"; bad_plot.name = "Bad";
        bad_plot.width_mm = 1000; bad_plot.height_mm = 1000;
        Fixture outside = make_fixture("o1", "Outside", 5000, 4);
        outside.template_id = "missing-template";
        Fixture overlap = make_fixture("o2", "Outside", 100, 4);
        overlap.type = "beam";
        bad_plot.fixtures = {outside, overlap};
        CHECK(reg.set_plot(bad_plot));
        const auto st = stats(reg);
        CHECK(st.plots >= 3U && st.issue_count >= 3U);
        bool saw_overlap = false, saw_outside = false;
        for (const auto& d : st.diagnostics) {
            if (d.find("address overlap") != std::string::npos)
                saw_overlap = true;
            if (d.find("outside stage") != std::string::npos)
                saw_outside = true;
        }
        CHECK(saw_overlap && saw_outside);
        CHECK(report(reg, 0).find("TX OFF") != std::string::npos);
        CHECK(report(reg, 1).rfind("kind,id,name", 0) == 0U);
        CHECK(report(reg, 2).find("| kind |") != std::string::npos);

        // codec v2 meta+order+safety, v1 decode, tamper refused
        const auto encoded = encode_registry(reg);
        CHECK(encoded);
        CHECK(encoded.value->rfind("LUMEN-STAGEDATA 2\n"
                                   "safety noOutput=1 txOff=1\n", 0) == 0U);
        const auto restored = decode_registry(*encoded.value);
        CHECK(restored);
        CHECK(restored.value->find_plot("main-stage")->note ==
              reg.find_plot("main-stage")->note);
        CHECK(registry_order(*restored.value) == registry_order(reg));
        auto tampered = *encoded.value;
        tampered.replace(tampered.find("txOff=1"), 7, "txOff=0");
        CHECK(!decode_registry(tampered));
        const auto v1_plot = export_plot(plot);
        const auto from_v1 = decode_registry(*v1_plot.value);
        CHECK(from_v1 && from_v1.value->plots().size() == 1U);
        const auto v1_profile = encode_profile(registry.profile());
        const auto from_v1p = decode_registry(*v1_profile.value);
        CHECK(from_v1p && from_v1p.value->templates().size() == 1U);

        // import policies
        threw = false;
        try { (void)import_policy(reg, *encoded.value,
                                  ImportPolicy::Reject); }
        catch (const std::invalid_argument&) { threw = true; }
        CHECK(threw);
        auto skipped = import_policy(reg, *encoded.value,
                                     ImportPolicy::SkipExisting);
        CHECK(skipped.valid && skipped.added == 0U && skipped.skipped >= 1U);
        set_locked(reg, EntryKind::Plot, "main-stage", true);
        auto replaced = import_policy(reg, *encoded.value,
                                      ImportPolicy::ReplaceUnlocked);
        CHECK(replaced.valid && replaced.skipped >= 1U);
        CHECK(reg.find_plot("main-stage")->locked);
        set_locked(reg, EntryKind::Plot, "main-stage", false);
        const auto plots_before = reg.plots().size();
        auto renamed = import_policy(reg, *encoded.value,
                                     ImportPolicy::RenameIncoming);
        CHECK(renamed.valid && renamed.renamed >= 1U);
        CHECK(reg.plots().size() > plots_before);

        // AI propose/preview/teach variant/explain
        auto proposal = propose_plot(
            reg, PlotRequest{"concert", {"show"}, true});
        CHECK(proposal.valid && proposal.score > 50);
        CHECK(proposal.plot.id.rfind("ai-concert", 0) == 0U);
        CHECK(proposal.explain.find("TX OFF") != std::string::npos);
        CHECK(preview_plot(reg, proposal.plot)
                  .find("physicalOutputBlocked=true") !=
              std::string::npos);
        TeachFeedback teach;
        teach.rejected_signatures.push_back(
            plot_signature(proposal.plot));
        auto variant = propose_plot(
            reg, PlotRequest{"concert", {"show"}, true}, teach);
        CHECK(variant.valid);
        CHECK(plot_signature(variant.plot) !=
              plot_signature(proposal.plot));
        auto generic = propose_plot(reg, PlotRequest{"xyzzy", {}, false});
        CHECK(generic.valid && generic.score < proposal.score);
        auto theatre = propose_plot(reg, PlotRequest{"teatro", {}, false});
        CHECK(theatre.valid && theatre.plot.fixtures.size() == 14U);
    }

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << checks - failures << "/" << checks << '\n';
    return 1;
}

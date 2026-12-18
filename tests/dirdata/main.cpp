#include "lumen/dirdata/dirdata.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstddef>
#include <iostream>
#include <string>
#include <string_view>

using namespace lumen::dirdata;

namespace {

std::size_t checks = 0;
std::size_t failures = 0;

void check(bool condition, std::string_view expression) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << expression << '\n';
    }
}

#define CHECK(...) check(static_cast<bool>((__VA_ARGS__)), #__VA_ARGS__)

void add_demo_styles(DirectorData& data) {
    static_cast<void>(data.styles().add(
        {"cinema", "Cinema", "Synthetic slow scene shaping"}));
    static_cast<void>(data.styles().add(
        {"pulse", "Pulse", "Synthetic rhythmic scene shaping"}));
}

} // namespace

// Perf bench (S28.91 depth): synthetic registry, no real data.
// Run: <test-binary> --bench [N] (default 5000). Budgets are
// asserted by the caller/ledger evidence, not here, so a loaded
// host cannot flake the normal test run.
static int bench(int n) {
    DirectorData big;
    for (int st = 0; st < 10; ++st)
        big.styles().add({"style-" + std::to_string(st),
                          "Style " + std::to_string(st), "synthetic"});
    std::vector<std::string> ids;
    for (int i = 0; i < n; ++i) {
        DirectorProfile p;
        p.id = "p-" + std::to_string(i);
        p.name = "Profile " + std::to_string(i);
        p.style_id = "style-" + std::to_string(i % 10);
        p.bpm = static_cast<std::uint16_t>(60 + (i % 140));
        p.intensity = static_cast<std::uint8_t>(i % 101);
        p.tags = {"tag" + std::to_string(i % 40), "live"};
        p.notes = "synthetic bench";
        if (!big.save(p)) { std::printf("BENCH FAIL add %d\n", i); return 1; }
        ids.push_back(p.id);
    }
    using Clock = std::chrono::steady_clock;
    auto ms = [](Clock::time_point a, Clock::time_point b) {
        return std::chrono::duration<double, std::milli>(b - a).count();
    };
    auto t0 = Clock::now();
    SearchOptions q; q.text = "profile 499";
    std::size_t hits = 0;
    for (int k = 0; k < 20; ++k)
        hits += big.search(q, ProfileSort::bpm, true).size();
    auto t1 = Clock::now();
    std::size_t sorted = 0;
    for (int k = 0; k < 20; ++k)
        sorted += big.search({}, ProfileSort::registry).size();
    auto t2 = Clock::now();
    BatchResult br = big.batch_set_intensity(ids, 77);
    auto t3 = Clock::now();
    std::string exported = big.export_text();
    auto t4 = Clock::now();
    DirectorData target;
    for (int st = 0; st < 10; ++st)
        target.styles().add({"style-" + std::to_string(st),
                             "Style " + std::to_string(st), "synthetic"});
    ImportSummary imp = target.import_text(exported);
    auto t5 = Clock::now();
    std::string csv = big.report(ReportFormat::csv);
    auto t6 = Clock::now();
    Intent intent;
    for (int k = 0; k < 1000; ++k)
        intent = big.propose("style-3", 128, 0);
    auto t7 = Clock::now();
    int applied = 0;
    for (int k = 0; k < 1000; ++k)
        if (big.apply_intent("p-42", k).valid) ++applied;
    auto t8 = Clock::now();
    std::printf("BENCH dirdata N=%d search_query_sort x20 %.3f ms "
                "(%.3f ms/op, hits %zu)\n", n, ms(t0, t1),
                ms(t0, t1) / 20, hits);
    std::printf("BENCH dirdata N=%d search_registry_all x20 %.3f ms "
                "(%.3f ms/op, sorted %zu)\n", n, ms(t1, t2),
                ms(t1, t2) / 20, sorted);
    std::printf("BENCH dirdata N=%d batch_intensity_all %.3f ms "
                "(changed %zu)\n", n, ms(t2, t3), br.changed);
    std::printf("BENCH dirdata N=%d export %.3f ms (%zu bytes)\n",
                n, ms(t3, t4), exported.size());
    std::printf("BENCH dirdata N=%d import_all %.3f ms "
                "(imported %zu rejected %zu)\n", n, ms(t4, t5),
                imp.imported, imp.rejected);
    std::printf("BENCH dirdata N=%d report_csv %.3f ms (%zu bytes)\n",
                n, ms(t5, t6), csv.size());
    std::printf("BENCH dirdata N=%d propose x1000 %.3f ms "
                "(%.4f ms/op, valid %d)\n", n, ms(t6, t7),
                ms(t6, t7) / 1000, intent.valid ? 1 : 0);
    std::printf("BENCH dirdata N=%d apply_intent x1000 %.3f ms "
                "(%.4f ms/op, applied %d)\n", n, ms(t7, t8),
                ms(t7, t8) / 1000, applied);
    return (imp.imported == static_cast<std::size_t>(n)
            && intent.valid && applied == 1000) ? 0 : 1;
}

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--bench") == 0)
        return bench(argc > 2 ? std::atoi(argv[2]) : 5000);
    DirectorData data;
    CHECK(data.styles().add(
        {"cinema", "Cinema", "Synthetic slow scene shaping"}));
    CHECK(data.styles().add(
        {"pulse", "Pulse", "Synthetic rhythmic scene shaping"}));
    CHECK(!data.styles().add({"pulse", "Other", "Duplicate synthetic style"}));
    const auto styles = data.styles().all();
    CHECK(styles.size() == 2U);
    CHECK(styles[0].id == "cinema" && styles[1].id == "pulse");
    CHECK(data.styles().find("cinema") != nullptr);

    DirectorPreset preset{"cinema_night",
                          "Cinematic Night",
                          "cinema",
                          92U,
                          55U,
                          {"wide", "soft"},
                          "synthetic template"};
    CHECK(data.presets().add(preset));
    CHECK(!data.presets().add(preset));
    const auto night = data.presets().instantiate(
        "cinema_night", "zeta", "Night Drift");
    CHECK(night.has_value());
    CHECK(night->tags[0] == "soft" && night->tags[1] == "wide");
    CHECK(data.save(*night));

    DirectorProfile alpha{"alpha",
                          "Day Pulse",
                          "pulse",
                          128U,
                          80U,
                          {"demo", "club"},
                          "synthetic"};
    CHECK(data.save(alpha));
    CHECK(data.size() == 2U);
    CHECK(data.find("zeta") != nullptr);

    SearchOptions text_search;
    text_search.text = "NIGHT";
    const auto by_text = data.search(text_search);
    CHECK(by_text.size() == 1U && by_text[0].id == "zeta");

    SearchOptions filtered;
    filtered.style_id = "cinema";
    filtered.min_bpm = 90U;
    filtered.max_bpm = 100U;
    filtered.tag = "WIDE";
    const auto by_filter = data.search(filtered);
    CHECK(by_filter.size() == 1U && by_filter[0].id == "zeta");

    const auto by_bpm = data.search({}, ProfileSort::bpm);
    CHECK(by_bpm.size() == 2U);
    CHECK(by_bpm[0].id == "zeta" && by_bpm[1].id == "alpha");
    const auto by_bpm_desc = data.search({}, ProfileSort::bpm, true);
    CHECK(by_bpm_desc[0].id == "alpha" && by_bpm_desc[1].id == "zeta");

    const std::string expected =
        "LUMEN-DIRDATA/1\n"
        "DIRPROFILE/1\talpha\tDay%20Pulse\tpulse\t128\t80\tclub,demo\tsynthetic\t0\t0\n"
        "DIRPROFILE/1\tzeta\tNight%20Drift\tcinema\t92\t55\tsoft,wide\t"
        "synthetic%20template\t0\t0\n";
    CHECK(data.export_text() == expected);

    const auto encoded = encode_profile(*night);
    CHECK(encoded.has_value());
    CHECK(*encoded ==
          "DIRPROFILE/1\tzeta\tNight%20Drift\tcinema\t92\t55\tsoft,wide\t"
          "synthetic%20template	0	0");
    const auto decoded = decode_profile(*encoded);
    CHECK(decoded.has_value() && *decoded == *night);
    CHECK(!decode_profile("DIRPROFILE/1\tbad").has_value());
    CHECK(!decode_profile(
               "DIRPROFILE/1\tbad%Q0\tName\tcinema\t92\t55\t\tNotes")
               .has_value());

    DirectorData imported;
    add_demo_styles(imported);
    const ImportSummary import_summary = imported.import_text(expected);
    CHECK(import_summary.header_valid);
    CHECK(import_summary.imported == 2U && import_summary.rejected == 0U);
    CHECK(imported.export_text() == expected);
    const ImportSummary duplicate_summary = imported.import_text(expected);
    CHECK(duplicate_summary.imported == 0U &&
          duplicate_summary.rejected == 2U);

    DirectorData partial;
    add_demo_styles(partial);
    const auto alpha_encoded = encode_profile(alpha);
    CHECK(alpha_encoded.has_value());
    std::string partial_input = "LUMEN-DIRDATA/1\nbroken\n";
    partial_input += *alpha_encoded;
    partial_input.push_back('\n');
    const ImportSummary partial_summary = partial.import_text(partial_input);
    CHECK(partial_summary.imported == 1U && partial_summary.rejected == 1U);
    CHECK(partial.find("alpha") != nullptr);

    DirectorProfile orphan{"orphan",
                            "Orphan",
                            "missing",
                            90U,
                            50U,
                            {},
                            "synthetic"};
    const auto orphan_encoded = encode_profile(orphan);
    CHECK(orphan_encoded.has_value());
    std::string orphan_input = "LUMEN-DIRDATA/1\n";
    orphan_input += *orphan_encoded;
    orphan_input.push_back('\n');
    const ImportSummary orphan_summary = partial.import_text(orphan_input);
    CHECK(orphan_summary.imported == 0U && orphan_summary.rejected == 1U);
    CHECK(partial.erase(std::string_view{"alpha"}));
    CHECK(!partial.erase(std::string_view{"absent"}));
    CHECK(partial.size() == 0U);


    // ---- depth (CP395): lock/favorite/order/batch/report/AI ----
    DirectorData deep;
    add_demo_styles(deep);
    CHECK(deep.save({"a", "Alpha", "pulse", 128, 80, {"club"}, "n"}));
    CHECK(deep.save({"b", "Beta", "cinema", 90, 40, {"soft"}, "n"}));
    CHECK(deep.save({"c", "Gamma", "pulse", 132, 85, {"club"}, "n"}));
    CHECK(deep.order() == std::vector<std::string>({"a", "b", "c"}));
    CHECK(deep.move("c", 0));
    CHECK(deep.order() == std::vector<std::string>({"c", "a", "b"}));
    CHECK(!deep.move("c", 9));
    CHECK(!deep.move("missing", 0));
    const auto registry_sorted = deep.search({}, ProfileSort::registry);
    CHECK(registry_sorted[0].id == "c" && registry_sorted[2].id == "b");
    const auto by_intensity = deep.search({}, ProfileSort::intensity, true);
    CHECK(by_intensity[0].id == "c" && by_intensity[2].id == "b");
    // duplicate: copy unlocked even from a locked source
    CHECK(deep.set_locked("a", true));
    CHECK(deep.duplicate("a", "a2", "Alpha Copy"));
    CHECK(!deep.find("a2")->locked);
    CHECK(!deep.duplicate("a", "a2", "Dup"));
    CHECK(!deep.duplicate("missing", "x", "X"));
    // locked protection: save/erase/move/favorite/teach/apply refused
    DirectorProfile locked_edit = *deep.find("a");
    locked_edit.bpm = 99;
    CHECK(!deep.save(locked_edit));
    CHECK(deep.find("a")->bpm == 128);
    CHECK(!deep.erase("a"));
    CHECK(!deep.move("a", 0));
    CHECK(!deep.set_favorite("a", true));
    CHECK(!deep.teach("a", TeachMode::accepted));
    CHECK(!deep.preview_apply("a").valid);
    CHECK(!deep.apply_intent("a", 1).valid);
    CHECK(deep.feedback("a").usage_count == 0U);
    CHECK(deep.set_locked("a", false));
    CHECK(deep.set_favorite("a", true));
    SearchOptions fav_only;
    fav_only.favorites_only = true;
    CHECK(deep.search(fav_only).size() == 1U);
    // batch: locked skipped + missing counted + dedupe
    CHECK(deep.set_locked("b", true));
    SearchOptions locked_only;
    locked_only.locked_only = true;
    CHECK(deep.search(locked_only).size() == 1U);
    const BatchResult tag_batch =
        deep.batch_add_tag({"a", "b", "missing", "a"}, "live");
    CHECK(tag_batch.changed == 1U && tag_batch.skipped_locked == 1U
          && tag_batch.missing == 1U);
    CHECK(deep.batch_add_tag({"a"}, "live").changed == 0U);
    CHECK(deep.batch_remove_tag({"a"}, "live").changed == 1U);
    CHECK(deep.batch_set_intensity({"a", "b"}, 55).changed == 1U);
    CHECK(deep.find("a")->intensity == 55
          && deep.find("b")->intensity == 40);
    CHECK(deep.batch_set_intensity({"a"}, 101).changed == 0U);
    CHECK(deep.batch_set_favorite({"c"}, true).changed == 1U);
    CHECK(deep.batch_prefix_name({"c"}, "Live ").changed == 1U);
    CHECK(deep.batch_prefix_name({"c"}, "Live ").changed == 0U);
    const BatchResult del_batch = deep.batch_remove({"b", "a2"});
    CHECK(del_batch.changed == 1U && del_batch.skipped_locked == 1U);
    CHECK(deep.find("b") != nullptr && deep.find("a2") == nullptr);
    // AI hooks: propose/preview/apply/teach/explain
    const Intent suggestion = deep.propose("pulse", 130, 0);
    CHECK(suggestion.valid && suggestion.physical_output_blocked);
    CHECK(suggestion.profile_id == "a" || suggestion.profile_id == "c");
    CHECK(!deep.propose("missing-style", 130).valid);
    CHECK(!deep.propose("pulse", 10).valid);
    CHECK(!deep.propose("cinema", 90).valid);  // only locked b there
    const Intent preview = deep.preview_apply("c");
    CHECK(preview.valid && preview.confidence > 0.0
          && preview.confidence <= 0.98);
    CHECK(deep.feedback("c").usage_count == 0U);  // preview no mutation
    CHECK(!deep.apply_intent("c", -1).valid);
    CHECK(deep.apply_intent("c", 7).valid);
    CHECK(deep.feedback("c").usage_count == 1U
          && deep.feedback("c").last_used_day == 7);
    CHECK(deep.teach("c", TeachMode::accepted));
    CHECK(deep.teach("c", TeachMode::edited));
    CHECK(deep.feedback("c").accepted == 1U
          && deep.feedback("c").edited == 1U);
    const std::string explain = deep.explain_intent("c");
    CHECK(explain.find("usage=1") != std::string::npos);
    CHECK(explain.find("output=blocked") != std::string::npos);
    CHECK(deep.explain_intent("missing").find("not found")
          != std::string::npos);
    // teach-rejected profiles are never proposed
    CHECK(deep.save({"d", "Delta", "pulse", 130, 90, {"club"}, "n"}));
    CHECK(deep.teach("d", TeachMode::rejected));
    CHECK(deep.propose("pulse", 130).profile_id != "d");
    // stats/diagnostics + report formats
    const Stats stats = deep.stats();
    CHECK(stats.profiles == deep.size() && stats.locked == 1U);
    CHECK(stats.usage_total == 1U && stats.teach_accepted == 1U);
    CHECK(stats.average_bpm > 0.0);
    CHECK(deep.report(ReportFormat::text).find("TX OFF")
          != std::string::npos);
    CHECK(deep.report(ReportFormat::csv).starts_with("id,name,style"));
    CHECK(deep.report(ReportFormat::markdown).find("| id |")
          != std::string::npos);
    // codec locked/favorite round-trip + legacy 8-field decode
    DirectorProfile lf{"lf", "Lock Fav", "pulse", 120, 50,
                       {"club"}, "n", true, true};
    const auto lf_encoded = encode_profile(lf);
    CHECK(lf_encoded.has_value()
          && lf_encoded->ends_with("\t1\t1"));
    const auto lf_decoded = decode_profile(*lf_encoded);
    CHECK(lf_decoded.has_value() && *lf_decoded == lf);
    const auto legacy = decode_profile(
        "DIRPROFILE/1\told\tOld\tpulse\t120\t50\tclub\tn");
    CHECK(legacy.has_value() && !legacy->locked && !legacy->favorite);
    CHECK(!decode_profile(
        "DIRPROFILE/1\told\tOld\tpulse\t120\t50\tclub\tn\t2\t0")
        .has_value());
    // import merge policies
    const std::string deep_export = deep.export_text();
    const ImportSummary skip = deep.import_text(
        deep_export, ImportPolicy::skip_existing);
    CHECK(skip.skipped == deep.size() && skip.rejected == 0U);
    const ImportSummary renamed = deep.import_text(
        deep_export, ImportPolicy::rename_incoming);
    CHECK(renamed.renamed == renamed.imported && renamed.imported > 0U);
    CHECK(deep.find("a-2") != nullptr);
    DirectorData replace_target;
    add_demo_styles(replace_target);
    CHECK(replace_target.save(
        {"a", "Old A", "pulse", 100, 10, {}, "n"}));
    const std::string one =
        "LUMEN-DIRDATA/1\n"
        "DIRPROFILE/1\ta\tNew%20A\tpulse\t140\t90\tclub\tn\t0\t1\n";
    const ImportSummary replaced = replace_target.import_text(
        one, ImportPolicy::replace_existing);
    CHECK(replaced.replaced == 1U
          && replace_target.find("a")->bpm == 140
          && replace_target.find("a")->favorite);
    CHECK(replace_target.set_locked("a", true));
    const ImportSummary locked_replace = replace_target.import_text(
        one, ImportPolicy::replace_existing);
    CHECK(locked_replace.rejected == 1U
          && replace_target.find("a")->bpm == 140);
    // restore order/feedback validation (snapshot envelope)
    CHECK(!deep.restore_order({"a", "b"}));
    CHECK(deep.restore_order(deep.order()));
    CHECK(!deep.restore_feedback("missing", ProfileFeedback{}));
    ProfileFeedback fb;
    fb.usage_count = 3;
    fb.last_used_day = 9;
    CHECK(deep.restore_feedback("a", fb));
    CHECK(deep.feedback("a").usage_count == 3U);

    std::cout << "CHECK " << (failures == 0U ? "PASS " : "FAIL ")
              << checks - failures << "/" << checks << '\n';
    return failures == 0U ? 0 : 1;
}

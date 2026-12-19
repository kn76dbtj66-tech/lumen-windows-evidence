#include "lumen/auddata/auddata.hpp"

#include <chrono>
#include <cstddef>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace {

std::size_t checks = 0;
std::size_t failures = 0;

#define CHECK(expression)                                                   \
    do {                                                                    \
        ++checks;                                                           \
        if (!(expression)) {                                                \
            ++failures;                                                     \
            std::cerr << "CHECK FAIL " << __LINE__ << ": " #expression     \
                      << '\n';                                              \
        }                                                                   \
    } while (false)

using lumen::auddata::AudioDeviceProfile;
using lumen::auddata::AudioDeviceProfileRegistry;
using lumen::auddata::CaptureEntry;
using lumen::auddata::CaptureQuery;
using lumen::auddata::CaptureSort;
using lumen::auddata::Library;
using lumen::auddata::ProfilePreset;
using lumen::auddata::ImportPolicy;
using lumen::auddata::ImportResult;
using lumen::auddata::ProfileFilter;
using lumen::auddata::ProfileRequest;
using lumen::auddata::ProfileSort;
using lumen::auddata::SampleFormat;
using lumen::auddata::TeachFeedback;

AudioDeviceProfile make_profile(std::string id,
                                std::string name,
                                std::string device_id,
                                std::uint32_t rate,
                                std::uint16_t channels,
                                std::uint32_t frames,
                                SampleFormat format) {
    return AudioDeviceProfile{std::move(id), std::move(name),
                              std::move(device_id), rate, channels,
                              frames, format};
}


int bench() {
    using namespace lumen::auddata;
    using Clock = std::chrono::steady_clock;
    for (int n : {1000, 5000}) {
        Library library;
        std::string err;
        for (int i = 0; i < n; ++i) {
            AudioDeviceProfile profile;
            profile.id = "prof-" + std::to_string(i);
            profile.name = "Profile " + std::to_string(i);
            profile.device_id = "demo:dev-" + std::to_string(i % 50);
            profile.sample_rate_hz = 44100 + (i % 4) * 1000;
            profile.channels = static_cast<std::uint16_t>(1 + i % 8);
            profile.buffer_frames = 128 + (i % 8) * 64;
            profile.tags = {"bench", "tag" + std::to_string(i % 17)};
            profile.favorite = i % 10 == 0;
            library.add_profile(std::move(profile), &err);
        }
        const auto run = [&](const char* name, auto fn) {
            const auto t0 = Clock::now();
            fn();
            const double ms = std::chrono::duration<double, std::milli>(
                Clock::now() - t0).count();
            std::cout << "BENCH N=" << n << ' ' << name << ' ' << ms
                      << " ms/op\n";
        };
        run("search", [&] {
            ProfileFilter f; f.text = "prof-99";
            volatile std::size_t x =
                library.search_profiles(f).size(); (void)x; });
        run("registry", [&] {
            volatile std::size_t x = library.search_profiles(
                {}, ProfileSort::registry).size(); (void)x; });
        run("propose", [&] {
            ProfileRequest r; r.purpose = "live"; r.tags = {"bench"};
            volatile int x = propose_profile(library, r).score; (void)x; });
        run("batch", [&] {
            std::vector<std::string> ids;
            for (int i = 0; i < n; i += 10)
                ids.push_back("prof-" + std::to_string(i));
            library.batch_profiles(ids, "add-tag", "benched", 0, &err); });
        run("report-csv", [&] {
            volatile std::size_t x = library.report(1, &err)->size();
            (void)x; });
        std::string exported;
        run("export", [&] { exported = library.export_catalog(); });
        run("import", [&] {
            Library other;
            ImportResult ir;
            other.import_policy(exported, ImportPolicy::Reject, &ir, &err);
        });
    }
    return 0;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--bench") return bench();
    std::string error;
    const AudioDeviceProfile primary =
        make_profile("prof-1", "Studio Mic", "virtual:mic-a", 48000, 2,
                     512, SampleFormat::pcm_s24);

    CHECK(lumen::auddata::validate_profile(primary, &error));
    const std::string encoded = lumen::auddata::encode_profile(primary);
    const auto decoded = lumen::auddata::decode_profile(encoded, &error);
    CHECK(decoded.has_value());
    CHECK(decoded->id == primary.id);
    CHECK(decoded->name == primary.name);
    CHECK(decoded->device_id == primary.device_id);
    CHECK(decoded->sample_format == primary.sample_format);
    CHECK(lumen::auddata::encode_profile(*decoded) == encoded);
    CHECK(!lumen::auddata::decode_profile(
               "AP1\tid\tname\tdevice\t48000\t2\t512\tbad", &error)
               .has_value());

    AudioDeviceProfileRegistry registry;
    CHECK(registry.add(primary, &error));
    CHECK(!registry.add(primary, &error));
    CHECK(registry.find("prof-1") != nullptr);
    CHECK(registry.all().size() == 1);
    AudioDeviceProfile changed =
        make_profile("prof-1", "Updated Mic", "virtual:mic-a", 96000, 2,
                     256, SampleFormat::float_32);
    CHECK(registry.update(changed, &error));
    CHECK(registry.find("prof-1")->name == "Updated Mic");
    CHECK(registry.erase("prof-1", &error));
    CHECK(!registry.erase("prof-1", &error));

    Library library;
    CHECK(library.add_profile(primary, &error));
    ProfilePreset preset{
        "preset-podcast", "Podcast",
        make_profile("template", "Template", "virtual:template", 44100, 1,
                     256, SampleFormat::pcm_s16)};
    CHECK(library.add_preset(preset, &error));
    CHECK(library.find_preset("preset-podcast") != nullptr);
    CHECK(library.apply_preset("preset-podcast", "prof-2", "Broadcast",
                               "virtual:mic-b", &error));
    CHECK(library.profiles().find("prof-2") != nullptr);

    CaptureEntry alpha{"cap-a", "Alpha", "prof-2", 120,
                       "quiet room", {"desk", "live"}};
    CaptureEntry beta{"cap-b", "Beta", "prof-1", 500,
                      "stage take", {"live"}};
    CaptureEntry gamma{"cap-c", "Gamma", "prof-2", 700,
                       "room tone", {"studio"}};
    CHECK(library.add_capture(alpha, &error));
    CHECK(library.add_capture(beta, &error));
    CHECK(library.add_capture(gamma, &error));
    CHECK(!library.add_capture(beta, &error));
    CHECK(library.find_capture("cap-b") != nullptr);
    CHECK(!library.remove_profile("prof-1", &error));

    CaptureQuery query;
    query.text = "bEtA";
    auto results = library.search(query);
    CHECK(results.size() == 1);
    CHECK(results.front().id == "cap-b");

    query = CaptureQuery{};
    query.sort_by = CaptureSort::title;
    results = library.search(query);
    CHECK(results.size() == 3);
    CHECK(results.front().id == "cap-a");

    query = CaptureQuery{};
    query.profile_id = "prof-2";
    query.min_duration_ms = 100;
    query.max_duration_ms = 700;
    query.required_tags = {"studio"};
    results = library.search(query);
    CHECK(results.size() == 1);
    CHECK(results.front().id == "cap-c");

    query = CaptureQuery{};
    query.text = "quiet";
    CHECK(library.search(query).front().id == "cap-a");

    query = CaptureQuery{};
    query.sort_by = CaptureSort::duration_ms;
    query.descending = true;
    results = library.search(query);
    CHECK(results.front().id == "cap-c");

    CaptureEntry revised{"cap-a", "Alpha", "prof-2", 140,
                         "quiet room", {"live", "desk", "live"}};
    CHECK(library.update_capture(revised, &error));
    CHECK(library.find_capture("cap-a")->tags.size() == 2);
    CHECK(!library.add_capture(
        CaptureEntry{"bad", "Bad", "missing-profile", 1, "", {}}, &error));

    const std::string exported = library.export_text();
    const auto imported = Library::import_text(exported, &error);
    CHECK(imported.has_value());
    CHECK(imported->export_text() == exported);
    CHECK(imported->presets().size() == 1);
    CHECK(imported->captures().size() == 3);
    CHECK(!Library::import_text(exported + "X\tbad\n", &error).has_value());
    CHECK(library.remove_capture("cap-b", &error));
    CHECK(library.remove_profile("prof-1", &error));


    // ---- Depth (S21.91) -------------------------------------------
    Library depth;
    AudioDeviceProfile live = make_profile(
        "live-in", "Live Input", "demo:live", 48000, 2, 256,
        SampleFormat::pcm_s24);
    live.tags = {"live", "main"};
    live.note = "front of house";
    live.favorite = true;
    AudioDeviceProfile studio = make_profile(
        "studio-in", "Studio Input", "demo:studio", 96000, 8, 512,
        SampleFormat::float_32);
    studio.tags = {"studio"};
    CHECK(depth.add_profile(live, &error));
    CHECK(depth.add_profile(studio, &error));
    CHECK(depth.registry_order().size() == 2);
    CHECK(depth.registry_order()[0] == "live-in");
    CHECK(depth.move_profile("studio-in", 0, &error));
    CHECK(depth.profile_list()[0].id == "studio-in");
    CHECK(depth.move_profile("studio-in", 1, &error));
    CHECK(!depth.move_profile("studio-in", 9, &error));
    // search filters/sorts
    ProfileFilter filter;
    filter.tag = "live";
    CHECK(depth.search_profiles(filter).size() == 1);
    filter = ProfileFilter{};
    filter.min_rate_hz = 90000;
    CHECK(depth.search_profiles(filter).front().id == "studio-in");
    filter = ProfileFilter{};
    filter.favorites_only = true;
    CHECK(depth.search_profiles(filter).front().id == "live-in");
    filter = ProfileFilter{};
    filter.tags_any = {"studio", "nope"};
    CHECK(depth.search_profiles(filter).size() == 1);
    CHECK(depth.search_profiles({}, ProfileSort::rate).front().id ==
          "live-in");
    CHECK(depth.search_profiles({}, ProfileSort::rate, true).front().id ==
          "studio-in");
    CHECK(depth.search_profiles({}, ProfileSort::favorite).front().id ==
          "live-in");
    // meta + locked-safe
    CHECK(depth.set_tags("studio-in", {"studio", "desk", "studio"}, &error));
    CHECK(depth.profiles().find("studio-in")->tags.size() == 2);
    CHECK(depth.set_note("studio-in", "control room", &error));
    CHECK(depth.set_favorite("studio-in", true, &error));
    CHECK(depth.duplicate_profile("live-in", "live-copy", &error));
    CHECK(depth.registry_order()[1] == "live-copy");
    CHECK(!depth.duplicate_profile("live-in", "live-copy", &error));
    CHECK(depth.rename_profile("live-copy", "live-2", &error));
    CHECK(depth.profiles().find("live-2") != nullptr);
    CHECK(depth.add_capture(
        CaptureEntry{"cap-live", "Live take", "live-in", 60000,
                     "demo", {"live"}}, &error));
    CHECK(depth.rename_profile("live-in", "live-main", &error));
    CHECK(depth.find_capture("cap-live")->profile_id == "live-main");
    CHECK(depth.rename_profile("live-main", "live-in", &error));
    CHECK(depth.set_locked("live-in", true, &error));
    CHECK(!depth.set_note("live-in", "nope", &error));
    CHECK(!depth.set_tags("live-in", {"x"}, &error));
    CHECK(!depth.set_favorite("live-in", false, &error));
    CHECK(!depth.move_profile("live-in", 1, &error));
    CHECK(!depth.rename_profile("live-in", "live-x", &error));
    CHECK(!depth.duplicate_profile("live-in", "live-x", &error));
    CHECK(!depth.remove_profile("live-in", &error));
    AudioDeviceProfile edited = *depth.profiles().find("live-in");
    edited.name = "Edited";
    CHECK(!depth.update_profile(edited, &error));
    CHECK(depth.update_profile(*depth.profiles().find("live-in"), &error));
    CHECK(depth.set_locked("live-in", false, &error));
    // preset depth + user template from profile
    CHECK(depth.add_preset_from_profile("tpl-live", "Live template",
                                        "live-in", &error));
    CHECK(depth.find_preset("tpl-live") != nullptr);
    CHECK(depth.find_preset("tpl-live")->profile.sample_rate_hz == 48000);
    CHECK(depth.set_preset_note("tpl-live", "user template", &error));
    CHECK(depth.set_preset_favorite("tpl-live", true, &error));
    CHECK(depth.duplicate_preset("tpl-live", "tpl-copy", &error));
    CHECK(depth.rename_preset("tpl-copy", "Copy template", &error));
    CHECK(depth.move_preset("tpl-copy", 0, &error));
    CHECK(depth.preset_order()[0] == "tpl-copy");
    CHECK(depth.set_preset_locked("tpl-live", true, &error));
    CHECK(!depth.remove_preset("tpl-live", &error));
    CHECK(!depth.rename_preset("tpl-live", "Nope", &error));
    CHECK(depth.set_preset_locked("tpl-live", false, &error));
    CHECK(depth.apply_preset("tpl-live", "applied-in", "Applied",
                             "demo:applied", &error));
    CHECK(depth.profiles().find("applied-in")->favorite);
    // capture depth
    CHECK(depth.set_capture_favorite("cap-live", true, &error));
    CHECK(depth.duplicate_capture("cap-live", "cap-copy", &error));
    CHECK(depth.rename_capture("cap-copy", "cap-2", &error));
    CHECK(depth.move_capture("cap-2", 0, &error));
    CHECK(depth.capture_order()[0] == "cap-2");
    CaptureQuery fav_query;
    fav_query.favorites_only = true;
    CHECK(depth.search(fav_query).size() == 2);
    CaptureQuery reg_query;
    reg_query.sort_by = CaptureSort::registry;
    CHECK(depth.search(reg_query).front().id == "cap-2");
    CHECK(depth.set_capture_locked("cap-live", true, &error));
    CHECK(!depth.remove_capture("cap-live", &error));
    CHECK(depth.set_capture_locked("cap-live", false, &error));
    // batch counted locked-safe incl. buffer ops + delete guard
    CHECK(depth.set_locked("studio-in", true, &error));
    auto batch = depth.batch_profiles(
        {"live-in", "studio-in", "missing", "live-in"},
        "add-tag", "show", 0, &error);
    CHECK(batch.valid && batch.changed == 1 && batch.locked == 1 &&
          batch.missing == 1 && batch.skipped == 1);
    batch = depth.batch_profiles({"live-in", "live-2"},
                                 "shift-buffer-frames", "", 128, &error);
    CHECK(batch.changed == 2);
    CHECK(depth.profiles().find("live-in")->buffer_frames == 384);
    batch = depth.batch_profiles({"live-in"}, "set-buffer-frames", "",
                                 256, &error);
    CHECK(batch.changed == 1);
    batch = depth.batch_profiles({"live-in"}, "set-buffer-frames", "",
                                 8, &error);
    CHECK(!batch.valid);
    batch = depth.batch_profiles({"live-in", "applied-in"},
                                 "delete", "", 0, &error);
    CHECK(batch.changed == 1 && batch.skipped == 1);
    CHECK(depth.profiles().find("live-in") != nullptr);
    batch = depth.batch_profiles({"live-2"}, "prefix-name", ">> ", 0,
                                 &error);
    CHECK(batch.changed == 1);
    CHECK(depth.profiles().find("live-2")->name.rfind(">> ", 0) == 0);
    batch = depth.batch_profiles({"live-2"}, "bogus", "", 0, &error);
    CHECK(!batch.valid);
    CHECK(depth.set_locked("studio-in", false, &error));
    // stats/report
    const auto stats = depth.stats();
    CHECK(stats.profiles == depth.profile_list().size());
    CHECK(stats.favorites >= 2);
    CHECK(depth.favorite_tag_hits({"live"}) >= 1);
    const auto report_text = depth.report(0, &error);
    CHECK(report_text.has_value());
    CHECK(report_text->find("noAudioDevice=1 txOff=1") !=
          std::string::npos);
    const auto report_csv = depth.report(1, &error);
    CHECK(report_csv.has_value());
    CHECK(report_csv->rfind("id,name,device_id", 0) == 0);
    const auto report_md = depth.report(2, &error);
    CHECK(report_md.has_value());
    CHECK(report_md->find("| id |") != std::string::npos);
    CHECK(!depth.report(9, &error).has_value());
    // codec v2 roundtrip meta+order+safety; v1 decodes; txOff false refused
    const std::string catalog = depth.export_catalog();
    CHECK(catalog.rfind("LUMEN_AUDDATA/2\nS|noAudioDevice=1|txOff=1\n",
                        0) == 0);
    Library restored_lib;
    CHECK(restored_lib.import_catalog(catalog, &error));
    CHECK(restored_lib.export_catalog() == catalog);
    CHECK(restored_lib.registry_order() == depth.registry_order());
    CHECK(restored_lib.profiles().find("live-in")->favorite);
    CHECK(restored_lib.find_preset("tpl-live")->note == "user template");
    std::string bad_safety = catalog;
    const auto safety_at = bad_safety.find("txOff=1");
    bad_safety.replace(safety_at, 7, "txOff=0");
    Library refused;
    CHECK(!refused.import_catalog(bad_safety, &error));
    Library v1;
    CHECK(v1.import_catalog(depth.export_text(), &error));
    CHECK(v1.profile_list().size() == depth.profile_list().size());
    // import policies
    ImportResult import_result;
    Library merged = depth;
    CHECK(!merged.import_policy(catalog, ImportPolicy::Reject,
                                &import_result, &error));
    CHECK(merged.import_policy(catalog, ImportPolicy::SkipExisting,
                               &import_result, &error));
    CHECK(import_result.added == 0 && import_result.skipped > 0);
    CHECK(merged.import_policy(catalog, ImportPolicy::RenameIncoming,
                               &import_result, &error));
    CHECK(import_result.renamed > 0);
    CHECK(merged.profiles().find("live-in-imported") != nullptr);
    CHECK(merged.find_capture("cap-live-imported") != nullptr);
    CHECK(merged.find_capture("cap-live-imported")->profile_id ==
          "live-in-imported");
    Library replace_lib;
    CHECK(replace_lib.import_catalog(catalog, &error));
    Library changed_lib = depth;
    CHECK(changed_lib.set_note("live-in", "changed note", &error));
    CHECK(replace_lib.import_policy(changed_lib.export_catalog(),
                                    ImportPolicy::ReplaceUnlocked,
                                    &import_result, &error));
    CHECK(import_result.replaced >= 1);
    CHECK(replace_lib.profiles().find("live-in")->note ==
          "changed note");
    // AI propose/preview/teach: registry data only
    ProfileRequest request;
    request.purpose = "live";
    request.tags = {"live"};
    request.favorite = true;
    const auto proposal = lumen::auddata::propose_profile(depth, request);
    CHECK(proposal.valid);
    CHECK(proposal.profile.sample_rate_hz == 48000);
    CHECK(proposal.score > 50);
    CHECK(proposal.explain.find("output blocked") != std::string::npos);
    CHECK(lumen::auddata::preview_profile(depth, proposal.profile)
              .rfind("ok:", 0) == 0);
    CHECK(depth.add_profile(proposal.profile, &error));
    CHECK(lumen::auddata::preview_profile(depth, proposal.profile)
              .find("duplicate") != std::string::npos);
    TeachFeedback teach;
    teach.rejected = 1;
    teach.rejected_signatures = {
        lumen::auddata::profile_signature(proposal.profile)};
    const auto variant =
        lumen::auddata::propose_profile(depth, request, teach);
    CHECK(variant.valid);
    CHECK(variant.profile.buffer_frames !=
          proposal.profile.buffer_frames);
    ProfileRequest unknown;
    unknown.purpose = "whatever";
    CHECK(lumen::auddata::propose_profile(depth, unknown).valid);

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
    } else {
        std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks
                  << '\n';
    }
    return failures == 0 ? 0 : 1;
}

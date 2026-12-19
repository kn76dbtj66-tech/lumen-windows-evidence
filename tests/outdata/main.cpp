#include "lumen/outdata/outdata.hpp"

#include <chrono>
#include <iostream>
#include <string>

using namespace lumen::outdata;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            std::cerr << "CHECK FAIL " << checks << ": " #expression "\n";    \
            return 1;                                                         \
        }                                                                     \
    } while (false)

int main(int argc, char** argv) {
    int checks = 0;

    Document document;
    CHECK(!document.output_enabled);
    CHECK(register_universe(document, {1, "Studio"}));
    CHECK(register_universe(document, {2, "Warehouse"}));
    CHECK(!register_universe(document, {1, "Duplicate"}));
    CHECK(register_universe(document, {3, "Unused"}));
    CHECK(unregister_universe(document, 3));

    Profile alpha{"p-alpha", "Alpha Fixture", 1, ByteOrder::BigEndian,
                  {{"coarse", 1, 2}, {"strobe", 3, 1}}};
    Profile beta{"p-beta", "Beta Fixture", 2, ByteOrder::LittleEndian,
                 {{"pan", 1, 2}}};
    document.profiles = {alpha, beta};
    CHECK(!unregister_universe(document, 1));
    document.presets.push_back(
        {"pr-basic", "Basic", "p-alpha",
         ChannelValues{{"coarse", 0x1234}, {"strobe", 0}}});
    document.templates.push_back(
        {"t-basic", "Basic Layout", ByteOrder::BigEndian,
         {{"coarse", 1, 2}, {"strobe", 3, 1}}});

    Profile templated = beta;
    CHECK(apply_template(templated, document.templates.front()));
    CHECK(templated.id == "p-beta" && templated.universe_id == 2 &&
          templated.byte_order == ByteOrder::BigEndian);

    ProfileQuery query;
    query.text = "fixture";
    const auto matches = search_profiles(document, query);
    CHECK(matches.size() == 2);
    CHECK(matches.front().id == "p-alpha");

    query.universe_id = 2;
    const auto filtered = search_profiles(document, query);
    CHECK(filtered.size() == 1 && filtered.front().id == "p-beta");

    query.text.clear();
    query.universe_id.reset();
    query.sort_by = SortField::Id;
    query.descending = true;
    const auto sorted = search_profiles(document, query);
    CHECK(sorted.front().id == "p-beta");

    std::string encoded;
    CHECK(export_document(document, encoded));
    std::string encoded_again;
    CHECK(export_document(document, encoded_again));
    CHECK(encoded == encoded_again);

    set_output_enabled(document, true);
    CHECK(export_document(document, encoded));
    CHECK(encoded.find("safety\t0") != std::string::npos);

    Document imported;
    CHECK(import_document(encoded, imported));
    CHECK(!imported.output_enabled);
    std::string round_trip;
    CHECK(export_document(imported, round_trip));
    CHECK(round_trip == encoded);

    EncodedProfile bytes;
    const ChannelValues values{{"coarse", 0x1234}, {"strobe", 200}};
    CHECK(encode_profile(alpha, values, bytes));
    CHECK(bytes.slots[0] == 0x12 && bytes.slots[1] == 0x34);
    CHECK(bytes.slots[2] == 200);

    ChannelValues decoded;
    CHECK(decode_profile(alpha, bytes, decoded));
    CHECK(decoded == values);
    CHECK(!encode_profile(alpha, ChannelValues{{"coarse", 1}}, bytes));

    Profile overlap = alpha;
    overlap.channels[1].slot = 2;
    CHECK(!encode_profile(overlap, values, bytes));

    Document sentinel;
    sentinel.output_enabled = true;
    sentinel.universes.push_back({9, "Keep"});
    const std::string unsafe = "LUMEN-OUTDATA\t1\nsafety\t1\n";
    CHECK(!import_document(unsafe, sentinel));
    CHECK(sentinel.output_enabled && sentinel.universes.size() == 1);

    // ---- Depth S25.91 ----
    Document d;
    CHECK(register_universe(d, {1, "Studio"}));
    CHECK(register_universe(d, {2, "Warehouse"}));
    CHECK(register_universe(d, {3, "Empty"}));
    Profile a{"a", "Alpha", 1, ByteOrder::BigEndian,
              {{"dimmer", 1, 1}, {"strobe", 2, 1}}, {"show"}, false, true, "note a"};
    Profile b{"b", "Beta", 2, ByteOrder::LittleEndian,
              {{"pan", 1, 2}}, {"moving"}, false, false, ""};
    Profile c{"c", "Alpha", 2, ByteOrder::BigEndian,
              {{"dimmer", 500, 1}}, {}, false, false, ""};
    d.profiles = {a, b, c};
    d.profile_order = {"c", "a", "b"};
    d.presets.push_back({"pr-a", "A preset", "a",
                         ChannelValues{{"dimmer", 10}}});
    CHECK(validate(d));
    // search filters/sorts
    ProfileQuery q; q.sort_by = SortField::Registry;
    CHECK(search_profiles(d, q).front().id == "c");
    q = ProfileQuery{}; q.favorites_only = true;
    CHECK(search_profiles(d, q).size() == 1);
    q = ProfileQuery{}; q.tag = "SHOW";
    CHECK(search_profiles(d, q).size() == 1);
    q = ProfileQuery{}; q.text = "strobe";
    CHECK(search_profiles(d, q).front().id == "a");
    q = ProfileQuery{}; q.sort_by = SortField::Channels;
    CHECK(search_profiles(d, q).front().channels.size() == 1);
    // locked-safe meta/move/rename/duplicate
    CHECK(set_locked(d, "a", true));
    CHECK(!set_favorite(d, "a", false));
    CHECK(!set_note(d, "a", "x"));
    CHECK(!set_tags(d, "a", {"x"}));
    CHECK(!move_profile(d, "a", 0));
    CHECK(!rename_profile(d, "a", "a2"));
    q = ProfileQuery{}; q.locked_only = true;
    CHECK(search_profiles(d, q).size() == 1);
    CHECK(set_locked(d, "a", false)); // explicit unlock reaches locked
    CHECK(set_note(d, "a", "updated"));
    CHECK(!set_note(d, "missing", "x"));
    CHECK(set_tags(d, "b", {"moving", "show"}));
    CHECK(!set_tags(d, "b", {"bad tag!"}));
    CHECK(move_profile(d, "b", 0));
    CHECK(registry_order(d).front() == "b");
    CHECK(rename_profile(d, "a", "a2"));
    CHECK(d.presets.front().profile_id == "a2");
    CHECK(!rename_profile(d, "a2", "b"));
    const auto dup = duplicate_profile(d, "a2", "a-copy");
    CHECK(dup && !dup->locked && dup->favorite);
    CHECK(!duplicate_profile(d, "a2", "b"));
    // batch counted locked/referenced/missing/skipped
    CHECK(set_locked(d, "c", true));
    BatchResult batch = batch_profiles(
        d, {"a2", "b", "c", "missing", "b"}, "add-tag", "bench", 0);
    CHECK(batch.valid && batch.changed == 2 && batch.locked == 1 &&
          batch.missing == 1 && batch.skipped == 1);
    batch = batch_profiles(d, {"a2", "a-copy"}, "delete", "", 0);
    CHECK(batch.valid && batch.changed == 1 && batch.skipped == 1);
    batch = batch_profiles(d, {"b"}, "set-universe", "", 1);
    CHECK(batch.valid && batch.changed == 1);
    batch = batch_profiles(d, {"b"}, "set-universe", "", 99);
    CHECK(!batch.valid);
    batch = batch_profiles(d, {"b"}, "bogus-op", "", 0);
    CHECK(!batch.valid);
    batch = batch_profiles(d, {"c"}, "lock", "", 0);
    CHECK(batch.valid && batch.changed == 1);
    // stats/diagnostics/report
    const OutputStats summary = stats(d);
    CHECK(summary.profiles == 3 && summary.favorites == 1);
    CHECK(summary.issue_count >= 3); // empty U, partial preset, dup name/untagged
    const auto text_report = report(d, 0);
    CHECK(text_report && text_report->find("Output OFF") != std::string::npos);
    const auto csv_report = report(d, 1);
    CHECK(csv_report && csv_report->rfind("id,name,universe", 0) == 0);
    const auto md_report = report(d, 2);
    CHECK(md_report && md_report->rfind("# LUMEN", 0) == 0);
    CHECK(!report(d, 9));
    // user templates
    CHECK(add_template_from_profile(d, "t-user", "User layout", "a2"));
    CHECK(!add_template_from_profile(d, "t-user", "Dup", "a2"));
    CHECK(rename_template(d, "t-user", "Renamed layout"));
    Profile created;
    CHECK(instantiate_template(d, "t-user", "from-tpl", "From template", 2,
                               &created));
    CHECK(created.channels.size() == 2 && created.universe_id == 2);
    CHECK(!instantiate_template(d, "t-user", "from-tpl", "Dup", 2));
    CHECK(!instantiate_template(d, "t-user", "x", "Bad universe", 99));
    // codec v2 meta/order + v1 decode + safety refusal
    std::string v2;
    CHECK(export_document(d, v2));
    CHECK(v2.rfind("LUMEN-OUTDATA\t2\nsafety\t0\n", 0) == 0);
    Document restored;
    CHECK(import_document(v2, restored));
    CHECK(!restored.output_enabled);
    CHECK(registry_order(restored) == registry_order(d));
    CHECK(search_profiles(restored, ProfileQuery{}).size() ==
          d.profiles.size());
    const std::string v1 =
        "LUMEN-OUTDATA\t1\nsafety\t0\nU\t1\tStudio\n"
        "P\tp1\tLegacy\t1\tB\nC\tp1\tdimmer\t1\t1\n";
    Document legacy;
    CHECK(import_document(v1, legacy));
    CHECK(legacy.profiles.size() == 1 && !legacy.profiles[0].locked);
    Document sentinel2 = d;
    CHECK(!import_document("LUMEN-OUTDATA\t2\nsafety\t1\n", sentinel2));
    CHECK(sentinel2.profiles.size() == d.profiles.size());
    // import policies
    ImportResult import_counts;
    Document merge_target = d;
    CHECK(!import_policy(v2, merge_target, ImportPolicy::Reject, &import_counts));
    CHECK(merge_target.profiles.size() == d.profiles.size());
    CHECK(import_policy(v2, merge_target, ImportPolicy::SkipExisting,
                        &import_counts));
    CHECK(import_counts.valid && import_counts.skipped > 0 && import_counts.added == 0);
    CHECK(set_locked(merge_target, "a2", true));
    CHECK(import_policy(v2, merge_target, ImportPolicy::ReplaceUnlocked,
                        &import_counts));
    CHECK(import_counts.valid && import_counts.replaced > 0 && import_counts.skipped > 0);
    const std::size_t before_rename = merge_target.profiles.size();
    CHECK(import_policy(v2, merge_target, ImportPolicy::RenameIncoming,
                        &import_counts));
    CHECK(import_counts.valid && import_counts.renamed > 0 &&
          merge_target.profiles.size() > before_rename);
    CHECK(!merge_target.output_enabled);
    CHECK(validate(merge_target));
    // AI hooks 6/6: propose/preview/apply/teach/explain, output OFF
    ProfileRequest request;
    request.purpose = "moving head";
    request.tags = {"show"};
    const ProfileProposal proposal = propose_profile(d, request);
    CHECK(proposal.valid && proposal.score > 50);
    CHECK(proposal.profile.channels.size() == 4);
    CHECK(proposal.explain.find("output OFF") != std::string::npos);
    CHECK(preview_profile(d, proposal.profile).find("preview valid") == 0);
    TeachFeedback teach;
    teach.rejected = 1;
    teach.rejected_signatures.push_back(profile_signature(proposal.profile));
    const ProfileProposal variant = propose_profile(d, request, teach);
    CHECK(variant.valid &&
          profile_signature(variant.profile) !=
              profile_signature(proposal.profile));
    ProfileRequest rgb; rgb.purpose = "rgbw wash";
    CHECK(propose_profile(d, rgb).profile.channels.size() == 5);
    ProfileRequest unknown; unknown.purpose = "xyz";
    CHECK(propose_profile(d, unknown).valid);
    Document applied = d;
    applied.profiles.push_back(proposal.profile);
    applied.profile_order.push_back(proposal.profile.id);
    CHECK(validate(applied) && !applied.output_enabled);

    if (argc > 1 && std::string(argv[1]) == "--bench") {
        using Clock = std::chrono::steady_clock;
        const auto bench = [](const char* label, int reps, auto&& fn) {
            const auto t0 = Clock::now();
            for (int i = 0; i < reps; ++i) fn();
            const double ms = std::chrono::duration<double, std::milli>(
                Clock::now() - t0).count();
            std::cout << "BENCH " << label << ' ' << (ms / reps)
                      << " ms/op (" << reps << " reps)\n";
        };
        for (const std::size_t n : {1000U, 5000U}) {
            Document big;
            for (std::uint16_t u = 1; u <= 32; ++u)
                register_universe(big, {u, "U" + std::to_string(u)});
            for (std::size_t i = 0; i < n; ++i) {
                Profile p;
                p.id = "p" + std::to_string(i);
                p.name = "Fixture " + std::to_string(i);
                p.universe_id = static_cast<std::uint16_t>(i % 32 + 1);
                p.channels = {{"dimmer", 1, 1}, {"pan", 2, 2},
                              {"strobe", 4, 1}};
                p.tags = {"show", "moving"};
                p.favorite = i % 10 == 0;
                big.profiles.push_back(p);
                big.profile_order.push_back(p.id);
            }
            const std::string tag = "N=" + std::to_string(n) + " ";
            bench((tag + "search-show").c_str(), 20, [&] {
                ProfileQuery query; query.text = "show";
                volatile std::size_t hits =
                    search_profiles(big, query).size(); (void)hits;
            });
            bench((tag + "registry").c_str(), 20, [&] {
                ProfileQuery query; query.sort_by = SortField::Registry;
                volatile std::size_t hits =
                    search_profiles(big, query).size(); (void)hits;
            });
            bench((tag + "propose").c_str(), 100, [&] {
                ProfileRequest r; r.purpose = "moving";
                r.tags = {"show"};
                volatile bool ok = propose_profile(big, r).valid; (void)ok;
            });
            std::vector<std::string> ids;
            for (std::size_t i = 0; i < n; ++i)
                ids.push_back("p" + std::to_string(i));
            bench((tag + "batch-add-tag").c_str(), 1, [&] {
                volatile std::size_t changed =
                    batch_profiles(big, ids, "add-tag", "bench", 0).changed;
                (void)changed;
            });
            bench((tag + "report-csv").c_str(), 5, [&] {
                volatile std::size_t bytes = report(big, 1)->size();
                (void)bytes;
            });
            std::string exported;
            bench((tag + "export").c_str(), 5, [&] {
                export_document(big, exported);
            });
            bench((tag + "import").c_str(), 5, [&] {
                Document copy;
                volatile bool ok = import_document(exported, copy);
                (void)ok;
            });
        }
    }

    std::cout << "CHECK PASS " << checks << "/" << checks << "\n";
    return 0;
}

#include "lumen/userdata/userdata.hpp"

#include <algorithm>
#include <chrono>
#include <iostream>
#include <string>
#include <string_view>

namespace {

std::size_t checks = 0;
std::size_t failures = 0;

void check(bool condition, std::string_view label) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << label << '\n';
    }
}

} // namespace

int main(int argc, char** argv) {
    using namespace lumen::userdata;

    Store store;
    const Profile profile{"u2", "Zed", "en", "dark", {"operator", "show"},
                          {{"accent", "cyan"}}};
    check(store.put_profile(profile), "insert profile");
    check(store.find_profile("u2") ==
              std::optional<Profile>{profile},
          "profile lookup");

    const ProfileTemplate preset{"stage", "Stage", "en", "indigo",
                                 {"artist", "show"}, {{"accent", "violet"}}};
    check(store.put_template(preset), "insert template");
    check(store.apply_template("u2", "stage"), "apply template");
    const auto updated = store.find_profile("u2");
    check(updated.has_value() && updated->theme == "indigo" &&
              updated->preferences.at("accent") == "violet",
          "template updates profile settings");

    const Profile second{"u1", "Alice", "en", "dark", {"show"}, {}};
    check(store.put_profile(second), "insert second profile");

    const auto filtered =
        store.search(ProfileFilter{"zed", "en", "show"}, ProfileSort::id);
    check(filtered.size() == 1U && filtered.front().id == "u2",
          "case-insensitive profile search and filters");

    const auto sorted =
        store.search(ProfileFilter{"", "en", "show"},
                     ProfileSort::display_name);
    check(sorted.size() == 2U && sorted.front().id == "u1" &&
              sorted.back().id == "u2",
          "profile sort");
    const auto descending =
        store.search(ProfileFilter{"", "en", "show"},
                     ProfileSort::display_name, false);
    check(descending.size() == 2U && descending.front().id == "u2",
          "descending profile sort");

    const Profile bad{"u3", "Bad", "en", "dark", {}, {{"password", "x"}}};
    check(!store.put_profile(bad), "reject credential-like preference key");
    check(!store.find_profile("u3"), "rejected profile was not stored");

    const Session session{"s1", "u2", "2026-12-18T10:00:00Z",
                          "2026-12-18T10:05:00Z"};
    check(store.put_session(session), "insert session");
    check(store.find_session("s1") == std::optional<Session>{session},
          "session lookup");
    check(!store.put_session(
              Session{"s2", "missing", "2026-12-18T10:00:00Z",
                      "2026-12-18T10:05:00Z"}),
          "reject session for missing profile");

    const auto current = store.find_profile("u2");
    check(current.has_value(), "profile exists for codec");
    const std::string encoded_profile =
        current ? Store::encode_profile(*current) : std::string{};
    const auto decoded_profile = Store::decode_profile(encoded_profile);
    check(current && decoded_profile && *decoded_profile == *current,
          "profile encode and decode round trip");

    const std::string exported = store.export_data();
    Store imported;
    check(imported.import_data(exported), "import exported data");
    check(imported.export_data() == exported, "canonical export round trip");
    check(imported.profile_count() == 2U && imported.session_count() == 1U,
          "imported registry and session state");

    const std::string before_bad_import = imported.export_data();
    check(!imported.import_data("invalid\n"), "reject unsupported import");
    check(imported.export_data() == before_bad_import,
          "failed import leaves state unchanged");

    check(store.template_count() == 1U &&
              store.templates().front().id == "stage",
          "template registry accessor");
    check(store.sessions().size() == 1U &&
              store.sessions().front().id == "s1",
          "session registry accessor");
    check(!store.put_session(
              Session{"s3", "u2", "2026-12-18 10:00:00",
                      "2026-12-18T10:05:00Z"}),
          "reject non-ISO session timestamp");
    check(!store.put_session(
              Session{"s3", "u2", "2026-12-18T10:05:00Z",
                      "2026-12-18T10:00:00Z"}),
          "reject session last_seen before started");
    check(!store.erase_profile("u2"), "cannot erase profile with session");
    check(store.erase_session("s1"), "erase session");
    check(store.erase_profile("u2"), "erase unreferenced profile");
    check(store.erase_template("stage"), "erase template");

    // ---- Depth S27.91 ----
    Store d;
    check(d.put_profile({"a","Anna","it","photon-dark",{"operator"},{{"accent","cyan"}}}), "depth put a");
    check(d.put_profile({"b","Bruno","en","dark",{"guest"},{{"accent","indigo"}}}), "depth put b");
    check(d.put_profile({"c","Carla","it","dark",{}, {}}), "depth put c");
    check(d.registry_order() == std::vector<std::string>({"a","b","c"}), "registry order insertion");
    check(d.set_favorite("a", true) && d.set_note("a", "nota"), "favorite+note");
    check(d.set_locked("a", true), "lock a");
    check(!d.put_profile({"a","Anna2","it","dark",{}, {}}), "locked edit refused");
    check(!d.erase_profile("a"), "locked erase refused");
    check(!d.set_note("a", "x") && !d.set_favorite("a", false), "locked note/favorite refused");
    check(!d.move("a", 2) && !d.rename_id("a", "a2"), "locked move/rename refused");
    check(d.put_template({"t1","T","fr","indigo",{"artist"},{{"accent","violet"}}}), "depth template");
    check(!d.apply_template("a", "t1"), "locked apply-template refused");
    check(d.set_locked("a", false), "explicit unlock reaches locked");
    check(d.apply_template("a", "t1") && d.find_profile("a")->locale == "fr"
          && d.find_profile("a")->favorite, "apply template keeps meta");
    check(d.move("c", 0) && d.registry_order().front() == "c", "move registry order");
    check(d.put_session({"s1","b","2026-12-18T09:00:00Z","2026-12-18T09:05:00Z"}), "depth session");
    const auto dup = d.duplicate("b", "b-copy");
    check(dup && !dup->locked && d.session_count() == 1U, "duplicate unlocked, sessions not copied");
    check(!d.duplicate("b", "b"), "duplicate existing refused");
    check(d.rename_id("b", "b2") && d.find_session("s1")->profile_id == "b2",
          "rename updates session refs");
    check(d.add_template_from_profile("t-user", "Da Anna", "a"), "template from profile");
    check(!d.add_template_from_profile("t-user", "X", "a"), "template duplicate refused");
    check(d.rename_template("t-user", "Utente"), "rename template");
    Profile created;
    check(d.instantiate_template("t-user", "d1", "Dario", &created)
          && created.locale == "fr", "instantiate template as profile");
    check(!d.instantiate_template("t-user", "d1", "X"), "instantiate duplicate refused");
    // batch counted locked/missing/skipped/dedupe/referenced
    check(d.set_locked("c", true), "lock c for batch");
    BatchResult br = d.batch({"a","c","ghost","a","b2"}, "add-tag", "show", 0);
    check(br.valid && br.changed == 2U && br.locked == 1U && br.missing == 1U
          && br.skipped == 1U, "batch add-tag counted");
    br = d.batch({"a"}, "add-tag", "show", 0);
    check(br.skipped == 1U && br.changed == 0U, "batch existing tag skipped");
    br = d.batch({"b2","c","d1"}, "delete", "", 0);
    check(br.changed == 1U && br.locked == 1U && br.skipped == 1U,
          "batch delete referenced/locked safe");
    br = d.batch({"c"}, "lock", "", 0);
    check(br.changed == 1U && !d.find_profile("c")->locked, "batch unlock reaches locked");
    check(!d.batch({"a"}, "bogus", "", 0).valid, "batch unknown op invalid");
    check(d.batch({"a","c"}, "prefix-name", "Op ", 0).changed == 2U, "batch prefix");
    check(d.batch({"a"}, "set-theme", "photon-dark", 0).changed == 1U, "batch set-theme");
    check(d.batch({"a"}, "remove-tag", "show", 0).changed == 1U, "batch remove-tag");
    // search filters/sort depth
    ProfileFilter ff; ff.favorites_only = true;
    check(d.search(ff).size() == 1U, "search favorites only");
    ProfileFilter fs; fs.has_sessions_only = true;
    check(d.search(fs).size() == 1U && d.search(fs).front().id == "b2",
          "search has-sessions only");
    check(d.search(ProfileFilter{}, ProfileSort::registry).front().id
          == d.registry_order().front(), "search registry sort");
    check(d.search(ProfileFilter{}, ProfileSort::favorite).front().favorite,
          "search favorite sort");
    check(d.search(ProfileFilter{}, ProfileSort::theme).size() == d.profile_count(),
          "search theme sort");
    // stats/report
    const UserStats st = d.stats();
    check(st.profiles == d.profile_count() && st.favorites == 1U
          && st.issue_count == st.diagnostics.size(), "stats counts");
    const auto rep0 = d.report(0); const auto rep1 = d.report(1);
    const auto rep2 = d.report(2);
    check(rep0 && rep0->find("no credentials") != std::string::npos, "report text honest");
    check(rep1 && rep1->rfind("id,display_name", 0) == 0U, "report csv header");
    check(rep2 && rep2->find("| id |") != std::string::npos, "report markdown");
    check(!d.report(9), "report format refused");
    // codec v2 meta+order, v1 decode
    const std::string exp2 = d.export_data();
    check(exp2.rfind("LUMEN-USERDATA-2\n", 0) == 0U, "codec v2 header");
    Store restored2;
    check(restored2.import_data(exp2) && restored2.export_data() == exp2
          && restored2.registry_order() == d.registry_order()
          && restored2.find_profile("a")->favorite
          && restored2.find_profile("a")->note == "nota", "codec v2 round trip meta+order");
    Store legacy;
    check(legacy.import_data("LUMEN-USERDATA-1\n"), "codec v1 empty decodes");
    const std::string prof2 = Store::encode_profile(*d.find_profile("a"));
    check(prof2.rfind("LUMEN-PROFILE-2\n", 0) == 0U
          && Store::decode_profile(prof2) == d.find_profile("a"),
          "profile codec v2 round trip");
    // import policies atomic
    Store src;
    src.put_profile({"a","Incoming","en","dark",{"guest"},{{"accent","amber"}}});
    src.put_profile({"new","Nuovo","it","dark",{}, {}});
    src.put_session({"s1","new","2026-12-18T10:00:00Z","2026-12-18T10:05:00Z"});
    src.put_session({"s-new","a","2026-12-18T10:00:00Z","2026-12-18T10:05:00Z"});
    const std::string incoming = src.export_data();
    const std::string before_reject = d.export_data();
    ImportResult ir;
    check(!d.import_policy(incoming, ImportPolicy::Reject, &ir)
          && d.export_data() == before_reject, "import reject atomic");
    check(d.set_locked("a", true), "lock a for import replace");
    check(d.import_policy(incoming, ImportPolicy::ReplaceUnlocked, &ir)
          && ir.added >= 1U && d.find_profile("a")->display_name != "Incoming",
          "import replace-unlocked keeps locked");
    check(d.import_policy(incoming, ImportPolicy::SkipExisting, &ir)
          && ir.skipped >= 1U, "import skip existing counted");
    const std::size_t profiles_before_rename = d.profile_count();
    check(d.import_policy(incoming, ImportPolicy::RenameIncoming, &ir)
          && ir.renamed >= 1U && d.profile_count() > profiles_before_rename,
          "import rename incoming");
    check(!d.import_policy("garbage\n", ImportPolicy::SkipExisting, &ir),
          "import garbage refused");
    // credential keys depth
    check(!d.put_profile({"bad","Bad","it","dark",{},{{"auth_token","x"}}}),
          "auth_token preference refused");
    check(!d.put_profile({"bad","Bad","it","dark",{},{{"cookie","x"}}}),
          "cookie preference refused");
    // AI 6/6 propose/preview/teach/explain
    ProfileRequest req; req.purpose = "operator"; req.tags = {"show"};
    req.locale = "it"; req.favorite = true;
    ProfileProposal prop = propose_profile(d, req);
    check(prop.valid && prop.score > 0 && !prop.rationale.empty()
          && prop.explain.find("TX OFF") != std::string::npos
          && prop.explain.find("no credential") != std::string::npos,
          "AI propose scored+explain");
    check(preview_profile(d, prop.profile).find("valid new profile") == 0U,
          "AI preview valid");
    Profile dupe = prop.profile; dupe.id = "a";
    check(preview_profile(d, dupe).find("duplicate") == 0U, "AI preview duplicate");
    TeachFeedback teach; teach.rejected_signatures.push_back(
        profile_signature(prop.profile));
    ProfileProposal variant = propose_profile(d, req, teach);
    check(variant.valid && profile_signature(variant.profile)
          != profile_signature(prop.profile), "AI teach-rejected variant shifts");
    ProfileRequest guest; guest.purpose = "guest"; guest.locale = "en";
    check(propose_profile(d, guest).valid, "AI guest recipe");
    ProfileRequest unknown; unknown.purpose = "xyz"; unknown.locale = "fr";
    check(propose_profile(d, unknown).valid, "AI custom fallback recipe");
    check(d.put_profile(prop.profile), "AI apply validated insert");
    check(d.session_count() >= 1U
          && std::none_of(d.sessions().begin(), d.sessions().end(),
              [&](const Session& s){ return s.profile_id == prop.profile.id; }),
          "AI created no session");

    if (argc > 1 && std::string_view(argv[1]) == "--bench") {
        using Clock = std::chrono::steady_clock;
        const auto bench = [](const char* label, auto&& fn) {
            const auto t0 = Clock::now(); fn();
            const double ms = std::chrono::duration<double, std::milli>(
                Clock::now() - t0).count();
            std::cout << "BENCH " << label << ' ' << ms << " ms total\n";
            return ms;
        };
        for (const std::size_t n : {1000U, 5000U}) {
            Store big;
            for (std::size_t i = 0; i < n; ++i) {
                Profile p; p.id = "p" + std::to_string(i);
                p.display_name = "Operator " + std::to_string(i);
                p.locale = i % 2 ? "it" : "en"; p.theme = "photon-dark";
                p.tags = {"operator", "show"};
                p.preferences = {{"accent", "cyan"}};
                p.favorite = i % 10 == 0;
                big.put_profile(p);
            }
            const std::string tag = "N=" + std::to_string(n) + " ";
            bench((tag + "search-operator").c_str(), [&]{
                for (int i = 0; i < 20; ++i) {
                    ProfileFilter f; f.text = "operator";
                    volatile std::size_t hits = big.search(f).size();
                    (void)hits; } });
            bench((tag + "registry-sort").c_str(), [&]{
                for (int i = 0; i < 20; ++i) {
                    volatile std::size_t hits = big.search(
                        ProfileFilter{}, ProfileSort::registry).size();
                    (void)hits; } });
            bench((tag + "propose").c_str(), [&]{
                for (int i = 0; i < 100; ++i) {
                    ProfileRequest r; r.purpose = "operator";
                    volatile bool ok = propose_profile(big, r).valid;
                    (void)ok; } });
            std::vector<std::string> ids;
            for (std::size_t i = 0; i < n; ++i) ids.push_back("p" + std::to_string(i));
            bench((tag + "batch-add-tag").c_str(), [&]{
                volatile std::size_t changed =
                    big.batch(ids, "add-tag", "bench", 0).changed;
                (void)changed; });
            bench((tag + "report").c_str(), [&]{
                volatile std::size_t bytes = big.report(0)->size();
                (void)bytes; });
            std::string exported;
            bench((tag + "export").c_str(), [&]{ exported = big.export_data(); });
            bench((tag + "import").c_str(), [&]{
                Store copy; volatile bool ok = copy.import_data(exported);
                (void)ok; });
        }
    }

    if (failures == 0U) {
        std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks << '\n';
    return 1;
}

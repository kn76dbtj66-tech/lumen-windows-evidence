#include "lumen/cmddata/cmddata.hpp"
#include "lumen/cmddata/cmddata_c.h"

#include <chrono>
#include <iostream>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {

int passed = 0;
int failed = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        if (expression) {                                                     \
            ++passed;                                                         \
        } else {                                                              \
            ++failed;                                                         \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n";   \
        }                                                                     \
    } while (false)

template <typename Function>
bool throws_any(Function&& function) {
    try {
        std::forward<Function>(function)();
    } catch (...) {
        return true;
    }
    return false;
}


int bench() {
    using namespace lumen::cmddata;
    using Clock = std::chrono::steady_clock;
    for (int n : {1000, 5000}) {
        Profile profile;
        profile.name = "bench";
        for (int i = 0; i < n; ++i) {
            Command command;
            command.name = "cmd" + std::to_string(i);
            command.description = "bench command " + std::to_string(i);
            command.tags = {"bench", "tag" + std::to_string(i % 17)};
            command.favorite = i % 10 == 0;
            profile.commands.push_back(std::move(command));
        }
        profile.order = registry_order(profile);
        const auto run = [&](const char* name, auto fn) {
            const auto t0 = Clock::now();
            fn();
            const double ms = std::chrono::duration<double, std::milli>(
                Clock::now() - t0).count();
            std::cout << "BENCH N=" << n << ' ' << name << ' ' << ms
                      << " ms/op\n";
        };
        run("search", [&] {
            SearchQuery q; q.text = "cmd99";
            volatile std::size_t x =
                search_entries_ex(profile, q).size(); (void)x; });
        run("registry", [&] {
            SearchQuery q; q.order = SortOrder::Registry;
            volatile std::size_t x =
                search_entries_ex(profile, q).size(); (void)x; });
        run("propose", [&] {
            MacroRequest r; r.purpose = "warmup"; r.tags = {"bench"};
            volatile int x = propose_macro(profile, r).score;
            (void)x; });
        run("batch", [&] {
            std::vector<std::string> ids;
            for (int i = 0; i < n; i += 10)
                ids.push_back("command:cmd" + std::to_string(i));
            (void)batch_entries(profile, ids, "add-tag", "benched", 0);
        });
        run("report-csv", [&] {
            volatile std::size_t x = report(profile, 1).size();
            (void)x; });
        std::string exported;
        run("export", [&] { exported = export_catalog(profile); });
        run("import", [&] {
            Profile other;
            other.name = "other";
            (void)import_policy(other, exported, ImportPolicy::Reject);
        });
    }
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--bench")
        return bench();
    using namespace lumen::cmddata;

    const auto parsed = parse_command_line("set \"two words\" '' escaped\\ value");
    CHECK(parsed.command == "set");
    CHECK(parsed.arguments.size() == 3);
    CHECK(parsed.arguments[0] == "two words");
    CHECK(parsed.arguments[1].empty());
    CHECK(parsed.arguments[2] == "escaped value");
    CHECK(parse_command_line("  # comment").empty());
    CHECK(parse_script("echo one\n\n# note\necho two").size() == 2);
    CHECK(throws_any([] { (void)parse_command_line("echo \"unfinished"); }));

    Registry registry;
    registry.add_command({"echo", "write text"});
    registry.add_command({"set", "set a value"});
    registry.add_macro({"inner", "one step", {"set $1"}});
    registry.add_macro({"outer", "nested steps", {"inner $1", "echo done"}});

    const auto expanded = registry.expand_script("outer \"two words\"");
    CHECK(expanded.size() == 2);
    CHECK(expanded[0].command == "set");
    CHECK(expanded[0].arguments[0] == "two words");
    CHECK(expanded[1].command == "echo");
    CHECK(expanded[1].arguments[0] == "done");
    CHECK(registry.find_command("echo") != nullptr);
    CHECK(registry.find_macro("outer") != nullptr);
    CHECK(throws_any([&registry] {
        (void)registry.expand_script("unknown");
    }));
    registry.add_macro({"loop", "recursive", {"loop"}});
    CHECK(throws_any([&registry] { (void)registry.expand_script("loop"); }));
    CHECK(throws_any([&registry] {
        (void)registry.expand_script("outer", 1);
    }));

    Profile profile;
    profile.name = "demo";
    profile.commands = {{"zeta", "last"}, {"echo", "say\ttext\n%"}};
    profile.macros = {{"run", "example", {"echo $1"}}};
    profile.presets = {{"starter", "basic", {"echo hello", ""}}};
    profile.templates = {{"greeting", "personalized", "echo ${who}"}};

    const auto encoded = export_profile(profile);
    const auto decoded = import_profile(encoded);
    CHECK(export_profile(decoded) == encoded);
    CHECK(decoded.commands.front().name == "echo");
    CHECK(decoded.commands.front().description == "say\ttext\n%");
    CHECK(find_preset(decoded, "starter").lines.size() == 2);
    CHECK(preset_script(decoded, "starter") == "echo hello\n");
    CHECK(throws_any([] {
        (void)decode_profile("LUMEN-CMD-PROFILE\t1\nprofile\tdemo\ncommand\tbad%Q0\tx\n");
    }));

    const auto rendered = render_template(
        decoded.templates.front(), std::map<std::string, std::string, std::less<>>{
                                       {"who", "Ada"}});
    CHECK(rendered == "echo Ada");
    CHECK(throws_any([&decoded] {
        (void)render_template(
            decoded.templates.front(),
            std::map<std::string, std::string, std::less<>>{});
    }));

    const auto matches =
        search_entries(decoded, "ECH", EntryKind::Command);
    CHECK(matches.size() == 1);
    CHECK(matches.front().name == "echo");
    const auto sorted =
        search_entries(decoded, {}, std::nullopt, SortOrder::NameDescending);
    CHECK(sorted.front().name == "zeta");
    CHECK(sorted.back().name == "echo");


    // Stateful C ABI (S10.91 UI-core): seed, validated edits,
    // referenced-removal guard, expansion/render/search, codec undo.
    {
        lumen_cmddata* h = lumen_cmddata_create();
        CHECK(h != nullptr);
        char buf[65536];
        CHECK(lumen_cmddata_state_json(h, buf, sizeof(buf)) == 1);
        const std::string state = buf;
        CHECK(state.find("\"commandCount\":4") != std::string::npos);
        CHECK(state.find("SeedDemoCmd") != std::string::npos);
        CHECK(state.find("\"txOff\":true") != std::string::npos);
        CHECK(lumen_cmddata_set_command(h, "gobo", "Gobo (modello)") == 1);
        CHECK(lumen_cmddata_set_command(h, "1bad", "bad") == 0);
        CHECK(lumen_cmddata_set_macro(h, "look", "Look",
                                      "set gobo\necho look") == 1);
        CHECK(lumen_cmddata_set_macro(h, "echo", "share", "note x") == 0);
        CHECK(lumen_cmddata_remove_command(h, "set") == 0);
        CHECK(std::string(lumen_cmddata_last_error(h))
                  .find("referenced") != std::string::npos);
        CHECK(lumen_cmddata_expand_script(h, "warmup") == 1);
        CHECK(lumen_cmddata_expand_script(h, "unknowncmd") == 0);
        CHECK(lumen_cmddata_expand_preset(h, "starter") == 1);
        CHECK(lumen_cmddata_expand_preset(h, "missing") == 0);
        CHECK(lumen_cmddata_render_template(
                  h, "setattr", "attr=dimmer,value=75") == 1);
        CHECK(lumen_cmddata_render_template(h, "setattr", "attr=dimmer")
              == 0);
        CHECK(lumen_cmddata_search(h, "echo", 0, 0) == 1);
        CHECK(lumen_cmddata_search(h, "", 9, 0) == 0);
        CHECK(lumen_cmddata_encode(h, buf, sizeof(buf)) == 1);
        const std::string snapshot = buf;
        CHECK(snapshot.rfind("LUMEN-CMD-PROFILE", 0) == 0);
        CHECK(lumen_cmddata_remove_template(h, "greeting") == 1);
        CHECK(lumen_cmddata_decode(h, snapshot.c_str()) == 1);
        CHECK(lumen_cmddata_state_json(h, buf, sizeof(buf)) == 1);
        CHECK(std::string(buf).find("\"templateCount\":2")
              != std::string::npos);
        CHECK(lumen_cmddata_import_profile(h, "garbage") == 0);
        CHECK(lumen_cmddata_set_profile_name(h, "nome con spazi") == 0);
        lumen_cmddata_destroy(h);
        lumen_cmddata_destroy(nullptr);
    }


    // Depth (S10.91): locked/favorite/note/tags/order/duplicate/
    // rename-rewrites/batch/report/import-policy/user-template/
    // AI propose-preview-teach, catalog v2 safety, C depth API.
    {
        Profile p;
        p.name = "depth";
        p.commands = {{"echo", "say", {"look"}, "", false, true},
                      {"set", "set attr", {"look"}, "", false, true},
                      {"wait", "wait", {}, "", false, false}};
        p.macros = {{"warmup", "warm", {"set dimmer", "echo warm"},
                     {"warmup"}, "", false, true}};
        p.presets = {{"starter", "start", {"warmup"}}};
        p.templates = {{"greeting", "hi", "echo ${who}"}};
        p.order = registry_order(p);
        CHECK(p.order.size() == 6);
        CHECK(entry_key(EntryKind::Macro, "warmup") == "macro:warmup");
        CHECK(normalize_tags({" Live ", "live", "FOH"}).size() == 2);
        CHECK(throws_any([] { (void)normalize_tags({"bad tag!"}); }));
        set_note(p, EntryKind::Macro, "warmup", "nota operatore");
        set_tags(p, EntryKind::Macro, "warmup", {"Live", "warmup"});
        CHECK(search_entries_ex(p, SearchQuery{"operatore"}).size() == 1);
        SearchQuery fav;
        fav.favorites_only = true;
        CHECK(search_entries_ex(p, fav).size() == 3);
        SearchQuery tagged;
        tagged.tags_any = {"live"};
        CHECK(search_entries_ex(p, tagged).size() == 1);
        SearchQuery fav_sort;
        fav_sort.order = SortOrder::Favorite;
        CHECK(search_entries_ex(p, fav_sort).front().favorite);
        set_locked(p, EntryKind::Command, "echo", true);
        CHECK(throws_any([&] {
            set_note(p, EntryKind::Command, "echo", "x");
        }));
        CHECK(throws_any([&] {
            rename_entry(p, EntryKind::Command, "echo", "say");
        }));
        SearchQuery locked_q;
        locked_q.locked_only = true;
        CHECK(search_entries_ex(p, locked_q).size() == 1);
        set_locked(p, EntryKind::Command, "echo", false);
        // Rename command rewrites macro lines; macro rename
        // rewrites preset lines.
        rename_entry(p, EntryKind::Command, "echo", "say");
        CHECK(p.macros.front().lines[1] == "say warm");
        rename_entry(p, EntryKind::Macro, "warmup", "riscalda");
        CHECK(p.presets.front().lines.front() == "riscalda");
        CHECK(throws_any([&] {
            rename_entry(p, EntryKind::Macro, "riscalda", "set");
        }));
        duplicate_entry(p, EntryKind::Macro, "riscalda", "riscalda2");
        CHECK(p.macros.size() == 2 && !p.macros.back().locked);
        CHECK(throws_any([&] {
            duplicate_entry(p, EntryKind::Macro, "riscalda", "set");
        }));
        move_entry(p, EntryKind::Template, "greeting", 0);
        SearchQuery reg;
        reg.order = SortOrder::Registry;
        CHECK(search_entries_ex(p, reg).front().name == "greeting");
        CHECK(throws_any([&] {
            move_entry(p, EntryKind::Template, "greeting", 99);
        }));
        add_preset_from_macro(p, "da_macro", "riscalda");
        CHECK(find_preset(p, "da_macro").lines.size() == 2);
        add_template_from_preset(p, "da_preset", "starter");
        CHECK(p.templates.back().body == "riscalda");
        // Batch counted, deduped, locked/missing/skipped.
        set_locked(p, EntryKind::Command, "wait", true);
        auto batch = batch_entries(
            p,
            {"command:set", "command:set", "command:wait",
             "command:missing", "bogus", "macro:riscalda"},
            "add-tag", "serata", 0);
        CHECK(batch.changed == 2 && batch.locked == 1 &&
              batch.missing == 2);
        batch = batch_entries(p, {"command:set"}, "delete", "", 0);
        CHECK(batch.skipped == 1 && batch.changed == 0);
        batch = batch_entries(p, {"preset:da_macro"}, "append-line",
                              "wait 1", 0);
        CHECK(batch.changed == 1);
        batch = batch_entries(p, {"command:set"}, "append-line",
                              "wait 1", 0);
        CHECK(batch.skipped == 1);
        CHECK(throws_any([&] {
            (void)batch_entries(p, {}, "explode", "", 0);
        }));
        const auto st = stats(p);
        CHECK(st.commands == 3 && st.locked == 1 && st.favorites == 4);
        CHECK(favorite_tag_hits(p, {"look"}) == 2);
        CHECK(report(p, 0).find("TX OFF") != std::string::npos);
        CHECK(report(p, 1).rfind("kind,name", 0) == 0);
        CHECK(report(p, 2).find("| macro | riscalda |") !=
              std::string::npos);
        CHECK(throws_any([&] { (void)report(p, 9); }));
        // Catalog v2 roundtrip meta/order/safety; v1 still decodes.
        const auto catalog = export_catalog(p);
        CHECK(catalog.rfind("LUMEN-CMD-PROFILE\t2", 0) == 0);
        CHECK(catalog.find("safety\tnoExecute=1\ttxOff=1") !=
              std::string::npos);
        const auto restored = import_catalog(catalog);
        CHECK(export_catalog(restored) == catalog);
        CHECK(restored.macros.front().note == "nota operatore");
        CHECK(decode_profile(catalog).name == "depth");
        std::string tampered = catalog;
        tampered.replace(tampered.find("txOff=1"), 7, "txOff=0");
        CHECK(throws_any([&] { (void)import_catalog(tampered); }));
        const auto v1 = encode_profile(p);
        CHECK(import_catalog(v1).commands.size() == 3);
        // Import policies.
        Profile other;
        other.name = "other";
        other.commands = {{"set", "altro set"}, {"gobo", "gobo"}};
        const auto other_catalog = export_catalog(other);
        Profile merged = p;
        CHECK(throws_any([&] {
            (void)import_policy(merged, other_catalog,
                                ImportPolicy::Reject);
        }));
        CHECK(merged.commands.size() == 3);
        auto ir = import_policy(merged, other_catalog,
                                ImportPolicy::SkipExisting);
        CHECK(ir.added == 1 && ir.skipped == 1);
        ir = import_policy(merged, other_catalog,
                           ImportPolicy::RenameIncoming);
        CHECK(ir.renamed == 2);
        set_locked(merged, EntryKind::Command, "set", true);
        ir = import_policy(merged, other_catalog,
                           ImportPolicy::ReplaceUnlocked);
        CHECK(ir.skipped >= 1);
        // AI propose/preview/teach.
        MacroRequest request;
        request.purpose = "warmup";
        request.tags = {"look"};
        request.favorite = true;
        auto proposal = propose_macro(p, request);
        CHECK(proposal.valid && proposal.score > 40);
        CHECK(proposal.macro.name == "ai_warmup");
        CHECK(preview_macro(p, proposal.macro)
                  .find("valid") != std::string::npos);
        TeachFeedback teach;
        teach.rejected_signatures.push_back(
            macro_signature(proposal.macro));
        auto variant = propose_macro(p, request, teach);
        CHECK(variant.valid && variant.macro.name == "ai_warmup_v2");
        Macro bad;
        bad.name = "bad";
        bad.lines = {"unknowncmd x", "bad"};
        CHECK(preview_macro(p, bad).find("unknown") !=
              std::string::npos);
        Profile empty;
        empty.name = "empty";
        CHECK(!propose_macro(empty, request).valid);
    }
    {
        lumen_cmddata* h = lumen_cmddata_create();
        char buf[262144];
        CHECK(lumen_cmddata_request_output(h, 1) == 0);
        CHECK(std::string(lumen_cmddata_last_error(h))
                  .find("interlock") != std::string::npos);
        CHECK(lumen_cmddata_request_output(h, 0) == 1);
        CHECK(lumen_cmddata_set_locked(h, 0, "echo", 1) == 1);
        CHECK(lumen_cmddata_set_command(h, "echo", "edit locked") == 0);
        CHECK(lumen_cmddata_remove_command(h, "echo") == 0);
        CHECK(lumen_cmddata_set_locked(h, 0, "echo", 0) == 1);
        CHECK(lumen_cmddata_set_favorite(h, 1, "warmup", 1) == 1);
        CHECK(lumen_cmddata_set_note(h, 1, "warmup", "nota") == 1);
        CHECK(lumen_cmddata_set_tags(h, 1, "warmup", "live,foh") == 1);
        CHECK(lumen_cmddata_set_tags(h, 1, "warmup", "bad tag!") == 0);
        CHECK(lumen_cmddata_rename_entry(h, 0, "echo", "say") == 1);
        CHECK(lumen_cmddata_expand_script(h, "warmup") == 1);
        CHECK(lumen_cmddata_state_json(h, buf, sizeof(buf)) == 1);
        CHECK(std::string(buf).find("say warm") != std::string::npos);
        CHECK(lumen_cmddata_duplicate_entry(h, 1, "warmup",
                                            "warmup2") == 1);
        CHECK(lumen_cmddata_move_entry(h, 3, "greeting", 0) == 1);
        CHECK(lumen_cmddata_add_preset_from_macro(h, "da_macro",
                                                  "warmup") == 1);
        CHECK(lumen_cmddata_add_template_from_preset(
                  h, "da_preset", "starter") == 1);
        CHECK(lumen_cmddata_batch(h, "add-tag",
                                  "command:set,command:missing",
                                  "serata", 0) == 1);
        CHECK(lumen_cmddata_state_json(h, buf, sizeof(buf)) == 1);
        CHECK(std::string(buf).find("\"batch\"") !=
              std::string::npos);
        CHECK(lumen_cmddata_report(h, 1) == 1);
        CHECK(lumen_cmddata_report(h, 9) == 0);
        CHECK(lumen_cmddata_search_filters(h, "", -1, 4, "live", 0,
                                           0) == 1);
        CHECK(lumen_cmddata_save_search(h, "live") == 1);
        CHECK(lumen_cmddata_search(h, "", -1, 2) == 1);
        CHECK(lumen_cmddata_apply_saved_search(h, "live") == 1);
        CHECK(lumen_cmddata_delete_saved_search(h, "live") == 1);
        CHECK(lumen_cmddata_propose(h, "warmup", "look", 1) == 1);
        CHECK(lumen_cmddata_preview_proposal(h, "") == 1);
        CHECK(lumen_cmddata_teach(h, 1) == 1);
        CHECK(lumen_cmddata_propose(h, "warmup", "look", 1) == 1);
        CHECK(lumen_cmddata_state_json(h, buf, sizeof(buf)) == 1);
        CHECK(std::string(buf).find("ai_warmup_v2") !=
              std::string::npos);
        CHECK(lumen_cmddata_apply_proposal(h, "") == 1);
        CHECK(lumen_cmddata_teach(h, 0) == 1);
        CHECK(lumen_cmddata_export_data(h, buf, sizeof(buf)) == 1);
        const std::string catalog = buf;
        CHECK(catalog.find("txOff=1") != std::string::npos);
        CHECK(lumen_cmddata_import_policy(h, catalog.c_str(), 1) == 1);
        CHECK(lumen_cmddata_encode(h, buf, sizeof(buf)) == 1);
        const std::string snapshot = buf;
        CHECK(snapshot.find("x-teach") != std::string::npos);
        lumen_cmddata_destroy(h);
        h = lumen_cmddata_create();
        CHECK(lumen_cmddata_decode(h, snapshot.c_str()) == 1);
        CHECK(lumen_cmddata_state_json(h, buf, sizeof(buf)) == 1);
        CHECK(std::string(buf).find("\"rejected\":1") !=
              std::string::npos);
        lumen_cmddata_destroy(h);
    }

    std::cout << "CHECK PASS " << passed << "/" << (passed + failed) << '\n';
    return failed == 0 ? 0 : 1;
}

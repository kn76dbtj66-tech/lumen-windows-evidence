#include "lumen/netdata/netdata.hpp"

#include <chrono>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using lumen::netdata::Filter;
using lumen::netdata::Node;
using lumen::netdata::Registry;
using lumen::netdata::SortField;

#define CHECK(expression)                                                   \
    do {                                                                    \
        ++total;                                                            \
        if (!(expression)) {                                                \
            std::cerr << "CHECK FAIL " << total << ": " #expression "\n";  \
            return 1;                                                       \
        }                                                                   \
        ++passed;                                                           \
    } while (false)

namespace {

Node make_node(std::string id,
               std::string name,
               std::string protocol,
               std::uint16_t universe,
               std::vector<std::string> tags) {
    Node node;
    node.id = std::move(id);
    node.name = std::move(name);
    node.protocol = std::move(protocol);
    node.universe = universe;
    node.tags = std::move(tags);
    return node;
}

}  // namespace

int main(int argc, char** argv) {
    int total = 0;
    int passed = 0;

    Registry registry;
    CHECK(registry.install_builtin_templates());
    CHECK(registry.profile().templates.size() == 3);

    Node alpha = make_node("node-a", "Alpha lamp", "sacn", 1,
                           {"lighting", "stage"});
    alpha.attributes.emplace("note", "line\n\"one\"");
    Node beta = make_node("node-z", "Beta lamp", "sacn", 2,
                          {"stage", "lighting"});
    Node spot = make_node("node-b", "Alpha spot", "art-net", 4,
                          {"lighting"});

    CHECK(registry.upsert_node(std::move(alpha)));
    CHECK(registry.upsert_node(std::move(beta)));
    CHECK(registry.upsert_node(std::move(spot)));
    CHECK(registry.find_node("node-a") != nullptr);

    Filter filter;
    filter.text = "LAMP";
    filter.protocol = "SACN";
    filter.required_tags = {"stage"};
    filter.sort = SortField::Name;
    const auto found = registry.search(filter);
    CHECK(found.size() == 2);
    CHECK(found[0].id == "node-a");
    CHECK(found[1].id == "node-z");

    filter.sort = SortField::Universe;
    filter.descending = true;
    const auto descending = registry.search(filter);
    CHECK(descending.size() == 2);
    CHECK(descending[0].universe == 2);

    CHECK(registry.apply_template("artnet-listener", "node-template"));
    CHECK(registry.find_node("node-template") != nullptr);
    CHECK(registry.find_node("node-template")->protocol == "art-net");

    const std::string_view erase_id = "node-b";
    CHECK(registry.erase_node(erase_id));
    CHECK(registry.find_node("node-b") == nullptr);

    const auto encoded = registry.export_json();
    CHECK(encoded.ok());
    CHECK(encoded.json.find("\"node-a\"") < encoded.json.find("\"node-z\""));
    CHECK(encoded.json.find("\\n\\\"one\\\"") != std::string::npos);

    const auto decoded = lumen::netdata::decode_profile(encoded.json);
    CHECK(decoded.ok());
    CHECK(*decoded.profile == registry.profile());

    Registry imported;
    CHECK(imported.import_json(encoded.json));
    CHECK(imported.profile() == registry.profile());

    const std::string before = registry.export_json().json;
    const auto bad = registry.import_json("{");
    CHECK(!bad);
    CHECK(registry.export_json().json == before);

    Node invalid;
    CHECK(!registry.upsert_node(std::move(invalid)));


    // ---- Depth (S24.91) ----
    using namespace lumen::netdata;
    Registry depth;
    CHECK(depth.install_builtin_templates());
    Node a = make_node("a", "Alpha", "art-net", 1, {"stage"});
    a.favorite = true;
    CHECK(depth.upsert_node(a));
    CHECK(depth.upsert_node(make_node("b", "Beta", "sacn", 2, {})));
    CHECK(depth.upsert_node(make_node("c", "Alpha", "sacn", 2, {"foh"})));
    // locked-safe edit/remove/move/rename/batch/apply target
    CHECK(depth.set_locked("a", true));
    Node a_changed = a; a_changed.name = "Changed";
    CHECK(!depth.upsert_node(a_changed));
    CHECK(!depth.erase_node("a"));
    CHECK(!depth.set_favorite("a", false));
    CHECK(!depth.set_note("a", "x"));
    CHECK(!depth.set_tags("a", {"x"}));
    CHECK(!depth.move_node("a", 2));
    CHECK(!depth.rename_node("a", "a2"));
    CHECK(!depth.apply_template("sacn-listener", "a"));
    CHECK(depth.duplicate_node("a", "a-copy"));  // copy unlocked
    CHECK(depth.find_node("a-copy") != nullptr &&
          !depth.find_node("a-copy")->locked);
    CHECK(!depth.duplicate_node("a", "b"));
    CHECK(depth.set_locked("a", false));  // explicit unlock
    CHECK(depth.set_note("a", "main stage"));
    CHECK(depth.set_tags("a", {"stage", "main", "stage"}));
    CHECK(depth.find_node("a")->tags.size() == 2);
    CHECK(!depth.set_tags("a", {""}));
    CHECK(depth.rename_node("a-copy", "a2"));
    CHECK(!depth.rename_node("a2", "b"));
    CHECK(depth.move_node("a2", 0));
    CHECK(depth.registry_order().front() == "a2");
    CHECK(!depth.move_node("a2", 99));
    CHECK(!depth.set_locked("missing", true));
    // search favorites/locked + registry/favorite sort
    Filter fav; fav.favorites_only = true;
    CHECK(depth.search(fav).size() == 2);  // a + a2 copy
    CHECK(depth.set_locked("b", true));
    Filter locked; locked.locked_only = true;
    const auto locked_hits = depth.search(locked);
    CHECK(locked_hits.size() == 1 && locked_hits[0].id == "b");
    Filter reg; reg.sort = SortField::Registry;
    CHECK(depth.search(reg)[0].id == "a2");
    Filter fav_sort; fav_sort.sort = SortField::Favorite;
    CHECK(depth.search(fav_sort)[0].favorite);
    // batch counted locked/missing/skipped, dedup ids
    BatchResult batch = depth.batch_nodes(
        {"a2", "b", "missing", "a2"}, "add-tag", "bench", 0);
    CHECK(batch.valid && batch.changed == 1 && batch.locked == 1 &&
          batch.missing == 1 && batch.skipped == 0);
    batch = depth.batch_nodes({"a2"}, "add-tag", "bench", 0);
    CHECK(batch.valid && batch.skipped == 1);
    batch = depth.batch_nodes({"c"}, "set-universe", "", 7);
    CHECK(batch.valid && batch.changed == 1 &&
          depth.find_node("c")->universe == 7);
    CHECK(!depth.batch_nodes({"c"}, "set-universe", "", 65536).valid);
    CHECK(!depth.batch_nodes({"c"}, "bogus", "", 0).valid);
    CHECK(!depth.batch_nodes({"c"}, "add-tag", "", 0).valid);
    batch = depth.batch_nodes({"b"}, "lock", "", 0);  // unlock reaches
    CHECK(batch.valid && batch.changed == 1 &&
          !depth.find_node("b")->locked);
    batch = depth.batch_nodes({"b"}, "delete", "", 0);
    CHECK(batch.valid && batch.changed == 1 &&
          depth.find_node("b") == nullptr);
    // stats/diagnostics/report
    const NetStats summary = depth.stats();
    CHECK(summary.nodes == 3 && summary.favorites == 2);
    CHECK(summary.issue_count >= 2);  // untagged/no-endpoint/dup name
    const auto text_report = depth.report(0);
    CHECK(text_report &&
          text_report->find("listen-only") != std::string::npos &&
          text_report->find("TX OFF") != std::string::npos);
    const auto csv_report = depth.report(1);
    CHECK(csv_report && csv_report->rfind("id,name,protocol", 0) == 0);
    const auto md_report = depth.report(2);
    CHECK(md_report && md_report->rfind("# LUMEN", 0) == 0);
    CHECK(!depth.report(9));
    // user templates
    CHECK(depth.add_template_from_node("t-user", "User node", "a"));
    CHECK(!depth.add_template_from_node("t-user", "Dup", "a"));
    CHECK(depth.rename_template("t-user", "Renamed node"));
    CHECK(depth.apply_template("t-user", "from-tpl"));
    CHECK(depth.find_node("from-tpl") != nullptr &&
          depth.find_node("from-tpl")->protocol == "art-net");
    CHECK(depth.erase_template("t-user"));
    CHECK(!depth.erase_template("t-user"));
    // codec schema2 meta/order + schema1 decode + transmit refusal
    const auto v2 = depth.export_json();
    CHECK(v2.ok() && v2.json.rfind("{\"schema\":2,", 0) == 0);
    CHECK(v2.json.find("\"listenOnly\":true") != std::string::npos);
    Registry restored;
    CHECK(restored.import_json(v2.json));
    CHECK(restored.profile() == depth.profile());
    CHECK(restored.registry_order() == depth.registry_order());
    const std::string v1 =
        "{\"schema\":1,\"name\":\"Legacy\",\"nodes\":[{\"id\":\"n1\","
        "\"name\":\"Old\",\"protocol\":\"sacn\",\"endpoint\":\"\","
        "\"universe\":3,\"tags\":[],\"attributes\":{}}],"
        "\"templates\":[]}";
    Registry legacy;
    CHECK(legacy.import_json(v1));
    CHECK(legacy.find_node("n1") != nullptr &&
          !legacy.find_node("n1")->locked);
    const std::string before_tx = depth.export_json().json;
    CHECK(!depth.import_json(
        "{\"schema\":2,\"listenOnly\":false,\"name\":\"x\","
        "\"nodes\":[],\"templates\":[]}"));
    CHECK(!depth.import_json(
        "{\"schema\":2,\"transmit\":true,\"name\":\"x\","
        "\"nodes\":[],\"templates\":[]}"));
    CHECK(depth.export_json().json == before_tx);
    // import policies (locked never replaced)
    CHECK(depth.set_locked("a", true));
    ImportResult counts;
    Registry merge = depth;
    CHECK(!merge.import_policy(v2.json, ImportPolicy::Reject, &counts));
    CHECK(merge.import_policy(v2.json, ImportPolicy::SkipExisting,
                              &counts));
    CHECK(counts.valid && counts.skipped > 0 && counts.added == 0);
    CHECK(merge.import_policy(v2.json, ImportPolicy::ReplaceUnlocked,
                              &counts));
    CHECK(counts.replaced > 0 && counts.skipped >= 1);  // a locked
    CHECK(merge.import_policy(v2.json, ImportPolicy::RenameIncoming,
                              &counts));
    CHECK(counts.renamed > 0 &&
          merge.find_node("a-2") != nullptr);
    // AI propose/preview/teach/explain, output blocked
    NodeRequest request;
    request.purpose = "foh";
    request.tags = {"stage"};
    request.universe = 9;
    const NodeProposal proposal = propose_node(depth.profile(), request);
    CHECK(proposal.valid && proposal.node.protocol == "sacn");
    CHECK(proposal.node.endpoint.empty());
    CHECK(proposal.score > 50);
    CHECK(proposal.explain.find("output blocked") !=
          std::string::npos);
    CHECK(preview_node(depth.profile(), proposal.node)
              .find("valid listen-only") != std::string::npos);
    CHECK(preview_node(depth.profile(), *depth.find_node("a"))
              .find("locked") != std::string::npos);
    TeachFeedback teach;
    teach.rejected = 1;
    teach.rejected_signatures.push_back(node_signature(proposal.node));
    const NodeProposal variant =
        propose_node(depth.profile(), request, teach);
    CHECK(variant.node.universe == proposal.node.universe + 1);
    CHECK(node_signature(variant.node) !=
          node_signature(proposal.node));
    Registry apply_reg = depth;
    CHECK(apply_reg.upsert_node(proposal.node));
    CHECK(apply_reg.find_node(proposal.node.id) != nullptr);
    // bench: search/registry/propose/batch/report/export/import
    if (argc > 1 && std::string(argv[1]) == "--bench") {
        using Clock = std::chrono::steady_clock;
        const auto bench = [](const char* label, int reps, auto&& fn) {
            const auto t0 = Clock::now();
            for (int i = 0; i < reps; ++i) fn();
            const double ms = std::chrono::duration<double,
                std::milli>(Clock::now() - t0).count();
            std::cout << "BENCH " << label << ' ' << (ms / reps)
                      << " ms/op (" << reps << " reps)\n";
        };
        for (const std::size_t n : {1000U, 5000U}) {
            Registry big;
            Profile profile;
            profile.name = "Bench";
            for (std::size_t i = 0; i < n; ++i) {
                Node node = make_node(
                    "n" + std::to_string(i),
                    "Node " + std::to_string(i),
                    i % 2 ? "sacn" : "art-net",
                    static_cast<std::uint16_t>(i % 32 + 1),
                    {"stage", "show"});
                node.endpoint = "10.0.0." + std::to_string(i % 250);
                node.favorite = i % 10 == 0;
                profile.node_order.push_back(node.id);
                profile.nodes.emplace(node.id, std::move(node));
            }
            CHECK(big.replace(std::move(profile)));
            const std::string tag = "N=" + std::to_string(n) + " ";
            Filter query; query.text = "node"; query.sort =
                SortField::Registry;
            bench((tag + "search").c_str(), 20,
                  [&] { (void)big.search(query); });
            bench((tag + "registry").c_str(), 20,
                  [&] { (void)big.registry_order(); (void)big.stats(); });
            bench((tag + "propose").c_str(), 20, [&] {
                (void)propose_node(big.profile(), request); });
            std::vector<std::string> ids;
            for (std::size_t i = 0; i < n; i += 10)
                ids.push_back("n" + std::to_string(i));
            bench((tag + "batch").c_str(), 5, [&] {
                Registry copy = big;
                (void)copy.batch_nodes(ids, "add-tag", "bench", 0); });
            bench((tag + "report-csv").c_str(), 5,
                  [&] { (void)big.report(1); });
            std::string encoded;
            bench((tag + "export").c_str(), 5,
                  [&] { encoded = big.export_json().json; });
            bench((tag + "import").c_str(), 5, [&] {
                Registry copy; (void)copy.import_json(encoded); });
        }
    }
    std::cout << "CHECK PASS " << passed << '/' << total << '\n';
    return 0;
}

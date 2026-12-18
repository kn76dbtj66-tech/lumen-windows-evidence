#include "lumen/netdata/netdata.hpp"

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

int main() {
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

    std::cout << "CHECK PASS " << passed << '/' << total << '\n';
    return 0;
}

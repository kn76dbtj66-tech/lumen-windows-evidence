#include "lumen/netinter/netinter.hpp"

#include <algorithm>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace {

int checks = 0;

bool check(bool condition, const char* expression) {
    ++checks;
    if (!condition) {
        std::cerr << "CHECK FAIL " << checks << ": " << expression << '\n';
        return false;
    }
    return true;
}

#define CHECK(expression)              \
    do {                               \
        if (!check((expression), #expression)) { \
            return 1;                  \
        }                              \
    } while (false)

lumen::netinter::Node makeNode(std::string id, std::string label,
                               lumen::netinter::Protocol protocol,
                               std::uint32_t universe_id,
                               std::string endpoint) {
    return {std::move(id), std::move(label), std::move(endpoint), protocol,
            universe_id, false, false};
}

} // namespace

int main() {
    using namespace lumen::netinter;

    Registry registry;
    CHECK(registry.addUniverse({1, "Stage A"}));
    CHECK(registry.addUniverse({2, "Stage B"}));
    CHECK(!registry.addUniverse({2, "Duplicate"}));
    CHECK(!registry.addUniverse({64000, "Out of range"}));

    CHECK(registry.upsertNode(makeNode("node-a", "Front wash",
                                       Protocol::ArtNet, 1, "10.0.0.2")));
    CHECK(registry.upsertNode(makeNode("node-b", "Mic stand",
                                       Protocol::Sacn, 1, "10.0.0.3")));
    CHECK(registry.upsertNode(makeNode("node-c", "Rear wash",
                                       Protocol::Rdm, 2, "10.0.0.4")));
    CHECK(!registry.upsertNode(makeNode("orphan", "Unknown universe",
                                        Protocol::ArtNet, 3, "10.0.0.5")));
    CHECK(registry.nodes().size() == 3);

    CHECK(registry.select("node-a", true));
    const std::vector<std::string> selected_ids{"node-a", "node-b"};
    CHECK(registry.selectMany(selected_ids));
    CHECK(registry.selectedCount() == 2);

    const std::vector<std::string> invalid_selection{"node-a", "missing"};
    CHECK(!registry.selectMany(invalid_selection));
    CHECK(registry.selectedCount() == 2);

    CHECK(registry.findNodes(Filter{"WASH", std::nullopt, std::nullopt, false})
              .size() == 2);
    CHECK(registry.findNodes(
              Filter{"", Protocol::ArtNet, std::uint32_t{1}, false})
              .size() == 1);
    CHECK(registry.findNodes(
              Filter{"", std::nullopt, std::nullopt, true})
              .empty());

    const std::vector<AccessibleNode> accessible =
        registry.accessibleNodes(Filter{"mic", std::nullopt, std::nullopt,
                                        false});
    CHECK(accessible.size() == 1);
    CHECK(accessible[0].role == "network node");
    CHECK(accessible[0].position == 1 && accessible[0].total == 1);
    CHECK(registry.accessibleActions().size() >= 5);

    const BatchSummary assigned = registry.batchAssignUniverse(2);
    CHECK(assigned.matched == 2 && assigned.changed == 2);
    const BatchSummary favorited = registry.batchSetFavorite(true);
    CHECK(favorited.matched == 2 && favorited.changed == 2);
    CHECK(registry.findNodes(
              Filter{"", std::nullopt, std::uint32_t{2}, true})
              .size() == 2);

    CHECK(registry.renameNode("node-a", "Main wash"));
    CHECK(registry.setFavorite("node-a", false));
    CHECK(!registry.renameNode("missing", "No node"));

    Profile profile = registry.profile("Show One");
    const std::optional<std::string> encoded = encodeProfile(profile);
    CHECK(encoded.has_value());

    std::reverse(profile.nodes.begin(), profile.nodes.end());
    std::reverse(profile.universes.begin(), profile.universes.end());
    const std::optional<std::string> reordered = encodeProfile(profile);
    CHECK(reordered == encoded);

    const std::optional<Profile> decoded = decodeProfile(*encoded);
    CHECK(decoded.has_value());
    CHECK(decoded->name == "Show One");
    CHECK(decoded->nodes.size() == 3);
    CHECK(!decoded->nodes[0].selected);
    CHECK(decodeProfile("LNI-PROFILE/1\nP\tbad%Q0\n") == std::nullopt);

    Registry restored;
    CHECK(restored.loadProfile(*decoded));
    CHECK(restored.nodes().size() == 3);
    CHECK(restored.selectedCount() == 0);
    CHECK(!restored.loadProfile(Profile{"broken", {}, {}}) == false);

    const BatchSummary removed = registry.batchRemoveSelected();
    CHECK(removed.matched == 2 && removed.changed == 2);
    CHECK(registry.nodes().size() == 1);
    CHECK(registry.selectedCount() == 0);
    CHECK(protocolName(Protocol::Sacn) == "sacn");
    CHECK(parseProtocol("rdm") == Protocol::Rdm);
    CHECK(!parseProtocol("unknown").has_value());

    std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
    return 0;
}

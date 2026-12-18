#include "lumen/netinter/netinter_c.h"
#include "lumen/netinter/netinter.hpp"
int lumen_netinter_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::netinter;
    Registry registry;
    registry.addUniverse({1, "Universe 1"});
    registry.addUniverse({2, "Universe 2"});
    registry.upsertNode({"node-a", "Stage left", "192.168.1.10", Protocol::ArtNet, 1, true, false});
    registry.upsertNode({"node-b", "Stage right", "192.168.1.11", Protocol::Sacn, 2, false, false});
    registry.selectMany({"node-a", "node-b"});
    Filter filter; filter.text = "left";
    auto matches = registry.findNodes(filter);
    auto accessible = registry.accessibleNodes();
    auto encoded = encodeProfile(registry.profile("venue"));
    auto decoded = encoded ? decodeProfile(*encoded) : std::nullopt;
    out[0] = static_cast<double>(registry.nodes().size());
    out[1] = static_cast<double>(registry.universes().size());
    out[2] = static_cast<double>(registry.selectedCount());
    out[3] = static_cast<double>(matches.size());
    out[4] = !accessible.empty() ? 1.0 : 0.0;
    out[5] = static_cast<double>(encoded ? encoded->size() : 0);
    out[6] = decoded.has_value() ? 1.0 : 0.0;
    return 7;
}

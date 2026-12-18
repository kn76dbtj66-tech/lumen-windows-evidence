#include "lumen/netdata/netdata_c.h"
#include "lumen/netdata/netdata.hpp"
int lumen_netdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::netdata;
    Registry registry;
    registry.install_builtin_templates();
    Node node; node.id="node1"; node.name="Stage Node"; node.protocol="artnet-listen";
    node.endpoint="192.168.1.50"; node.universe=1; node.tags={"stage"};
    registry.upsert_node(node);
    Filter filter; filter.text="stage";
    auto hits = registry.search(filter);
    auto encoded = registry.export_json();
    Registry restored;
    bool codec = encoded.ok() && restored.import_json(encoded.json).ok &&
                 restored.export_json().json == encoded.json;
    out[0]=static_cast<double>(registry.profile().nodes.size());
    out[1]=static_cast<double>(registry.profile().templates.size());
    out[2]=static_cast<double>(node.universe);
    out[3]=static_cast<double>(hits.size());
    out[4]=1.0; /* listen-only by construction */
    out[5]=static_cast<double>(encoded.json.size());
    out[6]=codec?1.0:0.0;
    return 7;
}

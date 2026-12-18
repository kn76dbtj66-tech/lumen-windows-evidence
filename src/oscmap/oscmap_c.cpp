// Coordinator C ABI for Luna Max M10.04 OSC mapping.
#include "lumen/oscmap/oscmap.hpp"
using namespace lumen::oscmap;
extern "C" {
int lumen_oscmap_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    bool wild = address_matches("/exec/*/fader", "/exec/3/fader") &&
                !address_matches("/exec/*/fader", "/exec/3/go");
    MappingTable t;
    Mapping m; m.id = "f1"; m.address_pattern = "/exec/1/fader";
    m.action = {ActionKind::fader, "executor", 1};
    bool added = t.add(m).ok;
    OscMessage msg; msg.address = "/exec/1/fader"; msg.arguments = {0.75f};
    auto d = t.process(msg);
    MappingTable back;
    bool codec = MappingTable::decode(t.encode(), back).ok &&
                 back.mappings().size() == 1;
    out[0] = wild ? 1 : 0;
    out[1] = added ? 1 : 0;
    out[2] = static_cast<double>(d.actions.size());
    out[3] = d.actions.size() == 1 ? d.actions[0].value : -1;
    out[4] = static_cast<double>(t.find_conflicts().size());
    out[5] = codec ? 1 : 0;
    out[6] = static_cast<double>(t.mappings().size());
    return 7;
}
}

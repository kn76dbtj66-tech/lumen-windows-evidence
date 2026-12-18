#include "lumen/aihgate/aihgate_c.h"
#include "lumen/aihgate/aihgate.hpp"
int lumen_aihgate_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::aihgate;
    Registry registry;
    registry.add(make_template("S02.01", "Shell UI"));
    auto preset_feature = make_preset(preset_names().empty() ? "" : preset_names().front(), "S36.01");
    if (preset_feature.has_value()) registry.add(*preset_feature);
    int implemented = 0; bool physical = false;
    for (const auto& feature : registry.all()) {
        auto gate = evaluate(feature);
        if (gate.state == GateState::implemented) ++implemented;
        physical = physical || gate.physical_output_allowed;
    }
    auto hits = registry.search(SearchOptions{});
    auto encoded = registry.export_text();
    auto decoded = decode(encoded);
    bool codec = decoded.has_value() && decoded->export_text() == encoded;
    out[0]=static_cast<double>(registry.size());
    out[1]=static_cast<double>(preset_names().size());
    out[2]=static_cast<double>(implemented);
    out[3]=static_cast<double>(hits.size());
    out[4]=static_cast<double>(encoded.size());
    out[5]=physical?1.0:0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}

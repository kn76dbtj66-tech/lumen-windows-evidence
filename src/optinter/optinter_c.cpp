#include "lumen/optinter/optinter_c.h"
#include "lumen/optinter/optinter.hpp"
int lumen_optinter_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::optinter;
    BeamEngine engine;
    engine.add_beam({"beam-a", "Amber", BeamProfile{520.0, 2.0, 0.4, 0.3, false, "star field"}});
    engine.add_beam({"beam-b", "Blue", BeamProfile{620.0, 3.0, 0.8, 0.7, true, "dots"}});
    engine.set_selection({"beam-a", "beam-b"});
    BeamFilter filter; filter.query = "AMBER";
    auto matches = engine.search(filter);
    auto applied = engine.apply_selected({"intensity.set", 0.6, false, {}});
    auto info = engine.accessibility("beam-a");
    std::string encoded;
    bool enc = ProfileCodec::encode(engine.find_beam("beam-a")->profile, encoded);
    BeamProfile decoded;
    bool dec = enc && ProfileCodec::decode(encoded, decoded);
    out[0] = static_cast<double>(engine.all_beams().size());
    out[1] = static_cast<double>(engine.selected_ids().size());
    out[2] = static_cast<double>(matches.size());
    out[3] = static_cast<double>(applied.affected);
    out[4] = info.has_value() ? 1.0 : 0.0;
    out[5] = static_cast<double>(encoded.size());
    out[6] = dec ? 1.0 : 0.0;
    return 7;
}

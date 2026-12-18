#include "lumen/playinter/playinter_c.h"
#include "lumen/playinter/playinter.hpp"

using namespace lumen::playinter;

namespace {
Entry make(const char* id, const char* name, const char* cue, Kind kind, int page, int slot,
           std::vector<std::string> tags, bool pinned = false, bool locked = false) {
    Entry e;
    e.id = id; e.name = name; e.cueList = cue; e.kind = kind;
    e.page = page; e.slot = slot; e.tags = std::move(tags);
    e.pinned = pinned; e.locked = locked;
    return e;
}
} // namespace

extern "C" int lumen_playinter_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    Registry reg;
    reg.add(make("main-wash", "Main Wash", "Wash Cues", Kind::Fader, 1, 1, {"wash", "front"}));
    reg.add(make("back-wash", "Back Wash", "Wash Cues", Kind::Fader, 1, 2, {"wash", "back"}));
    reg.add(make("beam-fx", "Beam FX", "Beam Chase", Kind::Effect, 1, 3, {"beam"}));
    reg.add(make("spot-solo", "Spot Solo", "Solo", Kind::Button, 1, 4, {"spot"}, true));
    reg.add(make("house", "House Lights", "House", Kind::Master, 1, 5, {"house"}, false, true));
    reg.add(make("front-group", "Front Group", "", Kind::GroupMaster, 2, 1, {"front"}));
    reg.add(make("strobe", "Strobe", "FX", Kind::Button, 2, 2, {"fx", "strobe"}));
    reg.add(make("haze-rate", "Haze Rate", "", Kind::Encoder, 2, 3, {"haze"}));

    Filter f;
    f.query = "wash";
    const auto matches = reg.search(f);
    reg.select("main-wash");
    reg.select("back-wash", true);
    const BatchResult batch = reg.batchSetState({"main-wash", "back-wash", "missing-id"},
                                                State::On);
    const std::string encoded = reg.encode();
    Registry restored;
    const bool codecOk = restored.decode(encoded) && restored.size() == reg.size() &&
                         restored.selection() == reg.selection() &&
                         restored.activeCount() == reg.activeCount();

    out[0] = static_cast<double>(reg.size());
    out[1] = static_cast<double>(matches.size());
    out[2] = static_cast<double>(batch.changed);
    out[3] = static_cast<double>(batch.missing);
    out[4] = static_cast<double>(reg.a11yNodes().size());
    out[5] = static_cast<double>(encoded.size());
    out[6] = codecOk ? 1.0 : 0.0;
    return 7;
}

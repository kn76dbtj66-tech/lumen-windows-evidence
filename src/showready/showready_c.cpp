#include "lumen/showready/showready_c.h"
#include "lumen/showready/showready.hpp"
extern "C" int lumen_showready_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    using namespace lumen::showready;
    Registry reg;
    Show s; s.id = "verdi"; s.name = "Teatro Verdi"; s.demoMode = true;
    s.items = standardChecklist();
    s.fixtures = {Fixture{"wash-1", "Wash 1", {"front"}, true}, Fixture{"beam-1", "Beam 1", {"back"}, true}};
    reg.upsertShow(s);
    for (const auto& item : s.items) reg.setItemStatus("verdi", item.id, Status::Pass, "ok");
    const Show* show = reg.find("verdi");
    const auto ev = evaluate(*show);
    const auto enc = encode(*show);
    Show dec;
    const bool codec = decode(enc, dec) && encode(dec) == enc;
    out[0] = static_cast<double>(show->items.size());
    out[1] = ev.ready ? 1.0 : 0.0;
    out[2] = static_cast<double>(ev.pass);
    out[3] = static_cast<double>(ev.blockers.size());
    out[4] = static_cast<double>(show->fixtures.size());
    out[5] = kPhysicalOutputEnabled ? 1.0 : 0.0;
    out[6] = codec ? 1.0 : 0.0;
    return 7;
}

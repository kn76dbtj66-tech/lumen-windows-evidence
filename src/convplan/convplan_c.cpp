#include "lumen/convplan/convplan_c.h"
#include "lumen/convplan/convplan.hpp"
extern "C" int lumen_convplan_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    using namespace lumen::convplan;
    Registry reg;
    auto row = [](const char* id, double w, Status s, Platform p, bool complete) {
        LedgerRow r; r.id = id; r.weight = w; r.status = s; r.platform = p;
        r.depth_complete = complete;
        if (complete) {
            r.ai_hooks = {true, true, true, true, true, true};
            r.perf_budget = {true, true, true};
        }
        r.tags = {"windows", "evidence"};
        return r;
    };
    reg.add_row(row("S-verified-linux", 10.0, Status::verified, Platform::posix_target, true));
    reg.add_row(row("S-implemented", 8.0, Status::implemented, Platform::multi_target, true));
    reg.add_row(row("S-incomplete", 6.0, Status::implemented, Platform::multi_target, false));
    reg.add_row(row("S-blocked", 10.0, Status::blocked, Platform::windows_target, true));
    for (const char* id : {"S-verified-linux", "S-implemented", "S-incomplete", "S-blocked"}) {
        SuiteResult s; s.row_id = id; s.platform = Platform::windows_target; s.passed = true;
        s.checks = {"build", "ctest"};
        reg.add_suite(s);
    }
    const auto rep = reg.evaluate_windows_conversion();
    double converted = 0.0;
    for (const auto& c : rep.rows) if (c.converted) converted += 1.0;
    const auto enc = reg.encode();
    const auto dec = Registry::decode(enc);
    out[0] = static_cast<double>(rep.rows.size());
    out[1] = converted;
    out[2] = rep.points_before;
    out[3] = rep.points_after;
    out[4] = rep.points_gained;
    out[5] = 0.0;
    for (const auto& c : rep.rows) if (c.row_id == "S-blocked" && c.converted) out[5] = 1.0;
    out[6] = (dec && dec->rows().size() == rep.rows.size()) ? 1.0 : 0.0;
    return 7;
}

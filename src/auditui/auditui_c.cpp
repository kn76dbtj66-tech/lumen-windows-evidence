// Coordinator C ABI for Luna Max S27.04 audit trail UI.
#include "lumen/auditui/auditui.hpp"
using namespace lumen::auditui;
extern "C" {
int lumen_auditui_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    AuditTrail t;
    t.append({1000, "antonio", "patch.add", "wash1", "ok", "", ""});
    t.append({1100, "claudio", "cue.store", "cue1", "ok", "", ""});
    t.append({1200, "antonio", "cue.go", "cue1", "ok", "", ""});
    Filter f; f.user = "antonio";
    auto page = t.query(f, {0, 1});
    auto csv = t.export_csv(f);
    auto ver = t.verify();
    auto tampered = t.entries();
    tampered[1].result = "hacked";
    auto bad = AuditTrail::verify_entries(tampered);
    auto plan = t.plan_retention({100, 1}, 2000);
    out[0] = static_cast<double>(t.size());
    out[1] = static_cast<double>(page.total_matches);
    out[2] = page.has_more ? 1 : 0;
    out[3] = ver.valid ? 1 : 0;
    out[4] = bad.valid ? 0 : 1;
    out[5] = static_cast<double>(csv.size());
    out[6] = static_cast<double>(plan.retained_count);
    return 7;
}
}

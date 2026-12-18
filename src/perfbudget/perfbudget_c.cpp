// Coordinator C ABI for Luna Max S41.06 low-power perf budgets.
#include "lumen/perfbudget/perfbudget.hpp"
using namespace lumen::perfbudget;
extern "C" {
int lumen_perfbudget_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    auto lp = low_power_laptop();
    VirtualClock clock;
    RuntimeMonitor mon(lp, clock);
    AdmissionController adm;
    mon.bind_admission(adm);
    Measurement good{30, 1200, 25, 600, 4000, 55};
    mon.record(good);
    auto r1 = mon.report();
    Measurement hot{95, 6000, 5, 3000, 20000, 92};
    for (int i = 0; i < 4; ++i) { clock.advance_ms(1000); mon.record(hot); }
    auto r2 = mon.report();
    auto dmx = adm.try_submit(1, ThreadRole::DmxFrame);
    auto ai = adm.try_submit(2, ThreadRole::AiDispatcher);
    out[0] = lp.max_cpu_percent;
    out[1] = lp.max_ram_mb;
    out[2] = r1.within_budget ? 1 : 0;
    out[3] = static_cast<double>(r2.violations.size());
    out[4] = static_cast<double>(static_cast<int>(r2.degradation));
    out[5] = dmx == AdmissionResult::RejectedRealtimeThread ? 1 : 0;
    out[6] = ai == AdmissionResult::Accepted ? 1 : 0;
    return 7;
}
}

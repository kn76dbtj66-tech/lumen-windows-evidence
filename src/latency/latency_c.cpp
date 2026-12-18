// Coordinator C ABI for Luna Max S28.03 latency profiling.
#include "lumen/latency/latency.hpp"
using namespace lumen::latency;
extern "C" {
int lumen_latency_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Recorder rec;
    for (int i = 0; i < 100; ++i) {
        rec.record(Stage::preprocess, 1.0 + (i % 5) * 0.2);
        rec.record(Stage::infer, 8.0 + (i % 10) * 0.8);
        rec.record(Stage::postprocess, 0.5 + (i % 3) * 0.1);
    }
    Budget budget; budget.stage_ms = {3.0, 12.0, 2.0}; budget.total_ms = 17.0;
    auto rep = compare_budget(rec, budget);
    auto advice = advise(rec);
    Baseline base = capture_baseline(rec);
    Recorder slow = rec;
    for (int i = 0; i < 100; ++i) slow.record(Stage::infer, 30.0);
    auto regs = detect_regressions(slow, base);
    out[0] = rec.stats(Stage::infer).p50_ms;
    out[1] = rec.stats(Stage::infer).p95_ms;
    out[2] = rec.stats(Stage::infer).p99_ms;
    out[3] = rep.within_budget ? 1 : 0;
    out[4] = advice.empty() ? -1 : static_cast<double>(static_cast<int>(advice[0].stage));
    out[5] = regs[1].regressed ? 1 : 0;
    out[6] = static_cast<double>(rec.sample_count());
    return 7;
}
}

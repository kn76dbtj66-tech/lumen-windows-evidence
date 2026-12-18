// Coordinator C ABI for Luna Max S39.25 loopback diagnostics (SIM only).
#include "lumen/loopdiag/loopdiag.hpp"
#include <cstdint>
using namespace lumen::loopdiag;
static DiagnosticReport run_case(CableModel cable) {
    VirtualClock clock;
    DiagnosticConfig cfg;
    cfg.expected_frame_period_us = 25000;
    cfg.max_timing_jitter_us = 5000;
    cfg.max_channel_error_rate = 0.05;
    cfg.max_total_error_rate = 0.05;
    cfg.minimum_frames = 4;
    LoopbackDiagnostics diag(clock, cable, cfg);
    for (int f = 0; f < 8; ++f) {
        Frame fr; fr.sequence = f; fr.timestamp_us = clock.now_us();
        for (int c = 0; c < 64; ++c)
            fr.channels.push_back(static_cast<std::uint8_t>((f * 7 + c * 3) % 256));
        diag.send_frame(fr);
        clock.advance(25000);
    }
    return diag.report();
}
extern "C" {
int lumen_loopdiag_demo(double* out, int cap) {
    if (!out || cap < 6) return -1;
    CableModel good; good.length_m = 30; good.terminated = true;
    CableModel open_c = good; open_c.electrical_fault = ElectricalFault::open;
    CableModel noterm = good; noterm.terminated = false; noterm.reflection_rate = 0.4;
    CableModel noisy = good; noisy.noise_rate = 0.3;
    auto r_good = run_case(good);
    auto r_open = run_case(open_c);
    auto r_noterm = run_case(noterm);
    auto r_noisy = run_case(noisy);
    out[0] = r_good.passed ? 1 : 0;
    out[1] = r_open.passed ? 1 : 0;
    out[2] = r_noterm.passed ? 1 : 0;
    out[3] = r_noisy.passed ? 1 : 0;
    out[4] = static_cast<double>(r_open.detected_faults.size());
    out[5] = r_noisy.total_error_rate;
    return 6;
}
}

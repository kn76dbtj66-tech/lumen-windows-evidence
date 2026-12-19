// Coordinator C ABI for Luna Max S29.01 automatic SIM pipeline model.
#include "lumen/autoe2e/autoe2e.hpp"
using namespace lumen::autoe2e;
extern "C" {
int lumen_autoe2e_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Engine e;
    PipelineResult drop = e.process(AudioFeatures{0.9, 0.9, true});
    PipelineResult calm = e.process(AudioFeatures{0.1, 0.05, false});
    bool tightened = e.tightenSafety(0.5, 1.0, true);
    e.tightenSafety(0.9, 3.0, true); // coordinator fix: tighten clamps, never loosens
    bool loosen_rejected = e.config().safety.maxIntensity <= 0.5 &&
                           e.config().safety.maxStrobeHz <= 1.0;
    e.setManualTakeover(true);
    PipelineResult manual = e.process(AudioFeatures{0.9, 0.9, true});
    auto back = decodeConfig(encodeConfig(e.config()));
    out[0] = drop.status == ProcessStatus::Applied ? 1 : 0;
    out[1] = drop.safeIntent.strobeHz <= 3.0 ? 1 : 0;
    out[2] = calm.safeIntent.intensity < drop.safeIntent.intensity ? 1 : 0;
    out[3] = tightened && loosen_rejected ? 1 : 0;
    out[4] = manual.status == ProcessStatus::ManualTakeover ? 1 : 0;
    out[5] = back.has_value() ? 1 : 0;
    out[6] = static_cast<double>(drop.latency.totalUs);
    return 7;
}
}

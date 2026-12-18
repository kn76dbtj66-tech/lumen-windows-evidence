#include "lumen/audrobust/audrobust_c.h"
#include "lumen/audrobust/audrobust.hpp"
#include <limits>
int lumen_audrobust_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::audrobust;
    Profile profile;
    profile.channels = 1;
    profile.frame_samples = 4;
    profile.max_frame_samples = 4;
    auto validation = validate_profile(profile);
    Analyzer analyzer;
    CaptureFrame frame;
    frame.sequence = 1; frame.timestamp_ns = 1000; frame.channels = 1;
    frame.samples = {0.1f, -0.2f, 0.3f, -0.5f};
    frame.declared_samples = frame.samples.size();
    auto result = analyzer.analyze(profile, frame);
    CaptureFrame broken = frame;
    broken.sequence = 2; broken.timestamp_ns = 2000;
    broken.samples[0] = std::numeric_limits<float>::quiet_NaN();
    auto bad = analyzer.analyze(profile, broken);
    Profile recovering = profile;
    recovering.recovery = RecoveryPolicy::drop_invalid_samples;
    Analyzer analyzer2;
    auto recovered = analyzer2.analyze(recovering, broken);
    auto encoded = encode_profile(profile);
    auto decoded = encoded.ok() ? decode_profile(encoded.data) : DecodeResult{};
    out[0] = static_cast<double>(validation.errors.size());
    out[1] = static_cast<double>(result.metrics.analyzed_samples);
    out[2] = static_cast<double>(result.diagnostics.size());
    out[3] = result.metrics.peak * 1000.0;
    out[4] = !bad.ok() ? 1.0 : 0.0;
    out[5] = recovered.recovered ? 1.0 : 0.0;
    out[6] = decoded.ok() ? 1.0 : 0.0;
    return 7;
}

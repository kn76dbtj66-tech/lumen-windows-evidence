#include "lumen/modules/performance.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

namespace lumen::modules {

std::vector<VirtualFixture> makeVirtualRig(int count) {
    std::vector<VirtualFixture> rig;
    rig.reserve(std::max(0, count));
    const BeamClass classes[] = {BeamClass::Beam, BeamClass::Spot, BeamClass::Wash,
                                 BeamClass::Profile, BeamClass::Fresnel};
    for (int i = 0; i < count; ++i) {
        VirtualFixture f;
        f.optics = OpticalEngine::preset(classes[i % 5]);
        // Deterministic pseudo-variation (no RNG state).
        double a = std::fmod(i * 0.61803398875, 1.0);
        double b = std::fmod(i * 0.38196601125, 1.0);
        f.state.dimmer = 0.3 + 0.7 * a;
        f.state.zoom = b;
        f.state.focus = 0.5;
        f.state.color = {a, b, 1.0 - a};
        f.throwM = 6.0 + 14.0 * b;
        f.panDeg = -180 + 360 * a;
        f.tiltDeg = -60 + 120 * b;
        rig.push_back(f);
    }
    return rig;
}

double PerformanceHarness::evaluateFrame(std::vector<VirtualFixture>& rig, double timeSec) {
    double checksum = 0;
    for (std::size_t i = 0; i < rig.size(); ++i) {
        auto& f = rig[i];
        // Animate like a running effect: pan/tilt sine, dimmer wave.
        double ph = timeSec * 0.5 + static_cast<double>(i) * 0.05;
        f.state.dimmer = 0.5 + 0.5 * std::sin(ph);
        f.panDeg = 180.0 * std::sin(ph * 0.7);
        ConeResult cone = OpticalEngine::evaluate(f.optics, f.state, f.throwM);
        double centre = OpticalEngine::intensityAt(f.optics, f.state, 0, f.throwM);
        double edge = OpticalEngine::intensityAt(f.optics, f.state, cone.beamAngleDeg * 0.5, f.throwM);
        checksum += cone.peakIntensityRel + cone.radiusAtDistanceM + centre + edge +
                    cone.color.r + cone.color.g + cone.color.b + f.panDeg * 1e-6;
    }
    return checksum;
}

BenchResult PerformanceHarness::benchmark(int fixtureCount, int frames) {
    BenchResult r;
    r.fixtureCount = fixtureCount;
    r.frames = std::max(1, frames);
    auto rig = makeVirtualRig(fixtureCount);
    // Warm-up frame (not timed).
    double checksum = evaluateFrame(rig, 0);
    double minMs = 1e30, maxMs = 0, totalMs = 0;
    for (int frame = 0; frame < r.frames; ++frame) {
        auto t0 = std::chrono::steady_clock::now();
        checksum += evaluateFrame(rig, frame / 60.0);
        auto t1 = std::chrono::steady_clock::now();
        double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        totalMs += ms;
        minMs = std::min(minMs, ms);
        maxMs = std::max(maxMs, ms);
    }
    r.totalMs = totalMs;
    r.avgFrameMs = totalMs / r.frames;
    r.minFrameMs = minMs;
    r.maxFrameMs = maxMs;
    r.fixturesPerSecond = r.avgFrameMs > 0 ? fixtureCount * 1000.0 / r.avgFrameMs : 0;
    r.checksum = checksum;
    r.within60Fps = r.avgFrameMs < 1000.0 / 60.0;
    return r;
}

std::vector<BenchResult> PerformanceHarness::benchmarkStandard(int frames) {
    std::vector<BenchResult> out;
    for (int n : {24, 100, 250, 500, 1000}) out.push_back(benchmark(n, frames));
    return out;
}

std::string PerformanceHarness::report(const std::vector<BenchResult>& results) {
    std::string out = "LUMEN performance harness (virtual fixtures, optics frame evaluation)\n";
    out += "fixtures  frames  avg_ms   min_ms   max_ms   fixtures/s   60fps\n";
    char buf[256];
    for (auto& r : results) {
        std::snprintf(buf, sizeof(buf), "%8d  %6d  %7.3f  %7.3f  %7.3f  %11.0f   %s\n",
                      r.fixtureCount, r.frames, r.avgFrameMs, r.minFrameMs, r.maxFrameMs,
                      r.fixturesPerSecond, r.within60Fps ? "yes" : "NO");
        out += buf;
    }
    out += "Note: CPU model evaluation only (no rendering/GPU, no physical output).\n";
    return out;
}

} // namespace lumen::modules

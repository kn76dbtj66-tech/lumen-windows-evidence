#pragma once
// Performance benchmark harness: frame evaluation timing for virtual fixture
// counts 24/100/250/500/1000. Evaluates optics + dimming + color per fixture
// (the per-frame CPU work a visualizer does). Demo/virtual only.
#include "lumen/modules/optical_engine.hpp"
#include <string>
#include <vector>

namespace lumen::modules {

struct VirtualFixture {
    OpticalFixture optics;
    OpticalState state;
    double throwM = 10.0;
    double panDeg = 0, tiltDeg = 0;
};
std::vector<VirtualFixture> makeVirtualRig(int count); // deterministic pseudo-varied rig

struct BenchResult {
    int fixtureCount = 0;
    int frames = 0;
    double totalMs = 0, avgFrameMs = 0, minFrameMs = 0, maxFrameMs = 0;
    double fixturesPerSecond = 0;
    double checksum = 0; // prevents optimizing the work away; deterministic
    bool within60Fps = false; // avg frame < 16.67 ms
};

class PerformanceHarness {
public:
    // Evaluate one frame over the rig at time t; returns checksum.
    static double evaluateFrame(std::vector<VirtualFixture>& rig, double timeSec);
    static BenchResult benchmark(int fixtureCount, int frames = 60);
    static std::vector<BenchResult> benchmarkStandard(int frames = 60); // 24/100/250/500/1000
    static std::string report(const std::vector<BenchResult>& results);
};

} // namespace lumen::modules

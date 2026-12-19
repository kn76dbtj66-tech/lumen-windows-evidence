// perfprofile tests: tier model, quality scaling, AI tier, governor.
#include "lumen/perfprofile/hardware.hpp"
#include "lumen/perfprofile/profile.hpp"
#include "lumen/perfprofile/ai_tier.hpp"
#include "lumen/perfprofile/governor.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
using namespace lumen::perfprofile;
static int checks = 0, fails = 0;
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { ++fails; \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); } } while (0)
#define NEAR(a, b, tol, msg) CHECK(std::abs((a) - (b)) <= (tol), msg)

static HardwareInfo rig(int cores, int phys, double ghz, double ram,
                        GpuClass gpu, double vram) {
    HardwareInfo h;
    h.logicalCores = cores; h.physicalCores = phys; h.cpuFreqGHz = ghz;
    h.ramGB = ram; h.gpu = gpu; h.vramGB = vram;
    return h;
}

int main() {
    // ------------------------------------------------------------ GPU names
    CHECK(classifyGpuName("NVIDIA GeForce RTX 4090") == GpuClass::DiscreteHigh, "4090 high");
    CHECK(classifyGpuName("NVIDIA GeForce RTX 4070 Ti") == GpuClass::DiscreteHigh, "4070ti high not mid");
    CHECK(classifyGpuName("RTX 4060 Laptop GPU") == GpuClass::DiscreteMid, "4060 mid");
    CHECK(classifyGpuName("GeForce GTX 1650") == GpuClass::DiscreteEntry, "1650 entry");
    CHECK(classifyGpuName("Intel(R) Iris(R) Xe Graphics") == GpuClass::IntegratedHigh, "iris xe");
    CHECK(classifyGpuName("Intel UHD Graphics 630") == GpuClass::Integrated, "uhd");
    CHECK(classifyGpuName("AMD Radeon 780M") == GpuClass::IntegratedHigh, "780m");
    CHECK(classifyGpuName("VideoCore VII") == GpuClass::Integrated, "videocore");
    CHECK(classifyGpuName("llvmpipe (LLVM 17)") == GpuClass::Software, "llvmpipe");
    CHECK(classifyGpuName("Apple M3 Pro") == GpuClass::AppleSilicon, "apple silicon");
    CHECK(classifyGpuName("") == GpuClass::Unknown, "empty gpu unknown");
    CHECK(classifyGpuName("Mystery Accelerator 9000") == GpuClass::Unknown,
          "unknown gpu never guessed up");

    // ------------------------------------------------------------ scores
    CHECK(ramScore(0) == 0 && ramScore(2) < ramScore(8) &&
          ramScore(8) < ramScore(16) && ramScore(16) < ramScore(32) &&
          ramScore(64) == 100, "ram curve monotonic");
    NEAR(ramScore(16), 70, 0.01, "ram anchor 16GB");
    auto weak = rig(2, 2, 1.6, 4, GpuClass::Integrated, 0);
    auto strong = rig(16, 8, 4.5, 32, GpuClass::DiscreteHigh, 16);
    CHECK(cpuScore(strong) > cpuScore(weak) + 30, "cpu score spread");
    CHECK(gpuScore(strong) > 95 && gpuScore(weak) == 25, "gpu scores");
    auto vramStarved = rig(8, 8, 3.5, 16, GpuClass::DiscreteMid, 4);
    auto vramRich = rig(8, 8, 3.5, 16, GpuClass::DiscreteMid, 16);
    CHECK(gpuScore(vramRich) > gpuScore(vramStarved), "vram bonus");
    HardwareInfo unknown;
    CHECK(cpuScore(unknown) == 0 && gpuScore(unknown) == 0 &&
          confidence(unknown) == 0, "unknown hw scores zero");
    CHECK(confidence(strong) > 0.9, "full hw confidence");

    // ------------------------------------------------------------ tiers
    CHECK(classify(strong).tier == Tier::Ultra, "strong rig ultra");
    CHECK(classify(weak).tier <= Tier::Low, "weak rig low/potato");
    auto mid = rig(12, 6, 3.8, 16, GpuClass::DiscreteEntry, 6);
    auto midRep = classify(mid);
    CHECK(midRep.tier == Tier::Medium || midRep.tier == Tier::High, "mid rig tier");
    CHECK(!midRep.rationale.empty() && midRep.bottleneck != "none",
          "report rationale+bottleneck");
    // Hard caps beat averages.
    auto gpuRichRamPoor = rig(16, 8, 4.5, 4, GpuClass::DiscreteHigh, 16);
    CHECK(classify(gpuRichRamPoor).tier == Tier::Low, "ram cap beats gpu");
    CHECK(classify(gpuRichRamPoor).bottleneck == "ram", "bottleneck ram");
    auto igpuRig = rig(16, 8, 4.5, 32, GpuClass::Integrated, 0);
    CHECK(classify(igpuRig).tier == Tier::Medium, "igpu cap medium");
    auto pi = rig(4, 4, 2.4, 8, GpuClass::Integrated, 0);
    pi.isArm = true; pi.isRaspberryPi = true;
    CHECK(classify(pi).tier <= Tier::Low, "pi capped low");
    auto sw = rig(16, 8, 4.5, 32, GpuClass::Software, 0);
    CHECK(classify(sw).tier == Tier::Potato, "software rendering potato");
    CHECK(classify(unknown).tier <= Tier::Medium, "unknown hw conservative");
    CHECK(tierFromScore(90) == Tier::Ultra && tierFromScore(50) == Tier::Medium &&
          tierFromScore(10) == Tier::Potato, "tier bands");
    CHECK(tierFromName("high") == Tier::High &&
          tierFromName("bogus", Tier::Low) == Tier::Low, "tier names");

    // Detection on this machine: sane, non-crashing, honest.
    auto detected = detectHardware();
    CHECK(detected.logicalCores > 0, "detect cores");
    CHECK(detected.ramGB > 0, "detect ram");
    std::printf("detected: cores=%d ram=%.1fGB gpu=%s tier=%s conf=%.0f%%\n",
                detected.logicalCores, detected.ramGB,
                gpuClassName(detected.gpu),
                tierName(classify(detected).tier),
                confidence(detected) * 100);

    // ------------------------------------------------------------ presets
    auto potato = presetFor(Tier::Potato);
    auto ultra = presetFor(Tier::Ultra);
    CHECK(potato.targetFps == 30 && ultra.targetFps == 120, "fps per tier");
    CHECK(qualityScore(ultra) > qualityScore(presetFor(Tier::High)) &&
          qualityScore(presetFor(Tier::High)) > qualityScore(presetFor(Tier::Medium)) &&
          qualityScore(presetFor(Tier::Medium)) > qualityScore(presetFor(Tier::Low)) &&
          qualityScore(presetFor(Tier::Low)) > qualityScore(potato),
          "quality monotonic across tiers");
    for (Tier t : {Tier::Potato, Tier::Low, Tier::Medium, Tier::High, Tier::Ultra})
        for (PowerMode m : {PowerMode::BatterySaver, PowerMode::Balanced,
                            PowerMode::Performance, PowerMode::MaxPerformance})
            CHECK(isValid(presetFor(t, m)), "every preset valid");
    auto saver = presetFor(Tier::High, PowerMode::BatterySaver);
    auto balanced = presetFor(Tier::High, PowerMode::Balanced);
    CHECK(saver.targetFps == 30 && !saver.backgroundBlur && !saver.reflections &&
          saver.renderScale < balanced.renderScale &&
          saver.aiUpdateHz < balanced.aiUpdateHz, "battery saver derates");
    auto maxPerfLow = presetFor(Tier::Low, PowerMode::MaxPerformance);
    CHECK(maxPerfLow.targetFps == 30, "max-perf does not overpromise weak hw");
    CHECK(presetFor(Tier::High, PowerMode::MaxPerformance).targetFps == 120,
          "max-perf lifts high tier");

    // Battery derating.
    auto onMains = applyBattery(balanced, 10, false);
    CHECK(onMains.renderScale == balanced.renderScale, "mains ignores battery");
    auto mild = applyBattery(balanced, 40, true);
    CHECK(mild.renderScale < balanced.renderScale && !mild.backgroundBlur &&
          mild.targetFps == balanced.targetFps, "mild battery derate");
    auto critical = applyBattery(balanced, 15, true);
    CHECK(critical.targetFps == 30 && critical.antialiasSamples == 0 &&
          critical.renderScale < mild.renderScale, "critical battery derate");
    CHECK(applyBattery(balanced, -1, true).renderScale == balanced.renderScale,
          "unknown battery no derate");

    // Ladder: monotonic down to a floor, back up to (not past) ceiling.
    auto p = presetFor(Tier::High);
    double prevQ = qualityScore(p);
    int steps = 0;
    while (stepDown(p)) {
        ++steps;
        CHECK(qualityScore(p) <= prevQ + 1e-9, "stepDown never raises quality");
        prevQ = qualityScore(p);
        CHECK(steps < 100, "ladder terminates");
    }
    CHECK(steps >= 8, "ladder has depth");
    CHECK(!stepDown(p), "floor reached");
    auto ceiling = presetFor(Tier::High);
    int upSteps = 0;
    while (stepUp(p, ceiling)) {
        ++upSteps;
        CHECK(qualityScore(p) <= qualityScore(ceiling) + 1e-9,
              "stepUp never exceeds ceiling");
        CHECK(upSteps < 100, "up ladder terminates");
    }
    CHECK(p.backgroundBlur && p.reflections && p.renderScale >= ceiling.renderScale - 0.02,
          "ladder restores to ceiling");
    CHECK(qualityScore(degraded(ceiling, 3)) < qualityScore(ceiling),
          "degraded() cheaper");

    // Cost model.
    CHECK(estimateFrameMs(ultra, weak) > estimateFrameMs(potato, weak),
          "ultra costs more than potato");
    CHECK(estimateFrameMs(balanced, strong) < estimateFrameMs(balanced, weak),
          "strong hw renders faster");
    CHECK(estimateVramMB(ultra) > estimateVramMB(potato), "vram scales");
    CHECK(fits(potato, pi), "potato fits pi");
    CHECK(!fits(ultra, weak), "ultra does not fit weak hw");
    CHECK(fits(balanced, strong), "balanced-high fits strong hw");

    // Serialisation round-trip + hostile input clamping.
    auto ser = serialize(ceiling);
    auto parsed = parseProfile(ser);
    CHECK(parsed.has_value() && parsed->name == ceiling.name &&
          parsed->maxBeams == ceiling.maxBeams &&
          std::abs(parsed->renderScale - ceiling.renderScale) < 0.001 &&
          parsed->reflections == ceiling.reflections, "serialize round-trip");
    auto hostile = parseProfile("renderScale=99\nmaxBeams=-5\ntargetFps=99999\n");
    CHECK(hostile.has_value() && isValid(*hostile) &&
          hostile->renderScale <= 1.5 && hostile->targetFps <= 240,
          "hostile profile clamped");
    CHECK(!parseProfile("").has_value(), "empty profile rejected");
    CHECK(powerModeFromName("battery-saver") == PowerMode::BatterySaver &&
          powerModeFromName("bogus") == PowerMode::Balanced, "power names");
    auto forHw = profileFor(strong, PowerMode::Balanced);
    CHECK(forHw.tier == Tier::Ultra, "profileFor uses classified tier");

    // ------------------------------------------------------------ AI tiers
    auto specs = allSpecs();
    CHECK(specs.size() == 6, "six ai tiers");
    for (std::size_t i = 1; i < specs.size(); ++i)
        CHECK(specs[i].ramMB >= specs[i - 1].ramMB, "ai ram monotonic");
    CHECK(specFor(AiTier::RulesOnly).director && !specFor(AiTier::RulesOnly).copilot,
          "rules director-only");
    CHECK(specFor(AiTier::Large).vision && specFor(AiTier::Large).voice,
          "large full features");
    CHECK(selectAiTier(strong, PowerMode::MaxPerformance) == AiTier::Large,
          "strong hw large ai");
    CHECK(selectAiTier(strong, PowerMode::Balanced) == AiTier::Medium,
          "balanced caps ai medium");
    CHECK(selectAiTier(strong, PowerMode::BatterySaver) == AiTier::Tiny,
          "battery saver caps ai tiny");
    CHECK(selectAiTier(weak, PowerMode::Performance) <= AiTier::Tiny,
          "weak hw tiny/rules ai");
    CHECK(selectAiTier(pi, PowerMode::Performance) <= AiTier::Small,
          "pi ai capped small");
    CHECK(selectAiTier(strong, PowerMode::Performance, 0.9) == AiTier::Tiny,
          "hot machine ai tiny");
    CHECK(selectAiTier(strong, PowerMode::Performance, 0.99) == AiTier::RulesOnly,
          "thermal emergency rules only");
    auto dying = strong; dying.onBattery = true; dying.batteryPercent = 10;
    CHECK(selectAiTier(dying, PowerMode::Performance) == AiTier::RulesOnly,
          "dying battery rules only");
    CHECK(canRun(specFor(AiTier::RulesOnly), unknown), "rules always run");
    CHECK(!canRun(specFor(AiTier::Large), weak), "large cannot run weak");
    auto chain = fallbackChain(AiTier::Medium);
    CHECK(chain.size() == 4 && chain.front() == AiTier::Medium &&
          chain.back() == AiTier::RulesOnly, "fallback chain to rules");
    CHECK(fallbackChain(AiTier::Off).size() == 1, "off chain");
    CHECK(recommendQuantizationBits(weak) == 4, "weak hw 4-bit");
    CHECK(estimateLatencyMs(specFor(AiTier::Medium), strong) <
          estimateLatencyMs(specFor(AiTier::Medium), weak),
          "latency scales with hw");
    CHECK(estimateTokensPerSec(specFor(AiTier::Small), strong) >
          estimateTokensPerSec(specFor(AiTier::Small), weak),
          "tokens/s scales with hw");
    CHECK(aiTierFromName("tiny") == AiTier::Tiny &&
          aiTierFromName("bogus") == AiTier::RulesOnly, "ai tier names");

    // ------------------------------------------------------------ governor
    {
        FrameBudgetGovernor g(60, 5);
        g.cooldownFrames = 10; g.downStreakFrames = 5; g.upStreakFrames = 20;
        GovernorDecision d;
        for (int i = 0; i < 200; ++i) d = g.feed(16.7);  // exactly on budget
        CHECK(g.level() == 0 && !d.changed, "on-budget stays level 0");
        for (int i = 0; i < 200; ++i) d = g.feed(40.0);  // way over (>2x = dropped)
        CHECK(g.level() >= 2, "over-budget steps down repeatedly");
        auto st = g.stats();
        CHECK(st.frames == 400 && st.dropped > 0 && st.p95Ms > 25 &&
              st.headroom01 < 0, "stats over budget");
    }
    {
        FrameBudgetGovernor g(60, 5);
        g.cooldownFrames = 10; g.downStreakFrames = 5; g.upStreakFrames = 20;
        for (int i = 0; i < 100; ++i) g.feed(40.0);
        int degradedLevel = g.level();
        CHECK(degradedLevel > 0, "degraded under load");
        for (int i = 0; i < 600; ++i) g.feed(4.0);  // load gone
        CHECK(g.level() == 0, "recovers to full quality");
        CHECK(g.stats().headroom01 > 0.5, "headroom positive when fast");
    }
    {
        // Hysteresis: alternating around budget must not oscillate.
        FrameBudgetGovernor g(60, 5);
        int changes = 0;
        for (int i = 0; i < 1000; ++i)
            if (g.feed(i % 2 ? 15.0 : 18.5).changed) ++changes;
        CHECK(changes == 0, "dead-band prevents oscillation");
    }
    {
        FrameBudgetGovernor g(60, 5);
        auto d = g.feed(16.0, 0.95);
        CHECK(d.changed && d.reason == GovernorReason::Thermal &&
              g.level() == 1, "thermal forces step down");
        g.setPowerMode(PowerMode::BatterySaver);
        d = g.feed(8.0);
        CHECK(g.level() >= 2 && d.reason == GovernorReason::PowerModeCap,
              "battery saver floor");
        auto manual = g.forceLevel(0);
        CHECK(g.level() >= 2 && !manual.changed,
              "manual cannot break power floor");
        g.setPowerMode(PowerMode::Balanced);
        g.setBattery(10, true);
        g.feed(8.0);
        CHECK(g.level() >= 3, "critical battery floor 3");
        CHECK(g.forceLevel(5).level == 5, "manual degrade allowed");
        g.reset();
        CHECK(g.level() >= 3 && g.stats().frames == 0,
              "reset respects floor, clears stats");
    }
    {
        FrameBudgetGovernor g(120, 5);
        auto split = g.budgetSplit();
        NEAR(split.totalMs, 1000.0 / 120, 0.01, "budget split sums");
        CHECK(split.audioMs >= 1.5 && split.renderMs > split.aiMs,
              "audio slice protected, render largest");
        g.setTargetFps(30);
        NEAR(g.budgetSplit().totalMs, 1000.0 / 30, 0.01, "30fps budget");
        CHECK(FrameBudgetGovernor::degradeActions(0).size() == 1 &&
              FrameBudgetGovernor::degradeActions(3).size() == 3,
              "degrade action list");
        CHECK(std::string(governorReasonName(GovernorReason::Thermal)) == "thermal",
              "reason names");
    }
    {
        // Governor + profile integration: level walks the quality ladder.
        FrameBudgetGovernor g(60, 5);
        g.cooldownFrames = 5; g.downStreakFrames = 3;
        for (int i = 0; i < 300; ++i) g.feed(35.0);
        auto applied = degraded(presetFor(Tier::High), g.level() * 2);
        CHECK(qualityScore(applied) < qualityScore(presetFor(Tier::High)),
              "governor level degrades profile");
        CHECK(estimateFrameMs(applied, mid) <
              estimateFrameMs(presetFor(Tier::High), mid),
              "degraded profile cheaper on mid hw");
    }

    // Bench: classification + governor must be negligible per frame.
    {
        auto t0 = std::chrono::steady_clock::now();
        volatile double sink = 0;
        for (int i = 0; i < 100000; ++i) sink += classify(mid).overallScore;
        double ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - t0).count();
        std::printf("BENCH classify x100k %.2f ms (sink %.0f)\n", ms, (double)sink);
        CHECK(ms < 2000, "classify bench sane");
        FrameBudgetGovernor g(60, 5);
        t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 1000000; ++i) g.feed(16.0);
        ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - t0).count();
        std::printf("BENCH governor feed x1M %.2f ms\n", ms);
        CHECK(ms < 2000, "governor bench sane");
    }

    std::printf("perfprofile: %d checks, %d fails\n", checks, fails);
    return fails ? 1 : 0;
}

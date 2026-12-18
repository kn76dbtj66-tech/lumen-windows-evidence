// LUMEN play16 tests: isotonic, GMM, Lomb-Scargle, min-cost flow,
// exact set cover, beta posterior, PID servo, linear program.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude
//        src/playback2/playback2.cpp src/play16/play16.cpp
//        tests/play16/main.cpp -o /tmp/play16_tests
#include "lumen/play16/play16.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <numeric>

using namespace lumen::play16;
static constexpr double kPi = 3.14159265358979323846;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static Cue cue(double n, ValueMap v) {
    Cue c; c.number = n; c.values = std::move(v); return c;
}
static ParamValue dim(double v) { return {v, AttrClass::Intensity}; }
static Sequence dimStack(std::vector<double> vals) {
    Sequence s; s.tracking = false;
    for (std::size_t i = 0; i < vals.size(); ++i)
        s.cues.push_back(cue(static_cast<double>(i + 1), {{100, dim(vals[i])}}));
    return s;
}

static void testIsotonic() {
    auto r = fitIsotonicIntensity(dimStack({0, 0.8, 0.4, 1.0}));
    CHECK(r.valid && r.blocks.size() == 3);
    CHECK_NEAR(r.fitted[0], 0.0, 1e-12);
    CHECK_NEAR(r.fitted[1], 0.6, 1e-12);
    CHECK_NEAR(r.fitted[2], 0.6, 1e-12);
    CHECK_NEAR(r.fitted[3], 1.0, 1e-12);
    CHECK_NEAR(r.weightedSse, 0.08, 1e-12);
    CHECK_NEAR(r.rSquared, 1.0 - 0.08 / 0.59, 1e-12);
    CHECK(r.violationPairs == 1 && !r.monotoneAlready);
    CHECK_NEAR(r.totalViolation, 0.4, 1e-12);
    CHECK(r.blocks[1].startCue == 2.0 && r.blocks[1].endCue == 3.0);
    CHECK(r.describe().find("isotonic") != std::string::npos);
    // Weighted pool: (3*1 + 1*0)/4 = 0.75.
    IsotonicOptions wo; wo.weights = {3.0, 1.0};
    auto rw = fitIsotonicIntensity(dimStack({1.0, 0.0}), wo);
    CHECK_NEAR(rw.fitted[0], 0.75, 1e-12);
    CHECK_NEAR(rw.fitted[1], 0.75, 1e-12);
    CHECK(rw.blocks.size() == 1);
    // Decreasing fit.
    IsotonicOptions dec; dec.decreasing = true;
    auto rd = fitIsotonicIntensity(dimStack({1.0, 0.2, 0.6, 0.0}), dec);
    CHECK_NEAR(rd.fitted[1], 0.4, 1e-12);
    CHECK_NEAR(rd.fitted[2], 0.4, 1e-12);
    CHECK(rd.violationPairs == 1);
    // Already monotone: identity, R2 = 1.
    auto rm = fitIsotonicIntensity(dimStack({0.1, 0.1, 0.5, 0.9}));
    CHECK(rm.monotoneAlready && rm.weightedSse == 0.0);
    CHECK_NEAR(rm.rSquared, 1.0, 1e-12);
    // Tracking settles before fitting.
    Sequence tr; tr.tracking = true;
    tr.cues.push_back(cue(1, {{100, dim(0.9)}}));
    tr.cues.push_back(cue(2, {}));
    tr.cues.push_back(cue(3, {{100, dim(0.1)}}));
    auto rt = fitIsotonicIntensity(tr);
    CHECK(rt.valid && rt.trace[1] == 0.9);
    CHECK_NEAR(rt.fitted[0], rt.fitted[2], 1e-12);  // pooled flat
    // Invalid.
    IsotonicOptions bad; bad.weights = {1.0};
    CHECK(!fitIsotonicIntensity(dimStack({0.1, 0.2}), bad).valid);
    IsotonicOptions neg; neg.weights = {1.0, -1.0};
    CHECK(!fitIsotonicIntensity(dimStack({0.1, 0.2}), neg).valid);
    CHECK(!fitIsotonicIntensity(Sequence{}).valid);
}

static void testGmm() {
    std::vector<double> vals;
    for (int i = 0; i < 24; ++i) vals.push_back(i % 2 ? 0.25 : 0.15);
    for (int i = 0; i < 24; ++i) vals.push_back(i % 2 ? 0.85 : 0.75);
    GmmOptions o; o.components = 2;
    auto r = fitIntensityMixture(dimStack(vals), o);
    CHECK(r.valid && r.components.size() == 2 && r.converged);
    CHECK_NEAR(r.components[0].mean, 0.2, 1e-6);
    CHECK_NEAR(r.components[1].mean, 0.8, 1e-6);
    CHECK_NEAR(r.components[0].weight, 0.5, 1e-6);
    CHECK_NEAR(r.components[0].variance, 0.0025, 1e-6);
    CHECK(r.assignments[0] == 0 && r.assignments[47] == 1);
    CHECK(r.meanAssignmentEntropy < 1e-6);
    for (auto& resp : r.responsibilities)
        CHECK_NEAR(resp[0] + resp[1], 1.0, 1e-12);
    CHECK(r.describe().find("gmm") != std::string::npos);
    // BIC selection finds the two regimes (Gaussian-spread data, so
    // extra components have nothing real to fit).
    std::vector<double> gauss;
    unsigned long long rng = 88172645463325252ULL;
    auto uni = [&]() {
        rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17;
        return (rng >> 11) * (1.0 / 9007199254740992.0);
    };
    for (int i = 0; i < 120; ++i) {
        const double u1 = std::max(uni(), 1e-12), u2 = uni();
        const double g = std::sqrt(-2.0 * std::log(u1)) *
                         std::cos(2.0 * kPi * u2);
        gauss.push_back((i < 60 ? 0.25 : 0.75) + 0.05 * g);
    }
    GmmOptions sel; sel.selectByBic = true; sel.maxComponents = 4;
    auto rs = fitIntensityMixture(dimStack(gauss), sel);
    CHECK(rs.valid && rs.candidates.size() == 4);
    CHECK(rs.components.size() == 2);
    CHECK(rs.bic <= rs.candidates[0].bic);
    // k=1 is the plain Gaussian: mean/variance of the trace.
    GmmOptions one; one.components = 1;
    auto r1 = fitIntensityMixture(dimStack({0.0, 1.0}), one);
    CHECK_NEAR(r1.components[0].mean, 0.5, 1e-12);
    CHECK_NEAR(r1.components[0].variance, 0.25, 1e-12);
    // Exact duplicates collapse to the variance floor, warned.
    std::vector<double> dup(20, 0.2);
    dup.insert(dup.end(), 20, 0.8);
    auto rcol = fitIntensityMixture(dimStack(dup), o);
    CHECK(rcol.valid);
    CHECK_NEAR(rcol.components[0].mean, 0.2, 1e-9);
    CHECK_NEAR(rcol.components[1].mean, 0.8, 1e-9);
    CHECK(!rcol.warnings.empty());
    // Skewed mixture (90/10) still splits thanks to quantile perturbation.
    std::vector<double> skew(90, 0.1);
    skew.insert(skew.end(), 10, 0.9);
    auto rsk = fitIntensityMixture(dimStack(skew), o);
    CHECK(rsk.valid);
    CHECK_NEAR(rsk.components[0].mean, 0.1, 1e-6);
    CHECK_NEAR(rsk.components[1].mean, 0.9, 1e-6);
    CHECK_NEAR(rsk.components[1].weight, 0.1, 1e-6);
    // Invalid.
    GmmOptions bad; bad.components = 9;
    CHECK(!fitIntensityMixture(dimStack(vals), bad).valid);
    GmmOptions many; many.components = 8;
    CHECK(!fitIntensityMixture(dimStack({0.1, 0.2}), many).valid);
    CHECK(!fitIntensityMixture(Sequence{}).valid);
}

static void testLombScargle() {
    std::vector<TimedSample> s;
    for (int i = 0; i < 80; ++i) {
        const double t = i * 0.37 + 0.11 * std::sin(i * 1.7);
        s.push_back({t, 0.5 + 0.3 * std::cos(2.0 * kPi * t / 5.0 - 0.7)});
    }
    LombScargleOptions o; o.minPeriod = 2.0; o.maxPeriod = 15.0;
    o.gridSize = 2048;
    auto r = analyzeLombScargle(s, o);
    CHECK(r.valid && r.sampleCount == 80);
    CHECK_NEAR(r.bestPeriod, 5.0, 0.1);
    CHECK_NEAR(r.amplitude, 0.3, 0.02);
    CHECK_NEAR(r.fittedMean, 0.5, 0.02);
    CHECK(r.fitRSquared > 0.99);
    CHECK(r.falseAlarmApprox < 1e-6);
    CHECK(r.describe().find("lomb-scargle") != std::string::npos);
    // A different period is found at its own value, not the first's.
    std::vector<TimedSample> s2;
    for (int i = 0; i < 120; ++i) {
        const double t = i * 0.53 + 0.2 * std::cos(i * 2.3);
        s2.push_back({t, 0.4 + 0.2 * std::sin(2.0 * kPi * t / 11.0)});
    }
    LombScargleOptions o2; o2.minPeriod = 3.0; o2.maxPeriod = 30.0;
    auto r2 = analyzeLombScargle(s2, o2);
    CHECK(r2.valid);
    CHECK_NEAR(r2.bestPeriod, 11.0, 0.4);
    // Constant series: zero power, warned, no invented period.
    std::vector<TimedSample> flat;
    for (int i = 0; i < 10; ++i) flat.push_back({i * 1.0, 0.5});
    auto rf = analyzeLombScargle(flat);
    CHECK(rf.valid && rf.bestPower == 0.0 && !rf.warnings.empty());
    // Invalid.
    CHECK(!analyzeLombScargle({{0, 1}, {1, 2}}).valid);
    std::vector<TimedSample> dupT = s;
    dupT[1].time = dupT[0].time;
    CHECK(!analyzeLombScargle(dupT, o).valid);
    LombScargleOptions bad; bad.minPeriod = 10; bad.maxPeriod = 5;
    CHECK(!analyzeLombScargle(s, bad).valid);
}

static void testFlow() {
    FlowProblem p;
    p.nodeCount = 4; p.source = 0; p.sink = 3; p.desiredFlow = 15;
    p.edges = {{0, 1, 10, 1.0, ""}, {0, 2, 10, 3.0, ""},
               {1, 3, 10, 1.0, ""}, {2, 3, 10, 1.0, ""},
               {1, 2, 5, 1.0, ""}};
    auto r = solveMinCostFlow(p);
    CHECK(r.valid && r.feasible && r.flowValue == 15);
    CHECK_NEAR(r.totalCost, 40.0, 1e-9);
    CHECK(r.describe().find("min-cost-flow") != std::string::npos);
    // Maximum flow: 20 units, min-cut certificate matches.
    p.desiredFlow = -1;
    auto rmax = solveMinCostFlow(p);
    CHECK(rmax.valid && rmax.flowValue == 20);
    CHECK_NEAR(rmax.totalCost, 60.0, 1e-9);
    CHECK(rmax.isMinCut && rmax.minCutCapacity == 20);
    // Flow conservation at intermediate nodes.
    for (int node : {1, 2}) {
        long long in = 0, out = 0;
        for (std::size_t i = 0; i < p.edges.size(); ++i) {
            if (p.edges[i].to == node) in += rmax.edgeFlows[i];
            if (p.edges[i].from == node) out += rmax.edgeFlows[i];
        }
        CHECK(in == out);
    }
    // Negative edge costs are honoured.
    FlowProblem neg;
    neg.nodeCount = 3; neg.source = 0; neg.sink = 2; neg.desiredFlow = 5;
    neg.edges = {{0, 1, 5, -2.0, ""}, {1, 2, 5, 1.0, ""},
                 {0, 2, 5, 10.0, ""}};
    auto rn = solveMinCostFlow(neg);
    CHECK(rn.valid && rn.feasible);
    CHECK_NEAR(rn.totalCost, -5.0, 1e-9);
    CHECK(rn.edgeFlows[2] == 0);
    // Desired beyond capacity: infeasible, sends the maximum.
    p.desiredFlow = 25;
    auto rover = solveMinCostFlow(p);
    CHECK(rover.valid && !rover.feasible && rover.flowValue == 20);
    CHECK(rover.isMinCut);
    // Zero desired flow.
    p.desiredFlow = 0;
    auto rzero = solveMinCostFlow(p);
    CHECK(rzero.valid && rzero.feasible && rzero.flowValue == 0);
    // Disconnected sink.
    FlowProblem disc;
    disc.nodeCount = 3; disc.source = 0; disc.sink = 2;
    disc.edges = {{0, 1, 5, 1.0, ""}};
    auto rd = solveMinCostFlow(disc);
    CHECK(rd.valid && rd.flowValue == 0 && rd.isMinCut);
    CHECK(rd.minCutCapacity == 0);
    // Negative cycle rejected; invalid edge rejected.
    FlowProblem cyc;
    cyc.nodeCount = 3; cyc.source = 0; cyc.sink = 2; cyc.desiredFlow = 1;
    cyc.edges = {{0, 1, 1, 1.0, ""}, {1, 0, 1, -5.0, ""},
                 {1, 2, 1, 1.0, ""}};
    CHECK(!solveMinCostFlow(cyc).valid);
    FlowProblem bad = p;
    bad.desiredFlow = 1;
    bad.edges[0].capacity = 0;
    CHECK(!solveMinCostFlow(bad).valid);
}

static void testSetCover() {
    // Greedy picks the cheap pair first and overpays; optimum is 4.
    std::vector<CoverSet> sets = {
        {"left", 2.0, {0, 1, 2}},
        {"right", 2.0, {3, 4, 5}},
        {"pair", 1.2, {0, 3}},
        {"all", 10.0, {0, 1, 2, 3, 4, 5}},
    };
    auto r = solveExactSetCover(6, sets);
    CHECK(r.valid && r.feasible && r.optimalProven);
    CHECK_NEAR(r.totalCost, 4.0, 1e-12);
    CHECK(r.selectedIndices.size() == 2);
    CHECK(r.greedyCost > r.totalCost);
    CHECK_NEAR(r.lowerBound, r.totalCost, 1e-12);
    CHECK(r.describe().find("set-cover") != std::string::npos);
    // Coverage of the selected sets is complete.
    std::vector<char> covered(6, 0);
    for (int i : r.selectedIndices)
        for (int e : sets[static_cast<std::size_t>(i)].covers)
            covered[static_cast<std::size_t>(e)] = 1;
    for (char c : covered) CHECK(c);
    // Uncoverable element: valid but infeasible, named.
    auto ru = solveExactSetCover(4, {{"a", 1.0, {0, 1, 2}}});
    CHECK(ru.valid && !ru.feasible);
    CHECK(ru.uncoverableElements.size() == 1 &&
          ru.uncoverableElements[0] == 3);
    // Empty universe: trivially covered.
    auto re = solveExactSetCover(0, {});
    CHECK(re.valid && re.feasible && re.totalCost == 0.0);
    // Node limit: best found returned, optimality NOT claimed.
    SetCoverOptions lim; lim.nodeLimit = 1;
    auto rl = solveExactSetCover(6, sets, lim);
    CHECK(rl.valid && rl.feasible && !rl.optimalProven);
    CHECK(rl.lowerBound <= 4.0 + 1e-12);
    CHECK(rl.totalCost >= 4.0 - 1e-12);
    // Singletons only: must take them all.
    std::vector<CoverSet> singles;
    for (int i = 0; i < 5; ++i)
        singles.push_back({"s" + std::to_string(i), 1.0 + i, {i}});
    auto rs = solveExactSetCover(5, singles);
    CHECK(rs.optimalProven && rs.selectedIndices.size() == 5);
    CHECK_NEAR(rs.totalCost, 15.0, 1e-12);
    // Invalid.
    CHECK(!solveExactSetCover(3, {{"x", 1.0, {0, 7}}}).valid);
    CHECK(!solveExactSetCover(3, {{"x", 0.0, {0, 1, 2}}}).valid);
    CHECK(!solveExactSetCover(-1, {}).valid);
}

static void testBeta() {
    // Uniform prior, no data: posterior is uniform.
    BetaOptions o; o.futureTrials = 10; o.futureAtLeast = 10;
    auto r = analyzeBetaReliability(0, 0, o);
    CHECK(r.valid);
    CHECK_NEAR(r.mean, 0.5, 1e-12);
    CHECK_NEAR(r.median, 0.5, 1e-9);
    CHECK_NEAR(r.ciLow, 0.025, 1e-9);
    CHECK_NEAR(r.ciHigh, 0.975, 1e-9);
    CHECK_NEAR(r.probAboveThreshold, 0.1, 1e-12);  // threshold 0.9
    // Beta-binomial with uniform prior is uniform on 0..10.
    CHECK_NEAR(r.predictiveAtLeast, 1.0 / 11.0, 1e-12);
    CHECK(r.mode == -1.0 && r.modeAtBoundary);
    CHECK(r.describe().find("beta-reliability") != std::string::npos);
    // 9/10 with uniform prior: Beta(10,2).
    BetaOptions o2; o2.threshold = 0.5;
    auto r2 = analyzeBetaReliability(9, 10, o2);
    CHECK_NEAR(r2.mean, 10.0 / 12.0, 1e-12);
    CHECK_NEAR(r2.mode, 0.9, 1e-12);
    CHECK_NEAR(r2.predictiveNextSuccess, r2.mean, 1e-15);
    // P(p>0.5) for Beta(10,2) = 1 - 12/2048.
    CHECK_NEAR(r2.probAboveThreshold, 1.0 - 12.0 / 2048.0, 1e-9);
    CHECK(r2.ciLow < r2.mean && r2.mean < r2.ciHigh);
    CHECK(r2.median > r2.mean);  // left-skewed
    // All successes: mode at the boundary 1.
    auto r3 = analyzeBetaReliability(10, 10);
    CHECK(r3.mode == 1.0 && r3.modeAtBoundary);
    CHECK(r3.ciHigh < 1.0 && r3.ciLow > 0.5);
    // More data at the same rate narrows the interval.
    auto rSmall = analyzeBetaReliability(9, 10);
    auto rBig = analyzeBetaReliability(900, 1000);
    CHECK(rBig.ciHigh - rBig.ciLow < rSmall.ciHigh - rSmall.ciLow);
    CHECK_NEAR(rBig.mean, 901.0 / 1002.0, 1e-12);
    // Informative prior pulls the mean.
    BetaOptions strong; strong.priorAlpha = 90; strong.priorBeta = 10;
    auto r4 = analyzeBetaReliability(0, 10, strong);
    CHECK_NEAR(r4.mean, 90.0 / 110.0, 1e-12);
    // Invalid.
    CHECK(!analyzeBetaReliability(11, 10).valid);
    BetaOptions bad; bad.priorAlpha = 0;
    CHECK(!analyzeBetaReliability(1, 2, bad).valid);
    BetaOptions bad2; bad2.credibleLevel = 1.0;
    CHECK(!analyzeBetaReliability(1, 2, bad2).valid);
}

static void testPid() {
    // P-only: steady state y = kp/(1+kp) for unit plant gain.
    PidOptions p;
    p.kp = 2.0; p.ki = 0.0; p.kd = 0.0;
    p.outputMax = 10.0; p.plantTau = 0.2; p.dt = 0.005; p.steps = 2000;
    auto r = simulatePidServo(p);
    CHECK(r.valid);
    CHECK_NEAR(r.outputs.back(), 2.0 / 3.0, 1e-6);
    CHECK_NEAR(r.steadyStateError, 1.0 / 3.0, 1e-6);
    CHECK(r.overshootFraction < 1e-9);
    CHECK(r.describe().find("pid-servo") != std::string::npos);
    // PI removes steady-state error and settles.
    PidOptions pi = p;
    pi.ki = 5.0; pi.outputMax = 5.0;
    auto rpi = simulatePidServo(pi);
    CHECK(rpi.valid);
    CHECK(std::abs(rpi.steadyStateError) < 1e-4);
    CHECK(rpi.settlingTime > 0.0);
    CHECK(rpi.riseTime > 0.0);
    // Instant plant, P=0.5: y tracks the control exactly.
    PidOptions inst;
    inst.kp = 0.5; inst.plantTau = 0.0; inst.outputMax = 10.0;
    inst.dt = 0.1; inst.steps = 4;
    auto ri = simulatePidServo(inst);
    // y = u = kp*(1-y_prev): 0.5, 0.25, 0.375, ... -> 1/3.
    CHECK_NEAR(ri.outputs[1], 0.5, 1e-12);
    CHECK_NEAR(ri.outputs[2], 0.25, 1e-12);
    CHECK_NEAR(ri.outputs[3], 0.375, 1e-12);
    // Saturation + anti-windup beats naive integration on overshoot.
    PidOptions sat;
    sat.kp = 1.0; sat.ki = 8.0; sat.outputMin = 0.0; sat.outputMax = 1.0;
    sat.plantTau = 1.0; sat.dt = 0.005; sat.steps = 4000;
    auto raw = simulatePidServo(sat);
    PidOptions satAw = sat;  // antiWindup defaults true
    sat.antiWindup = false;
    auto wound = simulatePidServo(sat);
    CHECK(raw.saturationFraction > 0.0);
    CHECK(raw.overshootFraction <= wound.overshootFraction + 1e-12);
    (void)satAw;
    // Derivative on measurement avoids the setpoint kick.
    PidOptions kick;
    kick.kp = 1.0; kick.kd = 0.5; kick.outputMax = 100.0;
    kick.plantTau = 0.5; kick.dt = 0.01; kick.steps = 300;
    kick.setpointStepAt = 0.5;
    auto rMeas = simulatePidServo(kick);
    kick.derivativeOnMeasurement = false;
    auto rErr = simulatePidServo(kick);
    CHECK(rMeas.maxControl < rErr.maxControl);
    // Downward step works symmetrically.
    PidOptions down = pi;
    down.initial = 1.0; down.setpoint = 0.0; down.outputMin = -5.0;
    auto rdown = simulatePidServo(down);
    CHECK(rdown.valid && std::abs(rdown.steadyStateError) < 1e-4);
    CHECK(rdown.riseTime > 0.0);
    // Invalid.
    PidOptions bad; bad.dt = 0.0;
    CHECK(!simulatePidServo(bad).valid);
    PidOptions bad2; bad2.kp = -1.0;
    CHECK(!simulatePidServo(bad2).valid);
    PidOptions bad3; bad3.outputMin = 2.0; bad3.outputMax = 1.0;
    CHECK(!simulatePidServo(bad3).valid);
}

static void testLp() {
    // max 3x+2y, x+y<=4, x<=2 -> (2,2), obj 10, duals (2,1).
    LpProblem p;
    p.objective = {3.0, 2.0};
    p.constraints = {{{1, 1}, LpSense::LessEqual, 4.0, "sum"},
                     {{1, 0}, LpSense::LessEqual, 2.0, "xcap"}};
    auto r = solveLinearProgram(p);
    CHECK(r.valid && r.status == LpStatus::Optimal);
    CHECK_NEAR(r.x[0], 2.0, 1e-9);
    CHECK_NEAR(r.x[1], 2.0, 1e-9);
    CHECK_NEAR(r.objectiveValue, 10.0, 1e-9);
    CHECK_NEAR(r.duals[0], 2.0, 1e-9);
    CHECK_NEAR(r.duals[1], 1.0, 1e-9);
    CHECK_NEAR(r.slacks[0], 0.0, 1e-9);
    CHECK(r.describe().find("linear-program") != std::string::npos);
    // Shadow price check by finite difference on the sum constraint.
    LpProblem p2 = p;
    p2.constraints[0].rhs = 4.001;
    auto r2 = solveLinearProgram(p2);
    CHECK_NEAR((r2.objectiveValue - r.objectiveValue) / 0.001, 2.0, 1e-6);
    // >= constraint, non-binding at the optimum: dual 0, slack > 0.
    LpProblem ge;
    ge.objective = {2.0, 1.0};
    ge.constraints = {{{1, 1}, LpSense::LessEqual, 10.0, ""},
                      {{1, 0}, LpSense::GreaterEqual, 3.0, ""}};
    auto rge = solveLinearProgram(ge);
    CHECK(rge.status == LpStatus::Optimal);
    CHECK_NEAR(rge.objectiveValue, 20.0, 1e-9);
    CHECK_NEAR(rge.slacks[1], 7.0, 1e-9);
    CHECK_NEAR(rge.duals[1], 0.0, 1e-9);
    // Equality constraint.
    LpProblem eq;
    eq.objective = {1.0, 2.0};
    eq.constraints = {{{1, 1}, LpSense::Equal, 5.0, ""},
                      {{1, 0}, LpSense::LessEqual, 3.0, ""}};
    auto req = solveLinearProgram(eq);
    CHECK(req.status == LpStatus::Optimal);
    CHECK_NEAR(req.x[1], 5.0, 1e-9);
    CHECK_NEAR(req.objectiveValue, 10.0, 1e-9);
    CHECK_NEAR(req.slacks[0], 0.0, 1e-9);
    // Negative rhs (row flip): x>=2, x<=5, max x -> 5.
    LpProblem neg;
    neg.objective = {1.0};
    neg.constraints = {{{-1}, LpSense::LessEqual, -2.0, ""},
                       {{1}, LpSense::LessEqual, 5.0, ""}};
    auto rneg = solveLinearProgram(neg);
    CHECK(rneg.status == LpStatus::Optimal);
    CHECK_NEAR(rneg.x[0], 5.0, 1e-9);
    CHECK_NEAR(rneg.duals[1], 1.0, 1e-9);
    // Redundant equality rows are dropped, not fatal.
    LpProblem red;
    red.objective = {1.0, 0.0};
    red.constraints = {{{1, 1}, LpSense::Equal, 5.0, ""},
                       {{2, 2}, LpSense::Equal, 10.0, ""}};
    auto rred = solveLinearProgram(red);
    CHECK(rred.status == LpStatus::Optimal);
    CHECK_NEAR(rred.objectiveValue, 5.0, 1e-9);
    // Infeasible and unbounded verdicts.
    LpProblem inf;
    inf.objective = {1.0};
    inf.constraints = {{{1}, LpSense::LessEqual, 1.0, ""},
                       {{1}, LpSense::GreaterEqual, 2.0, ""}};
    CHECK(solveLinearProgram(inf).status == LpStatus::Infeasible);
    LpProblem unb;
    unb.objective = {1.0, 1.0};
    unb.constraints = {{{1, -1}, LpSense::LessEqual, 1.0, ""}};
    CHECK(solveLinearProgram(unb).status == LpStatus::Unbounded);
    LpProblem noCon;
    noCon.objective = {-1.0};
    auto rnc = solveLinearProgram(noCon);
    CHECK(rnc.status == LpStatus::Optimal && rnc.objectiveValue == 0.0);
    // Invalid shape.
    LpProblem bad;
    bad.objective = {1.0, 2.0};
    bad.constraints = {{{1}, LpSense::LessEqual, 1.0, ""}};
    CHECK(!solveLinearProgram(bad).valid);
}

static void testPerf() {
    const auto t0 = std::chrono::steady_clock::now();
    // 500 cues x 20 intensity params.
    Sequence big; big.tracking = false;
    for (int i = 0; i < 500; ++i) {
        ValueMap v;
        for (int p = 0; p < 20; ++p)
            v[100 + p] = dim(0.5 + 0.4 * std::sin(i * 0.11 + p));
        big.cues.push_back(cue(i + 1.0, v));
    }
    CHECK(fitIsotonicIntensity(big).valid);
    GmmOptions sel; sel.selectByBic = true; sel.maxComponents = 4;
    CHECK(fitIntensityMixture(big, sel).valid);
    // Lomb-Scargle: 500 samples, 4096 grid.
    std::vector<TimedSample> s;
    for (int i = 0; i < 500; ++i) {
        const double t = i * 0.31 + 0.07 * std::sin(i * 2.1);
        s.push_back({t, 0.5 + 0.3 * std::sin(2.0 * kPi * t / 7.0)});
    }
    LombScargleOptions lo; lo.gridSize = 2048;
    CHECK(analyzeLombScargle(s, lo).valid);
    // Layered flow network: 12 layers x 10 nodes, complete bipartite.
    FlowProblem fp;
    const int layers = 12, width = 10;
    fp.nodeCount = 2 + layers * width;
    fp.source = 0;
    fp.sink = fp.nodeCount - 1;
    fp.desiredFlow = 100;
    auto nodeId = [&](int layer, int j) { return 1 + layer * width + j; };
    for (int j = 0; j < width; ++j)
        fp.edges.push_back({fp.source, nodeId(0, j), 20, 1.0, ""});
    for (int l = 0; l + 1 < layers; ++l)
        for (int a = 0; a < width; ++a)
            for (int b = 0; b < width; ++b)
                fp.edges.push_back({nodeId(l, a), nodeId(l + 1, b), 10,
                                    1.0 + ((a * 7 + b * 13 + l) % 5), ""});
    for (int j = 0; j < width; ++j)
        fp.edges.push_back({nodeId(layers - 1, j), fp.sink, 20, 1.0, ""});
    auto fr = solveMinCostFlow(fp);
    CHECK(fr.valid && fr.feasible);
    // Set cover with a tight packing bound.
    std::vector<CoverSet> sets;
    for (int blk = 0; blk < 10; ++blk)
        sets.push_back({"blk" + std::to_string(blk), 3.0,
                        {blk * 3, blk * 3 + 1, blk * 3 + 2}});
    std::vector<int> all(30);
    std::iota(all.begin(), all.end(), 0);
    sets.push_back({"all", 100.0, all});
    auto sc = solveExactSetCover(30, sets);
    CHECK(sc.optimalProven);
    CHECK_NEAR(sc.totalCost, 30.0, 1e-12);
    // Beta + PID + LP.
    BetaOptions bo; bo.futureTrials = 100; bo.futureAtLeast = 90;
    CHECK(analyzeBetaReliability(950, 1000, bo).valid);
    PidOptions pid; pid.kp = 2; pid.ki = 5; pid.steps = 20000;
    pid.outputMax = 5;
    CHECK(simulatePidServo(pid).valid);
    LpProblem lp;
    lp.objective.assign(40, 1.0);
    for (int i = 0; i < 40; ++i) {
        LpConstraint c;
        c.coefficients.assign(40, 0.0);
        c.coefficients[static_cast<std::size_t>(i)] = 1.0;
        c.coefficients[static_cast<std::size_t>((i + 1) % 40)] = 1.0;
        c.sense = LpSense::LessEqual;
        c.rhs = 1.0;
        lp.constraints.push_back(c);
    }
    auto lpr = solveLinearProgram(lp);
    CHECK(lpr.status == LpStatus::Optimal);
    CHECK_NEAR(lpr.objectiveValue, 20.0, 1e-6);
    const double secs = std::chrono::duration<double>(
                            std::chrono::steady_clock::now() - t0)
                            .count();
    std::cout << "perf: " << secs << " s (budget 2 s)\n";
    CHECK(secs < 2.0);
}

int main() {
    testIsotonic();
    testGmm();
    testLombScargle();
    testFlow();
    testSetCover();
    testBeta();
    testPid();
    testLp();
    testPerf();
    std::cout << "play16: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}

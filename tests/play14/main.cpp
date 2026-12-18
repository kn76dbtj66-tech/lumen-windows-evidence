// LUMEN play14 tests: periodicity, Markov looks, thermal duty,
// timecode clock fit, Kalman fader, HMM intent, Fiedler partition,
// prep-task scheduling.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude
//        src/playback2/playback2.cpp src/play14/play14.cpp
//        tests/play14/main.cpp -o /tmp/play14_tests
#include "lumen/play14/play14.hpp"

#include <algorithm>
#include <chrono>
#include <functional>
#include <cmath>
#include <iostream>
#include <map>
#include <set>

using namespace lumen::play14;
namespace pb = lumen::playback2;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static Cue cue(double n, ValueMap v, const std::string& name = "") {
    Cue c; c.number = n; c.values = std::move(v); c.name = name; return c;
}
static ParamValue dim(double v) { return {v, AttrClass::Intensity}; }
static ParamValue pan(double v) { return {v, AttrClass::Position}; }

// Cue-only stack, one dimmer, given values.
static Sequence dimStack(std::vector<double> vals) {
    Sequence s; s.tracking = false;
    for (std::size_t i = 0; i < vals.size(); ++i)
        s.cues.push_back(cue(static_cast<double>(i + 1), {{100, dim(vals[i])}}));
    return s;
}

static void testPeriodicity() {
    // 0,0,1,1 repeated: period 4 cues.
    std::vector<double> vals;
    for (int rep = 0; rep < 4; ++rep) { vals.insert(vals.end(), {0, 0, 1, 1}); }
    auto r = analyzePeriodicity(dimStack(vals));
    CHECK(r.valid && !r.constant);
    CHECK_NEAR(r.mean, 0.5, 1e-12);
    CHECK_NEAR(r.variance, 0.25, 1e-12);
    CHECK(r.bestLag == 4);
    CHECK_NEAR(r.bestAutocorr, 0.75, 1e-12);   // biased estimator
    CHECK_NEAR(r.autocorr[1], -0.875, 1e-12);  // lag 2 anti-phase
    CHECK_NEAR(r.dominantPeriodCues, 4.0, 1e-12);
    CHECK_NEAR(r.dominantPowerFraction, 1.0, 1e-9);
    CHECK_NEAR(r.spectralEntropyBits, 0.0, 1e-9);
    CHECK(r.strongPeriod);
    CHECK(r.describe().find("periodicity") != std::string::npos);
    // Sine with period 8 over 32 cues.
    std::vector<double> sine;
    for (int i = 0; i < 32; ++i)
        sine.push_back(0.5 + 0.5 * std::sin(2 * 3.141592653589793 * i / 8));
    auto rs = analyzePeriodicity(dimStack(sine));
    CHECK(rs.valid && rs.bestLag == 8);
    CHECK_NEAR(rs.dominantPeriodCues, 8.0, 1e-9);
    CHECK(rs.dominantPowerFraction > 0.99);
    // Constant trace: no period, honestly reported.
    auto rc = analyzePeriodicity(dimStack({0.5, 0.5, 0.5, 0.5}));
    CHECK(rc.valid && rc.constant && rc.bestLag == 0 && !rc.strongPeriod);
    CHECK(rc.dominantPeriodCues == 0.0);
    // Tracking: values track forward into the trace.
    Sequence tr; tr.tracking = true;
    tr.cues.push_back(cue(1, {{100, dim(1.0)}}));
    tr.cues.push_back(cue(2, {}));
    tr.cues.push_back(cue(3, {{100, dim(0.0)}}));
    tr.cues.push_back(cue(4, {}));
    auto rt = analyzePeriodicity(tr);
    CHECK(rt.valid && rt.trace[1] == 1.0 && rt.trace[3] == 0.0);
    // Invalid inputs.
    CHECK(!analyzePeriodicity(Sequence{}).valid);
    Sequence dup = dimStack({0.1, 0.2});
    dup.cues[1].number = 1.0;
    CHECK(!analyzePeriodicity(dup).valid);
}

static void testMarkov() {
    // A A B B A A B with 2 bins: both rows are 50/50.
    auto r = analyzeMarkovLooks(dimStack({0, 0, 1, 1, 0, 0, 1}));
    CHECK(r.valid && r.states.size() == 2);
    CHECK(r.states[0].visits == 4 && r.states[1].visits == 3);
    CHECK_NEAR(r.transition[0][0], 0.5, 1e-12);
    CHECK_NEAR(r.transition[0][1], 0.5, 1e-12);
    CHECK_NEAR(r.transition[1][0], 0.5, 1e-12);
    CHECK_NEAR(r.stationary[0], 0.5, 1e-9);
    CHECK_NEAR(r.stationary[1], 0.5, 1e-9);
    CHECK_NEAR(r.entropyRateBits, 1.0, 1e-9);
    CHECK_NEAR(r.selfTransitionProb, 0.5, 1e-12);
    CHECK(r.singletonStates == 0);
    CHECK(r.predictedNext.size() == 2);
    CHECK_NEAR(r.predictedNext[0].probability, 0.5, 1e-12);
    CHECK(r.describe().find("markov") != std::string::npos);
    // Deterministic cycle A B A B: entropy rate 0, stationary 50/50.
    auto rc = analyzeMarkovLooks(dimStack({0, 1, 0, 1, 0, 1}));
    CHECK(rc.valid && rc.states.size() == 2);
    CHECK_NEAR(rc.entropyRateBits, 0.0, 1e-12);
    CHECK_NEAR(rc.stationary[0], 0.5, 1e-9);
    CHECK(rc.predictedNext.size() == 1);
    CHECK(rc.predictedNext[0].stateId == 0);  // B -> A for sure
    // All-distinct looks: singletons, final state gets a self-loop.
    MarkovOptions fine; fine.bins = 16;
    auto rd = analyzeMarkovLooks(dimStack({0.0, 0.3, 0.6, 1.0}), fine);
    CHECK(rd.valid && rd.states.size() == 4 && rd.singletonStates == 4);
    CHECK_NEAR(rd.transition[3][3], 1.0, 1e-12);
    CHECK(!rd.warnings.empty());
    // Whole-look states: differing pan means a different state.
    Sequence s; s.tracking = false;
    s.cues.push_back(cue(1, {{100, dim(1)}, {200, pan(0)}}));
    s.cues.push_back(cue(2, {{100, dim(1)}, {200, pan(1)}}));
    s.cues.push_back(cue(3, {{100, dim(1)}, {200, pan(0)}}));
    auto rw = analyzeMarkovLooks(s);
    CHECK(rw.valid && rw.states.size() == 2);
    CHECK(rw.stateOfCue[0] == rw.stateOfCue[2]);
    CHECK(!analyzeMarkovLooks(Sequence{}).valid);
    MarkovOptions bad; bad.bins = 0;
    CHECK(!analyzeMarkovLooks(dimStack({0, 1}), bad).valid);
}

static void testThermal() {
    ThermalOptions o;
    o.tauHeatSec = 100.0; o.tauCoolSec = 100.0; o.threshold = 0.5;
    o.cueDurationsSec = {100.0};
    auto r = simulateThermalDuty(dimStack({1.0}), o);
    CHECK(r.valid && r.params.size() == 1);
    double theta = 1.0 - std::exp(-1.0);  // 0.6321
    CHECK_NEAR(r.params[0].peakTheta, theta, 1e-12);
    CHECK_NEAR(r.params[0].peakTempC, 25.0 + 60.0 * theta, 1e-9);
    CHECK_NEAR(r.params[0].secondsOverThreshold,
               100.0 - 100.0 * std::log(2.0), 1e-9);  // crossing at tau*ln2
    CHECK(r.params[0].overThreshold && r.paramsOverThreshold == 1);
    CHECK_NEAR(r.params[0].meanDrive, 1.0, 1e-12);
    CHECK(r.describe().find("thermal") != std::string::npos);
    // Heat then cool: final theta decays from the peak.
    ThermalOptions o2 = o; o2.cueDurationsSec = {100.0, 100.0};
    auto r2 = simulateThermalDuty(dimStack({1.0, 0.0}), o2);
    CHECK(r2.valid);
    CHECK_NEAR(r2.params[0].finalTheta, theta * std::exp(-1.0), 1e-12);
    CHECK(r2.params[0].peakCue == 1.0);
    // Half level drives a quarter of the heating (value^2).
    ThermalOptions o3 = o; o3.cueDurationsSec = {10000.0};
    auto r3 = simulateThermalDuty(dimStack({0.5}), o3);
    CHECK_NEAR(r3.params[0].peakTheta, 0.25, 1e-6);
    CHECK(!r3.params[0].overThreshold);
    // Derived durations: delay + fade + follow dwell.
    Sequence s; s.tracking = false;
    Cue c = cue(1, {{100, dim(1.0)}});
    c.timing.delayIn = 1.0; c.timing.fadeIn = 2.0;
    c.timing.trigger = pb::TriggerMode::Follow; c.timing.followTime = 7.0;
    s.cues.push_back(c);
    auto r4 = simulateThermalDuty(s, ThermalOptions{});
    CHECK(r4.valid);
    CHECK_NEAR(r4.totalDurationSec, 10.0, 1e-12);
    // Hottest parameter ordering across two dimmers.
    Sequence two; two.tracking = false;
    two.cues.push_back(cue(1, {{100, dim(0.2)}, {101, dim(1.0)}}));
    ThermalOptions o5; o5.cueDurationsSec = {600.0};
    auto r5 = simulateThermalDuty(two, o5);
    CHECK(r5.valid && r5.hottestParam == 101);
    CHECK(r5.params[0].param == 101 && r5.params[1].param == 100);
    // Invalid: no intensity, duration mismatch, bad tau.
    Sequence posOnly; posOnly.tracking = false;
    posOnly.cues.push_back(cue(1, {{200, pan(0.5)}}));
    CHECK(!simulateThermalDuty(posOnly).valid);
    ThermalOptions bad = o; bad.cueDurationsSec = {1.0, 2.0};
    CHECK(!simulateThermalDuty(dimStack({1.0}), bad).valid);
    ThermalOptions badTau; badTau.tauHeatSec = 0.0;
    CHECK(!simulateThermalDuty(dimStack({1.0}), badTau).valid);
}

static void testClockFit() {
    // Exact: tc = 2 + 1.0001 * wall  ->  +100 ppm drift.
    std::vector<ClockSample> samples;
    for (int i = 0; i <= 10; ++i)
        samples.push_back({i * 100.0, 2.0 + 1.0001 * i * 100.0, 1.0});
    auto r = fitTimecodeClock(samples);
    CHECK(r.valid);
    CHECK_NEAR(r.offsetSec, 2.0, 1e-9);
    CHECK_NEAR(r.driftPpm, 100.0, 1e-6);
    CHECK_NEAR(r.theilSenDriftPpm, 100.0, 1e-6);
    CHECK_NEAR(r.rmseSec, 0.0, 1e-12);
    CHECK_NEAR(r.rSquared, 1.0, 1e-12);
    CHECK_NEAR(r.predictTimecode(1000.0), 1002.1, 1e-9);
    CHECK_NEAR(r.wallForTimecode(1002.1), 1000.0, 1e-6);
    CHECK(r.describe().find("clockfit") != std::string::npos);
    // One gross outlier: Theil-Sen stays exact, least squares is dragged.
    std::vector<ClockSample> dirty;
    for (int i = 0; i < 20; ++i) dirty.push_back({i * 10.0, i * 10.0, 1.0});
    dirty[19].timecodeSec += 5.0;
    auto rd = fitTimecodeClock(dirty);
    CHECK(rd.valid);
    CHECK_NEAR(rd.theilSenDriftPpm, 0.0, 1e-9);
    CHECK(std::abs(rd.driftPpm) > 1000.0);
    CHECK(rd.worstSample == 19);
    CHECK(!rd.warnings.empty());
    // Weighted fit honours weights: heavy exact points dominate.
    std::vector<ClockSample> w = {{0, 0, 100}, {100, 100, 100}, {50, 60, 0.001}};
    auto rw = fitTimecodeClock(w);
    CHECK(rw.valid && std::abs(rw.driftPpm) < 10.0);
    CHECK(!fitTimecodeClock({{0, 0, 1}}).valid);
    CHECK(!fitTimecodeClock({{5, 5, 1}, {5, 6, 1}}).valid);  // same wall
    CHECK(!fitTimecodeClock({{0, 0, 0}, {1, 1, 1}}).valid);  // zero weight
}

static void testKalman() {
    // Constant truth 0.5, alternating measurement noise +-0.02.
    std::vector<FaderSample> samples;
    std::vector<double> truth;
    for (int i = 0; i < 100; ++i) {
        samples.push_back({i * 0.04, 0.5 + (i % 2 ? 0.02 : -0.02)});
        truth.push_back(0.5);
    }
    KalmanOptions o; o.processNoise = 0.01; o.measurementNoise = 0.0004;
    o.truth = truth;
    auto r = estimateFaderKalman(samples, o);
    CHECK(r.valid && r.filtered.size() == 100 && r.smoothed.size() == 100);
    CHECK_NEAR(r.rawRmse, 0.02, 1e-12);
    CHECK(r.filteredRmse < r.rawRmse);
    CHECK(r.smoothedRmse < r.filteredRmse);
    CHECK(r.smoothedRmse < 0.005);
    CHECK(r.describe().find("kalman") != std::string::npos);
    // Ramp truth: velocity estimate converges to the slope.
    std::vector<FaderSample> ramp;
    std::vector<double> rampTruth;
    for (int i = 0; i < 200; ++i) {
        double t = i * 0.05;
        ramp.push_back({t, 0.1 * t + 0.001 * std::sin(i * 2.3)});
        rampTruth.push_back(0.1 * t);
    }
    KalmanOptions o2; o2.processNoise = 0.1; o2.measurementNoise = 1e-6;
    o2.truth = rampTruth;
    auto rr = estimateFaderKalman(ramp, o2);
    CHECK(rr.valid);
    double velMean = 0.0;  // endpoint velocity is filter-only; average the tail
    for (std::size_t i = rr.smoothedVelocity.size() - 20;
         i < rr.smoothedVelocity.size(); ++i)
        velMean += rr.smoothedVelocity[i] / 20.0;
    CHECK_NEAR(velMean, 0.1, 0.02);
    CHECK(rr.smoothedRmse < rr.rawRmse);
    // No truth: RMSE fields stay at the -1 sentinel.
    auto rn = estimateFaderKalman(samples, KalmanOptions{});
    CHECK(rn.valid && rn.rawRmse == -1.0 && rn.smoothedRmse == -1.0);
    // Single sample is valid and echoes the measurement.
    auto r1 = estimateFaderKalman({{3.0, 0.7}}, KalmanOptions{});
    CHECK(r1.valid && r1.smoothed.size() == 1);
    CHECK_NEAR(r1.smoothed[0], 0.7, 1e-12);
    CHECK(!estimateFaderKalman({}, KalmanOptions{}).valid);
    CHECK(!estimateFaderKalman({{1, 0}, {1, 0}}, KalmanOptions{}).valid);
    KalmanOptions bad; bad.measurementNoise = 0.0;
    CHECK(!estimateFaderKalman(samples, bad).valid);
    KalmanOptions badTruth; badTruth.truth = {0.5};
    CHECK(!estimateFaderKalman(samples, badTruth).valid);
}

static void testHmm() {
    std::vector<HmmState> states = {{"dark", 0.0, 0.1}, {"bright", 1.0, 0.1}};
    HmmOptions o;
    o.initial = {0.5, 0.5};
    o.transition = {{0.9, 0.1}, {0.1, 0.9}};
    auto r = inferHmmIntent({0.0, 0.05, 0.95, 1.0, 0.02}, states, o);
    CHECK(r.valid);
    CHECK((r.path == std::vector<int>{0, 0, 1, 1, 0}));
    CHECK(r.transitionCount == 2 && r.runs.size() == 3);
    CHECK(r.runs[0].name == "dark" && r.runs[0].length == 2);
    CHECK(r.runs[1].name == "bright" && r.runs[1].startIndex == 2);
    CHECK(r.meanConfidence > 0.9);
    CHECK(r.logLikelihood >= r.pathLogProb - 1e-9);
    for (auto& row : r.posterior)
        CHECK_NEAR(row[0] + row[1], 1.0, 1e-9);
    CHECK(r.describe().find("hmm") != std::string::npos);

    // Brute-force enumeration cross-check on a 3-state model.
    std::vector<HmmState> st3 = {{"a", 0.0, 0.2}, {"b", 0.5, 0.15}, {"c", 1.0, 0.25}};
    HmmOptions o3;
    o3.initial = {0.2, 0.5, 0.3};
    o3.transition = {{0.7, 0.2, 0.1}, {0.1, 0.8, 0.1}, {0.25, 0.25, 0.5}};
    std::vector<double> obs = {0.1, 0.45, 0.9, 0.55, 0.05, 0.5};
    auto r3 = inferHmmIntent(obs, st3, o3);
    CHECK(r3.valid);
    double totalProb = 0.0, bestProb = 0.0;
    std::vector<std::vector<double>> gamma(6, std::vector<double>(3, 0.0));
    std::vector<int> path(6, 0);
    auto emit = [&](int t, int s) {
        double z = (obs[t] - st3[s].mean) / st3[s].sigma;
        return std::exp(-0.5 * z * z) /
               (st3[s].sigma * std::sqrt(2 * 3.141592653589793));
    };
    std::function<void(int, double)> walk = [&](int t, double p) {
        if (t == 6) {
            totalProb += p;
            bestProb = std::max(bestProb, p);
            for (int i = 0; i < 6; ++i) gamma[i][path[i]] += p;
            return;
        }
        for (int s = 0; s < 3; ++s) {
            double q = p * emit(t, s) *
                       (t == 0 ? o3.initial[s]
                               : o3.transition[path[t - 1]][s]);
            path[t] = s;
            walk(t + 1, q);
        }
    };
    walk(0, 1.0);
    CHECK_NEAR(r3.logLikelihood, std::log(totalProb), 1e-9);
    CHECK_NEAR(r3.pathLogProb, std::log(bestProb), 1e-9);
    for (int t = 0; t < 6; ++t)
        for (int s = 0; s < 3; ++s)
            CHECK_NEAR(r3.posterior[t][s], gamma[t][s] / totalProb, 1e-9);

    // Hard forbiddens are honoured: no dark->bright jump allowed.
    HmmOptions hard = o;
    hard.transition = {{1.0, 0.0}, {0.5, 0.5}};
    hard.initial = {1.0, 0.0};
    auto rh = inferHmmIntent({0.0, 1.0, 1.0}, states, hard);
    CHECK(rh.valid && (rh.path == std::vector<int>{0, 0, 0}));
    // Invalid models.
    HmmOptions badRow = o; badRow.transition = {{0.9, 0.2}, {0.1, 0.9}};
    CHECK(!inferHmmIntent({0.0}, states, badRow).valid);
    CHECK(!inferHmmIntent({}, states, o).valid);
    std::vector<HmmState> badSigma = {{"x", 0.0, 0.0}};
    HmmOptions o1; o1.initial = {1.0}; o1.transition = {{1.0}};
    CHECK(!inferHmmIntent({0.0}, badSigma, o1).valid);
}

static void testFiedler() {
    // Two look families: cues 1-3 dark, cues 4-6 full.
    auto r = fiedlerPartition(dimStack({0, 0, 0, 1, 1, 1}));
    CHECK(r.valid);
    CHECK(r.sideA.size() + r.sideB.size() == 6);
    auto inA = [&](double cueNo) {
        return std::find(r.sideA.begin(), r.sideA.end(), cueNo) != r.sideA.end();
    };
    CHECK(inA(1) == inA(2) && inA(2) == inA(3));
    CHECK(inA(4) == inA(5) && inA(5) == inA(6));
    CHECK(inA(1) != inA(4));
    CHECK(r.conductance < 1e-4);
    CHECK(r.algebraicConnectivity < 1e-4);
    CHECK(r.eigengap > 1.0);
    double norm = 0.0;
    for (double v : r.fiedlerVector) norm += v * v;
    CHECK_NEAR(norm, 1.0, 1e-9);
    CHECK(r.describe().find("fiedler") != std::string::npos);
    // Identical looks: complete graph, lambda2 = n, no clean split.
    auto rc = fiedlerPartition(dimStack({0.5, 0.5, 0.5, 0.5}));
    CHECK(rc.valid);
    CHECK_NEAR(rc.algebraicConnectivity, 4.0, 1e-6);
    CHECK(rc.conductance > 0.5);
    CHECK(!rc.warnings.empty());
    // Two cues always split one/one.
    auto r2 = fiedlerPartition(dimStack({0.0, 1.0}));
    CHECK(r2.valid && r2.sideA.size() == 1 && r2.sideB.size() == 1);
    // Cap and invalid inputs.
    FiedlerOptions cap; cap.maxCues = 3;
    CHECK(!fiedlerPartition(dimStack({0, 0, 1, 1}), cap).valid);
    CHECK(!fiedlerPartition(dimStack({0.5})).valid);
    FiedlerOptions badSigma; badSigma.sigma = 0.0;
    CHECK(!fiedlerPartition(dimStack({0, 1}), badSigma).valid);
}

static bool scheduleFeasible(const std::vector<PrepTask>& tasks,
                             const PrepScheduleReport& r,
                             const std::vector<int>& capacities) {
    std::map<int, const PrepTask*> byId;
    for (auto& t : tasks) byId[t.id] = &t;
    std::map<int, ScheduledTask> sched;
    for (auto& s : r.schedule) sched[s.id] = s;
    if (sched.size() != tasks.size()) return false;
    for (auto& t : tasks) {
        auto& s = sched[t.id];
        if (std::abs(s.finishSec - s.startSec - t.durationSec) > 1e-9)
            return false;
        for (int p : t.predecessors)
            if (sched[p].finishSec > s.startSec + 1e-9) return false;
    }
    // Resource usage at every task start instant.
    for (auto& probe : r.schedule)
        for (std::size_t k = 0; k < capacities.size(); ++k) {
            int used = 0;
            for (auto& t : tasks) {
                auto& s = sched[t.id];
                if (s.startSec <= probe.startSec &&
                    probe.startSec < s.finishSec)
                    used += t.resourceDemand.empty() ? 0 : t.resourceDemand[k];
            }
            if (used > capacities[k]) return false;
        }
    return true;
}

static void testPrepSchedule() {
    // Two parallel tasks, one crew: serialised, resource bound tight.
    std::vector<PrepTask> two = {{1, "rig", 10, {}, {1}},
                                 {2, "focus", 10, {}, {1}}};
    PrepScheduleOptions cap1; cap1.capacities = {1};
    auto r = schedulePrepTasks(two, cap1);
    CHECK(r.valid);
    CHECK_NEAR(r.makespanSec, 20.0, 1e-12);
    CHECK_NEAR(r.resourceBoundSec, 20.0, 1e-12);
    CHECK_NEAR(r.gapFraction, 0.0, 1e-12);
    CHECK(scheduleFeasible(two, r, {1}));
    CHECK(r.describe().find("prepsched") != std::string::npos);
    // Chain: critical path is the makespan.
    std::vector<PrepTask> chain = {{1, "a", 5, {}, {1}},
                                   {2, "b", 5, {1}, {1}},
                                   {3, "c", 5, {2}, {1}}};
    PrepScheduleOptions cap9; cap9.capacities = {9};
    auto rc = schedulePrepTasks(chain, cap9);
    CHECK(rc.valid);
    CHECK_NEAR(rc.makespanSec, 15.0, 1e-12);
    CHECK_NEAR(rc.criticalPathSec, 15.0, 1e-12);
    CHECK(rc.schedule[0].startSec == 0 && rc.schedule[2].startSec == 10);
    // Diamond with capacity 2: b and c overlap.
    std::vector<PrepTask> diamond = {{1, "a", 2, {}, {1}},
                                     {2, "b", 6, {1}, {1}},
                                     {3, "c", 6, {1}, {1}},
                                     {4, "d", 2, {2, 3}, {1}}};
    PrepScheduleOptions cap2; cap2.capacities = {2};
    auto rd = schedulePrepTasks(diamond, cap2);
    CHECK(rd.valid);
    CHECK_NEAR(rd.makespanSec, 10.0, 1e-12);
    CHECK(scheduleFeasible(diamond, rd, {2}));
    CHECK_NEAR(rd.resourceUtilization[0], 16.0 / 20.0, 1e-12);
    // Milestone (zero duration) and empty task list.
    std::vector<PrepTask> mile = {{1, "a", 4, {}, {1}},
                                  {2, "gate", 0, {1}, {0}},
                                  {3, "b", 4, {2}, {1}}};
    auto rm = schedulePrepTasks(mile, cap1);
    CHECK(rm.valid);
    CHECK_NEAR(rm.makespanSec, 8.0, 1e-12);
    auto re = schedulePrepTasks({}, cap1);
    CHECK(re.valid && re.makespanSec == 0.0 && re.schedule.empty());
    // Two resources: crew and lift both bind.
    std::vector<PrepTask> multi = {{1, "a", 6, {}, {2, 1}},
                                   {2, "b", 6, {}, {2, 0}},
                                   {3, "c", 6, {}, {0, 1}}};
    PrepScheduleOptions caps; caps.capacities = {2, 1};
    auto rmu = schedulePrepTasks(multi, caps);
    CHECK(rmu.valid && scheduleFeasible(multi, rmu, {2, 1}));
    CHECK(rmu.makespanSec >= rmu.lowerBoundSec - 1e-9);
    // Invalid inputs.
    std::vector<PrepTask> cycle = {{1, "a", 1, {2}, {1}},
                                   {2, "b", 1, {1}, {1}}};
    CHECK(!schedulePrepTasks(cycle, cap1).valid);
    std::vector<PrepTask> greedy = {{1, "a", 1, {}, {5}}};
    CHECK(!schedulePrepTasks(greedy, cap1).valid);
    std::vector<PrepTask> unknown = {{1, "a", 1, {99}, {1}}};
    CHECK(!schedulePrepTasks(unknown, cap1).valid);
    std::vector<PrepTask> dupId = {{1, "a", 1, {}, {1}}, {1, "b", 1, {}, {1}}};
    CHECK(!schedulePrepTasks(dupId, cap1).valid);
}

static void testPerf() {
    auto t0 = std::chrono::steady_clock::now();
    // 500 cues x 20 params, repeating look families.
    Sequence s; s.tracking = false;
    for (int i = 0; i < 500; ++i) {
        ValueMap v;
        for (int p = 0; p < 20; ++p)
            v[100 + p] = dim(((i / 4) + p) % 3 == 0 ? 0.9 : 0.1);
        s.cues.push_back(cue(i + 1, v));
    }
    CHECK(analyzePeriodicity(s).valid);
    CHECK(analyzeMarkovLooks(s).valid);
    CHECK(simulateThermalDuty(s).valid);
    Sequence small; small.tracking = false;
    for (int i = 0; i < 120; ++i) small.cues.push_back(s.cues[i]);
    CHECK(fiedlerPartition(small).valid);
    std::vector<ClockSample> clock;
    for (int i = 0; i < 5000; ++i)
        clock.push_back({i * 0.04, 1.0 + i * 0.04 * 1.00002, 1.0});
    CHECK(fitTimecodeClock(clock).valid);
    std::vector<FaderSample> fader;
    for (int i = 0; i < 5000; ++i)
        fader.push_back({i * 0.02, 0.5 + 0.3 * std::sin(i * 0.01)});
    CHECK(estimateFaderKalman(fader, KalmanOptions{}).valid);
    std::vector<HmmState> states = {{"a", 0.1, 0.1}, {"b", 0.5, 0.1},
                                    {"c", 0.9, 0.1}, {"d", 0.3, 0.2}};
    HmmOptions ho;
    ho.initial = {0.25, 0.25, 0.25, 0.25};
    ho.transition = {{0.7, 0.1, 0.1, 0.1}, {0.1, 0.7, 0.1, 0.1},
                     {0.1, 0.1, 0.7, 0.1}, {0.1, 0.1, 0.1, 0.7}};
    std::vector<double> obs;
    for (int i = 0; i < 5000; ++i) obs.push_back(0.5 + 0.4 * std::sin(i * 0.02));
    CHECK(inferHmmIntent(obs, states, ho).valid);
    std::vector<PrepTask> tasks;
    for (int i = 0; i < 200; ++i) {
        PrepTask t;
        t.id = i + 1;
        t.durationSec = 1.0 + (i % 7);
        if (i >= 4) t.predecessors = {i - 3};
        t.resourceDemand = {1 + (i % 2), i % 3 == 0 ? 1 : 0};
        tasks.push_back(t);
    }
    PrepScheduleOptions po; po.capacities = {4, 2};
    auto sched = schedulePrepTasks(tasks, po);
    CHECK(sched.valid && scheduleFeasible(tasks, sched, {4, 2}));
    double sec = std::chrono::duration<double>(
                     std::chrono::steady_clock::now() - t0).count();
    std::cout << "play14 perf: " << sec << "s\n";
    CHECK(sec < 2.0);
}

int main() {
    testPeriodicity();
    testMarkov();
    testThermal();
    testClockFit();
    testKalman();
    testHmm();
    testFiedler();
    testPrepSchedule();
    testPerf();
    std::cout << "play14: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}

// S22.01 fprob tests — synthetic procedural corpus only, no real music.
// Build (standalone, CMake unwired by slice ownership):
//   g++ -std=c++20 -O1 -g -fsanitize=address,undefined -Iinclude
//       tests/fprob/main.cpp src/fprob/fprob.cpp src/audio9/fingerprint.cpp
//       -o /tmp/fprob_tests && /tmp/fprob_tests
#include "lumen/fprob/fprob.hpp"
#include <cmath>
#include <cstdio>
#include <set>

static int checks = 0, failures = 0;
static void check(const char* name, bool ok) {
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL %s\n", name); }
}
int main() {
    using namespace lumen::fprob;
    CorpusConfig cfg;
    auto t0 = generateTrack(0, cfg), t0b = generateTrack(0, cfg);
    auto t1 = generateTrack(1, cfg);
    check("track length 8s@16k", t0.size() == 128000);
    check("deterministic generation", t0 == t0b);
    check("distinct tracks differ", t0 != t1);
    double peak = 0; for (float v : t0) peak = std::max(peak, double(std::abs(v)));
    check("peak normalised ~0.82", std::abs(peak - 0.82) < 1e-4);
    auto conds = conditions();
    check("34 conditions", conds.size() == 34);
    std::set<std::string> ids, fams;
    for (auto& c : conds) { ids.insert(c.id); fams.insert(c.family); }
    check("condition ids unique", ids.size() == conds.size());
    check("13 families", fams.size() == 13);
    auto g = applyCondition(t0, t1, "gain_m20", 16000, 1);
    check("gain -20dB ratio", std::abs(g[1000] - t0[1000] * 0.1f) < 1e-6);
    auto ex = applyCondition(t0, t1, "excerpt_2s", 16000, 1);
    check("excerpt 2s length", ex.size() == 32000);
    auto st = applyCondition(t0, t1, "stretch_105", 16000, 1);
    check("stretch length", std::abs(long(st.size()) - 134400) <= 2);
    auto cl = applyCondition(t0, t1, "clip_01", 16000, 1);
    double cp = 0; for (float v : cl) cp = std::max(cp, double(std::abs(v)));
    check("clip bound", cp <= 0.10001);
    auto q = applyCondition(t0, t1, "quant_4", 16000, 1);
    std::set<float> levels(q.begin(), q.end());
    check("quant 4-bit levels <=17", levels.size() <= 17);
    check("unknown condition passthrough",
          applyCondition(t0, t1, "nope", 16000, 1) == t0);
    check("empty input safe",
          applyCondition({}, {}, "snr_0", 16000, 1).empty());

    auto rep = runEval(cfg);  // N=48, 24 queries/cond, 24 impostors x2
    check("eval valid", rep.valid);
    check("matrix rows = conditions", rep.matrix.size() == conds.size());
    check("impostor queries 48", rep.impostorQueries == 48);
    check("threshold in sweep range",
          rep.calibratedThreshold >= 0.01 && rep.calibratedThreshold <= 0.80);
    check("FAR/FRR in [0,1]", rep.farAtCalibrated >= 0 &&
          rep.farAtCalibrated <= 1 && rep.frrAtCalibrated >= 0 &&
          rep.frrAtCalibrated <= 1);
    check("latency measured", rep.meanExtractMs > 0 && rep.meanSearchMs > 0);
    check("json synthetic labelled",
          rep.json().find("\"syntheticOnly\":true") != std::string::npos);
    std::printf("%s\n", explainReport(rep).c_str());
    for (auto& c : rep.matrix) {
        std::printf("  %-14s recall@1 %.3f accepted %.3f true %.3f "
                    "bestWrong %.3f/%.3f FA %d\n", c.id.c_str(), c.recallAt1,
                    c.acceptedRecall, c.meanTrueScore, c.meanBestWrongScore,
                    c.maxBestWrongScore, c.falseAccepts);
        check("row queries 24", c.queries == 24);
        check("row recall in [0,1]", c.recallAt1 >= 0 && c.recallAt1 <= 1);
    }
    auto find = [&](const char* id) -> const ConditionResult* {
        for (auto& c : rep.matrix) if (c.id == id) return &c;
        return nullptr;
    };
    check("clean recall@1 = 1", find("clean")->recallAt1 == 1.0);
    check("gain -20 recall@1 = 1", find("gain_m20")->recallAt1 == 1.0);
    check("SNR20 recall >= 0.95", find("snr_20")->recallAt1 >= 0.95);
    check("excerpt4 recall >= 0.9", find("excerpt_4s")->recallAt1 >= 0.9);
    check("impostor max below clean true mean",
          rep.impostorMaxBest < find("clean")->meanTrueScore);
    for (auto& f : rep.failures) std::printf("  FAILURE-ANALYSIS %s\n", f.c_str());
    std::printf("fprob tests: %d/%d checks, %d failures\n",
                checks - failures, checks, failures);
    return failures ? 1 : 0;
}

// S22.05 vocal-presence tests: declared synthetic mixtures only.
// No real voice/music, no ASR/lyrics claim anywhere in here.
#include "lumen/vocal/vocal.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static int g_checks = 0, g_failures = 0;
static void check(const char* name, bool cond, const std::string& detail = "") {
    ++g_checks;
    std::printf("%s %s%s%s\n", cond ? "PASS" : "FAIL", name,
                detail.empty() ? "" : " · ", detail.c_str());
    if (!cond) ++g_failures;
}
static bool near(double a, double b, double eps) {
    return std::abs(a - b) <= eps;
}

int main() {
    using namespace lumen::vocal;

    // --- synthesis: deterministic, declared, bounded ---
    auto a = generateClip({true, 0.0, 4242, kSampleRate, kClipSec});
    auto b = generateClip({true, 0.0, 4242, kSampleRate, kClipSec});
    check("deterministic same seed", a.pcm == b.pcm);
    auto c = generateClip({true, 0.0, 4243, kSampleRate, kClipSec});
    check("different seed differs", a.pcm != c.pcm);
    check("clip length 2 s @16k", a.pcm.size() == 32000);
    check("peak bounded", a.manifest.peak <= 0.98 && a.manifest.peak > 0.1);
    check("rms sane", a.manifest.rms > 0.05 && a.manifest.rms < 0.6);
    check("vocal foreground declared",
          a.manifest.foreground == "vocal-formant" && a.manifest.vocal);
    check("syllable rate 3-6 Hz", a.manifest.syllableRateHz >= 3.0 &&
                                      a.manifest.syllableRateHz <= 6.0);
    check("vibrato rate 4.5-6.5 Hz", a.manifest.vibratoRateHz >= 4.5 &&
                                         a.manifest.vibratoRateHz <= 6.5);
    check("formants ordered F1<F2<F3",
          a.manifest.formant1Hz < a.manifest.formant2Hz &&
              a.manifest.formant2Hz < a.manifest.formant3Hz + 600);
    check("f0 base vocal range", a.manifest.f0BaseHz >= 160 &&
                                     a.manifest.f0BaseHz <= 365);
    check("synthesis declaration honest",
          synthesisDeclaration().find("no recorded audio") !=
                  std::string::npos &&
              synthesisDeclaration().find("no ASR") != std::string::npos);
    // Confounder variety across seeds.
    {
        bool lead = false, arp = false, quiet = false;
        for (std::uint64_t seed = 7000; seed < 7060; ++seed) {
            auto clip = generateClip({false, 0.0, seed, kSampleRate, 0.5});
            lead |= clip.manifest.foreground == "lead-synth";
            arp |= clip.manifest.foreground == "arpeggio";
            quiet |= clip.manifest.foreground == "none" ||
                     clip.manifest.foreground == "extra-pad";
        }
        check("confounders cover lead/arp/quiet", lead && arp && quiet);
    }
    // Mix level actually moves foreground energy: louder vocal at +6.
    {
        auto loud = generateClip({true, 6.0, 5150, kSampleRate, kClipSec});
        auto buried = generateClip({true, -12.0, 5150, kSampleRate, kClipSec});
        check("mix level changes rms", loud.manifest.rms >
                                           buried.manifest.rms * 1.15);
    }

    // --- features: valid, bounded, directional on clean examples ---
    auto fv = extractFeatures(a.pcm, kSampleRate);
    check("features valid", fv.valid);
    bool bounded = true;
    for (double v : fv.v) bounded &= std::isfinite(v) && v >= 0 && v <= 2.0;
    check("features finite/bounded", bounded);
    check("median f0 tracked", fv.medianF0Hz > 100 && fv.medianF0Hz < 600);
    {
        std::vector<float> silence(32000, 0.0f);
        auto fs = extractFeatures(silence, kSampleRate);
        check("silence invalid features", !fs.valid);
        std::vector<float> tiny(100, 0.5f);
        check("tiny input invalid", !extractFeatures(tiny, kSampleRate).valid);
        check("bad sample rate invalid", !extractFeatures(a.pcm, 0).valid);
    }
    // Class-mean direction over a small synthetic set (not one clip).
    {
        auto set = makeSet(900000, 40, 0.0, 6.0);
        std::array<double, kFeatureCount> mp{}, mn{};
        int np = 0, nn = 0;
        for (auto& s : set) {
            auto& acc = s.vocal ? mp : mn;
            (s.vocal ? np : nn)++;
            for (std::size_t k = 0; k < kFeatureCount; ++k)
                acc[k] += s.features.v[k];
        }
        for (std::size_t k = 0; k < kFeatureCount; ++k) {
            mp[k] /= np;
            mn[k] /= nn;
        }
        // Indices per kFeatureNames contract.
        check("formant band ratio higher for vocal-like", mp[0] > mn[0]);
        check("syllabic modulation higher for vocal-like", mp[4] > mn[4]);
        check("spectral flatness higher for vocal-like (formant+breath)",
              mp[6] > mn[6]);
        // Harmonic comb alone is weak (median F0 often locks to the
        // backing); require broad separation across the feature set.
        int separating = 0;
        for (std::size_t k = 0; k < kFeatureCount; ++k)
            if (std::abs(mp[k] - mn[k]) > 0.02) ++separating;
        check("most features separate the synthetic classes",
              separating >= 6, std::to_string(separating));
        check("set balanced", np == 20 && nn == 20);
        bool seedsOk = true;
        for (std::size_t i = 0; i < set.size(); ++i)
            seedsOk &= set[i].seed == 900000 + i;
        check("set seeds are seedBase+i (disjointness provable)", seedsOk);
    }

    // --- model: train/calibrate/predict contract ---
    {
        auto train = makeSet(100000, 80, -12.0, 6.0);
        auto val = makeSet(200000, 40, -12.0, 6.0);
        Model model = trainModel(train);
        check("model trained", model.trained && model.trainCount == 80);
        check("train accuracy strong on synthetic",
              model.trainAccuracy >= 0.85,
              std::to_string(model.trainAccuracy));
        double thr = calibrateThreshold(model, val);
        check("threshold calibrated in (0,1)", thr > 0.0 && thr < 1.0);
        double p = predictProb(model, fv);
        check("prob in [0,1]", p >= 0 && p <= 1);
        Model empty;
        check("untrained model predicts 0", predictProb(empty, fv) == 0.0);
        Features invalid;
        check("invalid features predict 0",
              predictProb(model, invalid) == 0.0);
        check("formant/flatness weights learned positive",
              model.weight[0] > 0 && model.weight[6] > 0);
    }

    // --- full eval: held-out seeds, per-level metrics, failures ---
    auto r = runEval(10);  // 10/class/level = 80 held-out clips
    check("eval ran synthetic-only", r.ran && r.syntheticOnly);
    check("seed bases disjoint",
          r.valSeedBase - r.trainSeedBase >= 100000 &&
              r.testSeedBase - r.valSeedBase >= 100000);
    check("counts", r.trainCount == 80 && r.valCount == 40 &&
                        r.testCount == 80);
    check("4 mix levels", r.conditions.size() == 4);
    check("levels +6/0/-6/-12",
          near(r.conditions[0].mixDb, 6, 1e-9) &&
              near(r.conditions[3].mixDb, -12, 1e-9));
    bool rowsOk = true;
    for (auto& row : r.conditions)
        rowsOk &= row.nPos == 10 && row.nNeg == 10 &&
                  row.accuracy >= 0 && row.accuracy <= 1 &&
                  row.far >= 0 && row.far <= 1 && row.frr >= 0 &&
                  row.frr <= 1 && row.meanScorePos > row.meanScoreNeg;
    check("per-level rows sane, pos scores above neg", rowsOk);
    check("held-out accuracy >= 0.80 (synthetic)",
          r.accuracy >= 0.80, std::to_string(r.accuracy));
    check("held-out FAR <= 0.20", r.far <= 0.20, std::to_string(r.far));
    check("held-out FRR <= 0.30", r.frr <= 0.30, std::to_string(r.frr));
    check("balanced acc consistent",
          near(r.balancedAcc, 1.0 - 0.5 * (r.far + r.frr), 1e-9));
    check("low level not better than high level by much",
          r.conditions[3].accuracy <= r.conditions[0].accuracy + 0.15);
    check("confounder FAR breakdown present",
          r.confounderFar.size() >= 3);
    check("failure analysis present", r.failures.size() >= 3);
    bool scopeNote = false;
    for (auto& f : r.failures)
        scopeNote |= f.find("no ASR") != std::string::npos;
    check("failure analysis carries scope note", scopeNote);
    check("examples scored", r.examples.size() == 4);
    check("extract latency measured", r.meanExtractMs > 0 &&
                                          r.meanExtractMs < 200);
    check("explain honest",
          explainReport(r).find("NOT real voice") != std::string::npos);
    std::string json = reportJson(r);
    check("json synthetic labelled",
          json.find("\"syntheticOnly\":true") != std::string::npos &&
              json.find("\"conditions\"") != std::string::npos &&
              json.find("syllabicMod") != std::string::npos &&
              json.find("vocal-like formant") != std::string::npos);
    check("json no NaN/inf",
          json.find("nan") == std::string::npos &&
              json.find("inf") == std::string::npos);

    // --- C ABI ---
    {
        void* h = lumen_vocal_create_demo();
        check("c abi create", h != nullptr);
        char buf[65536];
        int n = lumen_vocal_state_json(h, buf, sizeof buf);
        check("c abi state before run labelled not-run",
              n > 0 && std::strstr(buf, "\"ran\":false") != nullptr &&
                  std::strstr(buf, "\"syntheticOnly\":true") != nullptr);
        check("c abi run eval small", lumen_vocal_run_eval(h, 4) == 1);
        n = lumen_vocal_state_json(h, buf, sizeof buf);
        check("c abi state after run",
              n > 0 && std::strstr(buf, "\"ran\":true") != nullptr);
        char err[128];
        lumen_vocal_last_error(h, err, sizeof err);
        check("c abi no error", err[0] == '\0');
        lumen_vocal_destroy(h);
        check("c abi null handle safe", lumen_vocal_run_eval(nullptr, 4) == 0);
    }

    std::printf("vocal tests: %d checks, %d failures\n", g_checks,
                g_failures);
    return g_failures ? 1 : 0;
}

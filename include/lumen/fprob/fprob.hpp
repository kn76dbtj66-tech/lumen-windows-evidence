// LUMEN fprob — S22.01 audio fingerprint robustness evaluation.
//
// Larger synthetic corpus + robustness matrix over the existing audio9
// constellation-landmark fingerprint. Every track is ORIGINAL procedural
// synthesis generated in this file (chords/melody/bass/drums from a seeded
// RNG): no real music, no dataset, no downloads, nothing played/output.
// Results therefore characterise the algorithm on synthetic music-like
// material ONLY and must never be quoted as real-music performance.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::fprob {

struct CorpusConfig {
    int tracks = 48;          // reference corpus size N (declared in reports)
    int sampleRate = 16000;
    double seconds = 8.0;
    std::uint64_t seed = 0xF2201ULL;
    int queryTracks = 24;     // genuine queries per condition (spread subset)
    int impostorTracks = 24;  // unseen tracks for false-accept measurement
};

// Deterministic original procedural track (index may exceed corpus size for
// impostors). Same (index, config) -> identical samples.
std::vector<float> generateTrack(int index, const CorpusConfig& cfg);

// Prebuilt hash index over a reference fingerprint: same offset-histogram
// voting semantics as audio9::matchFingerprints (equivalence-tested), but
// the hash map is built once per reference instead of once per query.
struct RefIndex {
    std::vector<std::pair<std::uint32_t, int>> sorted;  // (hash, frame)
    std::size_t landmarks = 0;
    bool valid = false;
};
RefIndex buildRefIndex(const std::vector<std::pair<std::uint32_t, int>>& lm);
double matchIndexed(const std::vector<std::pair<std::uint32_t, int>>& query,
                    const RefIndex& ref);

struct Condition {
    std::string id;      // stable machine id, e.g. "snr_0db"
    std::string label;   // human label, e.g. "Noise SNR 0 dB"
    std::string family;  // clean|gain|noise|eq|echo|stretch|pitch|clip|
                         // quantize|lowpass|excerpt|overlap|codec
    bool operational = false;  // part of the mild/operational calibration set
};

std::vector<Condition> conditions();

// Apply one named condition. `other` is only used by overlap conditions.
// Unknown id returns the input unchanged. Deterministic in `seed`.
std::vector<float> applyCondition(const std::vector<float>& in,
                                  const std::vector<float>& other,
                                  const std::string& conditionId,
                                  int sampleRate, std::uint64_t seed);

struct ConditionResult {
    std::string id, label, family;
    int queries = 0;
    double recallAt1 = 0.0;        // argmax score == true track
    double acceptedRecall = 0.0;   // argmax true AND score >= calibrated thr
    double meanTrueScore = 0.0;
    double meanBestWrongScore = 0.0;
    double maxBestWrongScore = 0.0;
    int falseAccepts = 0;  // best wrong >= calibrated thr and beats true
};

struct EvalReport {
    bool valid = false;
    int tracks = 0, queryTracks = 0, impostorTracks = 0;
    int sampleRate = 0;
    double seconds = 0.0;
    std::vector<ConditionResult> matrix;
    // Threshold calibration (operational subset pooled genuine vs best-wrong
    // + impostor best scores; sweep maximising Youden J, ties -> higher thr).
    double calibratedThreshold = 0.0;
    double farAtCalibrated = 0.0, frrAtCalibrated = 0.0;
    double farAt012 = 0.0, frrAt012 = 0.0;  // audio9 "likely-same" floor
    double farAt035 = 0.0, frrAt035 = 0.0;  // audio9 "same-recording" floor
    int impostorQueries = 0;
    double impostorMeanBest = 0.0, impostorMaxBest = 0.0;
    double meanExtractMs = 0.0;  // fingerprint extraction per query
    double meanSearchMs = 0.0;   // match vs whole corpus per query
    std::vector<std::string> failures;  // honest failure analysis lines
    std::string json() const;
};

// Full evaluation: enrol corpus, run every condition, impostors, calibrate.
// Analysis only; no audio output, no files, no network.
EvalReport runEval(const CorpusConfig& cfg = {});

std::string explainReport(const EvalReport& r);

}  // namespace lumen::fprob

// ---- C API for the Python/QML bridge (ctypes) -----------------------------
extern "C" {
void* lumen_fprob_create_demo();
void lumen_fprob_destroy(void* h);
// Runs the evaluation synchronously (declared synthetic config); 1 on ok.
int lumen_fprob_run_eval(void* h, int tracks, int queryTracks);
int lumen_fprob_state_json(void* h, char* buf, int cap);
int lumen_fprob_last_error(void* h, char* buf, int cap);
}

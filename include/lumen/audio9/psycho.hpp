// LUMEN audio9 — psychoacoustics: Bark critical bands, masking threshold
// (excitation spreading), roughness / fluctuation strength (envelope
// modulation), sharpness and tonality. Heuristic, synthetic-tested models
// for Director decisions (e.g. "the wash is masking the vocal band"),
// not certified ISO 532 / DIN 45692 implementations.
#pragma once
#include <span>
#include <string>
#include <vector>

namespace lumen::audio9 {

double hzToBark(double hz);       // Zwicker bark scale
double barkToHz(double bark);
double erbBandwidthHz(double hz); // Glasberg-Moore ERB

struct PsychoReport {
    bool valid = false;
    std::vector<double> bandCentreHz;   // 24 Bark bands
    std::vector<double> bandLevelDb;    // per-band level, dBFS-ish (rel.)
    std::vector<double> maskingDb;      // masked threshold per band
    double peakBandHz = 0.0;
    double roughness01 = 0.0;      // AM energy 15-300 Hz, peak ~70 Hz
    double roughnessHz = 0.0;      // dominant modulation rate there
    double fluctuation01 = 0.0;    // AM energy 0.5-20 Hz, peak ~4 Hz
    double fluctuationHz = 0.0;
    double sharpness = 0.0;        // acum-like, ~1 for narrowband 1 kHz
    double tonality01 = 0.0;       // peak-vs-median spectral prominence
    double loudnessSoneApprox = 0.0;  // very rough, from A-weighted level
    std::string label;  // "silent"|"tonal"|"noisy"|"rough"|"bright"|"balanced"
};
PsychoReport analyzePsycho(std::span<const float> mono, int sampleRate);

// How much headroom (dB) a probe at hz/levelDb has above the masking
// threshold of this report: negative = masked (inaudible under the masker).
double maskingHeadroomDb(const PsychoReport& r, double hz, double levelDb);

std::string psychoJson(const PsychoReport& r);
std::string explainPsycho(const PsychoReport& r);

} // namespace lumen::audio9

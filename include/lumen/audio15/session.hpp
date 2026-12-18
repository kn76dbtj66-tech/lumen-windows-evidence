// LUMEN audio15 — session facade: mono PCM -> resample/quantize previews,
// entropy-coding estimate, frame-energy GMM, Butterworth HF balance and
// ranked preview-only Director intents. No output of any kind.
#pragma once
#include "lumen/audio15/entropy15.hpp"
#include "lumen/audio15/filter15.hpp"
#include "lumen/audio15/ica15.hpp"
#include "lumen/audio15/resample15.hpp"
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio15 {

struct DirectorIntent15 {
    std::string kind;  // hold-safe, compressible, dynamic-contrast, ...
    double confidence01 = 0.0;
    std::string rationale;
    bool previewOnly = true;
};

struct Session15Report {
    bool valid = false;
    int sampleRate = 0;
    std::size_t samples = 0;
    double rms = 0.0;
    double peak = 0.0;
    QuantizeResult quantize16;     // TPDF-dithered 16-bit preview stats
    HuffmanResult huffman8;        // entropy coding of 8-bit codes
    GmmResult energyGmm;           // 2-component GMM on frame log-RMS
    double loudFrameShare = 0.0;   // MAP share of the louder component
    double hfEnergyRatio = 0.0;    // energy above the split / total
    std::size_t resampled16k = 0;  // preview length at 16 kHz (0 if n/a)
    std::vector<DirectorIntent15> intents;  // ranked, hold-safe first
    std::string diagnosticsJson;
};

class Session15 {
public:
    explicit Session15(int sampleRate) : sampleRate_(sampleRate) {}
    // Analyses at most the first 4 seconds.
    Session15Report analyze(std::span<const float> mono) const;
    std::string explain(const Session15Report& r) const;

private:
    int sampleRate_;
};

}  // namespace lumen::audio15

// LUMEN audio11 — session facade: stereo PCM in, snapshot + preview-only
// Director intents out. No DMX/network output anywhere.
#pragma once
#include "lumen/audio11/filterdesign.hpp"
#include "lumen/audio11/master.hpp"
#include "lumen/audio11/separate.hpp"
#include "lumen/audio11/stretch.hpp"
#include <span>
#include <string>
#include <vector>
namespace lumen::audio11 {
struct DirectorIntent11 {
    std::string kind; // hold-safe,true-peak-risk,narrow-mono,wide-stereo,
                      // percussive-dominant,harmonic-dominant,master-preview,reactive-ok
    double confidence01 = 0.0;
    std::string reason;
    bool previewOnly = true;
};
struct Session11Config {
    MasterSpec master;
    bool renderMasterPreview = false;
    bool analyzeSeparation = true; // HPSS on up to first 2 s of mono mix
};
struct Session11Snapshot {
    bool silent = true;
    double peakDbFs = -120, rmsDbFs = -120, truePeakDb = -120;
    double correlation = 0, dominantFreqHz = 0;
    bool separationComputed = false;
    double harmonicEnergyRatio01 = 0.5;
    bool masterComputed = false;
    MasterResult master;
    std::vector<DirectorIntent11> intents;
};
class Session11 {
public:
    explicit Session11(Session11Config cfg = {}) : cfg_(cfg) {}
    Session11Snapshot analyze(std::span<const float> left, std::span<const float> right,
                              int sampleRate) const;
    std::string diagnosticsJson(const Session11Snapshot& s) const;
    std::string explain(const Session11Snapshot& s) const;
private:
    Session11Config cfg_;
};
std::vector<DirectorIntent11> suggestIntents11(const Session11Snapshot& s);
} // namespace lumen::audio11

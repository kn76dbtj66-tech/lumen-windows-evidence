// LUMEN audio10 — effects preview renders (delay/reverb/modulation/drive).
// Buffers only: nothing is played out, no DMX/network output. Every spec is
// sanitised (clamped) before rendering so a hostile preset cannot produce
// runaway feedback or NaNs.
#pragma once
#include <span>
#include <string>
#include <vector>

namespace lumen::audio10 {

struct StereoBuffer {
    std::vector<float> left, right;
    bool valid = false;
};

struct DelaySpec {
    double delayMs = 375.0;     // clamped 1..4000
    double feedback01 = 0.35;   // clamped 0..0.95 (stability)
    double wet01 = 0.3;         // clamped 0..1
    double damp01 = 0.2;        // one-pole lowpass in the loop, 0..1
    bool pingPong = false;      // stereo: echoes bounce L<->R
};
DelaySpec sanitize(DelaySpec s);
std::vector<float> renderDelay(std::span<const float> mono, int sampleRate,
                               DelaySpec spec);
// Output length = input + tailSec of echoes (default: until -60 dB approx).
StereoBuffer renderStereoDelay(std::span<const float> left,
                               std::span<const float> right, int sampleRate,
                               DelaySpec spec, double tailSec = -1.0);

struct ReverbSpec {
    double roomSize01 = 0.6;    // comb lengths / feedback, 0..1
    double damping01 = 0.4;     // HF absorption in combs, 0..1
    double wet01 = 0.25;
    double predelayMs = 12.0;   // 0..250
    double width01 = 0.8;       // stereo decorrelation mix, 0..1
};
ReverbSpec sanitize(ReverbSpec s);
// Schroeder/Freeverb-style: 4 parallel damped combs -> 2 series allpasses
// per channel, right channel detuned. Tail appended (tailSec<0 => auto
// from room size, capped 8 s).
StereoBuffer renderReverb(std::span<const float> left,
                          std::span<const float> right, int sampleRate,
                          ReverbSpec spec, double tailSec = -1.0);
// Measured RT60 of the render itself: impulse in, Schroeder EDC slope out.
double estimateReverbRt60Sec(ReverbSpec spec, int sampleRate);

enum class ModKind { Chorus, Flanger, Phaser };
struct ModSpec {
    ModKind kind = ModKind::Chorus;
    double rateHz = 0.6;        // 0.01..10
    double depth01 = 0.5;       // 0..1
    double feedback01 = 0.0;    // 0..0.9 (flanger/phaser resonance)
    double wet01 = 0.5;
    int stages = 4;             // phaser allpass stages, clamped 2..8
};
ModSpec sanitize(ModSpec s);
StereoBuffer renderModulation(std::span<const float> left,
                              std::span<const float> right, int sampleRate,
                              ModSpec spec);

enum class DriveKind { SoftClip, HardClip, Foldback, BitCrush };
struct DriveSpec {
    DriveKind kind = DriveKind::SoftClip;
    double driveDb = 12.0;      // 0..48 (not used by BitCrush)
    double wet01 = 1.0;
    int bits = 6;               // BitCrush: 1..16
    int downsample = 4;         // BitCrush sample-hold factor, 1..64
};
DriveSpec sanitize(DriveSpec s);
std::vector<float> renderDrive(std::span<const float> mono, DriveSpec spec);
// THD-style harmonic estimate of the waveshaper at a probe level is in
// audio9 measure; here we report added-harmonic energy ratio vs input.
double driveHarmonicRatio(DriveSpec spec, int sampleRate = 44100);

struct TremoloSpec {
    double rateHz = 5.0;        // 0.05..20
    double depth01 = 0.6;
    bool autoPan = false;       // true: L/R in antiphase, constant-ish power
};
TremoloSpec sanitize(TremoloSpec s);
StereoBuffer renderTremolo(std::span<const float> left,
                           std::span<const float> right, int sampleRate,
                           TremoloSpec spec);

struct ChainSpec {
    bool useDrive = false;  DriveSpec drive;
    bool useMod = false;    ModSpec mod;
    bool useDelay = false;  DelaySpec delay;
    bool useReverb = false; ReverbSpec reverb;
    bool useTremolo = false; TremoloSpec tremolo;
    double ceilingDbFs = -1.0;  // final peak ceiling, clamped -24..0
    bool normalizeToCeiling = false;  // gain up to ceiling (else only limit)
};
struct ChainReport {
    bool valid = false;
    StereoBuffer audio;
    double inputPeakDbFs = -120.0, outputPeakDbFs = -120.0;
    double outputRmsDbFs = -120.0, gainAppliedDb = 0.0;
    bool limited = false;
    std::vector<std::string> stages;  // applied stage names, in order
};
// Fixed musical order: drive -> modulation -> delay -> reverb -> tremolo.
ChainReport renderChain(std::span<const float> left,
                        std::span<const float> right, int sampleRate,
                        ChainSpec spec);
std::string chainJson(const ChainReport& r);
std::string explainChain(const ChainReport& r);

} // namespace lumen::audio10

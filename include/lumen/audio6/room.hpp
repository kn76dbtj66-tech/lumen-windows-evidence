// LUMEN audio6 — room/PA acoustics depth from an impulse response.
// Schroeder decay (RT60/EDT), clarity (C50/C80/D50/Ts), early reflections,
// low-frequency modal peaks and preview-only EQ notch suggestions.
// Measurement maths only: no DSP is applied to any live output.
#pragma once
#include <span>
#include <string>
#include <vector>

namespace lumen::audio6 {

struct EarlyReflection {
    double timeSec = 0.0;    // relative to the direct sound
    double levelDb = 0.0;    // relative to direct peak, <= 0
    double distanceM = 0.0;  // extra path length vs. direct (c * t)
};

struct ModalPeak {
    double freqHz = 0.0;
    double levelDb = 0.0;        // relative to strongest low-frequency bin
    double prominenceDb = 0.0;   // above neighbouring spectrum
};

struct RoomAnalysis {
    bool valid = false;
    double directTimeSec = 0.0;
    double peakLevel = 0.0;
    double rt60Sec = 0.0;        // T30 extrapolation, T20 fallback
    double edtSec = 0.0;         // early decay time (0..-10 dB slope)
    double c50Db = 0.0, c80Db = 0.0;
    double d50 = 0.0;            // definition, 0..1
    double centreTimeMs = 0.0;   // Ts
    double decayRangeDb = 0.0;   // usable Schroeder range actually observed
    std::vector<EarlyReflection> reflections; // strongest first, <= 12
    std::vector<ModalPeak> modes;             // 20..300 Hz, strongest first
    std::string verdict;         // "dead"/"controlled"/"live"/"very live"/...
};

RoomAnalysis analyzeImpulseResponse(std::span<const float> ir, int sampleRate,
                                    double speedOfSound = 343.0);

// Schroeder energy decay curve in dB (0 at direct, monotonically falling).
// Exposed for UI plotting; empty on invalid input.
std::vector<double> schroederCurveDb(std::span<const float> ir, int sampleRate,
                                     int maxPoints = 512);

struct EqSuggestion {
    double freqHz = 0.0;
    double gainDb = 0.0;   // negative = cut (notch), preview only
    double q = 8.0;
    std::string reason;
};
// Conservative notch suggestions for prominent modes. Never boosts.
std::vector<EqSuggestion> suggestRoomEq(const RoomAnalysis& room,
                                        double maxCutDb = 6.0);

// Feedback-risk score 0..1 from modal prominence + long RT60 (heuristic).
double feedbackRisk01(const RoomAnalysis& room);

std::string explainRoom(const RoomAnalysis& room);
std::string roomToJson(const RoomAnalysis& room);

} // namespace lumen::audio6

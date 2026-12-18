// LUMEN audio10 — spatial depth: VBAP, first-order ambisonics (AmbiX
// ACN/SN3D), intensity-vector DOA, simple binaural head model, distance.
// Conventions: azimuth 0 = front, +90 = left (counter-clockwise from
// above), elevation +90 = up. FOA axes x=front, y=left, z=up.
// Preview maths only; no output device is touched.
#pragma once
#include "lumen/audio10/effects.hpp"  // StereoBuffer
#include <span>
#include <string>
#include <vector>

namespace lumen::audio10 {

struct Speaker {
    std::string name;
    double azimuthDeg = 0.0;
    double elevationDeg = 0.0;
};
// Standard layouts (azimuths only; LFE excluded).
std::vector<Speaker> layoutStereo();   // L +30, R -30
std::vector<Speaker> layout51();       // L R C Ls Rs
std::vector<Speaker> layout71();       // + Lss Rss
std::vector<Speaker> layoutRing(int count);  // evenly spaced, first at 0

// 2D VBAP: constant-power gains over the bracketing speaker pair.
// spread01 blends toward equal power on all speakers (0 = point source).
// Gains are power-normalised (sum of squares = 1) when layout non-empty.
std::vector<double> vbapGains(const std::vector<Speaker>& layout,
                              double azimuthDeg, double spread01 = 0.0);

// ---- First-order ambisonics ---------------------------------------------
struct FoaSample { double w = 0, x = 0, y = 0, z = 0; };  // ACN, SN3D
struct FoaBuffer {
    std::vector<float> w, x, y, z;
    bool valid = false;
};
// SN3D encode: w = s, (x,y,z) = s * unit direction.
FoaSample foaEncodeSample(double s, double azimuthDeg, double elevationDeg);
FoaBuffer foaEncode(std::span<const float> mono, double azimuthDeg,
                    double elevationDeg);
// Mix another encoded source into an existing field (same length or grown).
void foaAdd(FoaBuffer& field, std::span<const float> mono,
            double azimuthDeg, double elevationDeg);
// Format conversions (sample-wise): SN3D <-> N3D (order-1 x sqrt3),
// SN3D <-> FuMa (w / sqrt2).
FoaSample sn3dToN3d(FoaSample s);
FoaSample n3dToSn3d(FoaSample s);
FoaSample sn3dToFuMa(FoaSample s);
FoaSample fuMaToSn3d(FoaSample s);
// Rotate the sound field (yaw about z CCW, pitch about y, roll about x;
// applied yaw->pitch->roll to the xyz vector part; w unchanged).
FoaBuffer foaRotate(const FoaBuffer& in, double yawDeg, double pitchDeg,
                    double rollDeg);
// Virtual microphone: pattern01 0 = omni (w), 0.5 = cardioid, 1 = fig-8.
// out = (1-p)*w + p*(dir . xyz); cardioid on-axis gain = 1.
std::vector<float> foaVirtualMic(const FoaBuffer& in, double azimuthDeg,
                                 double elevationDeg, double pattern01 = 0.5);
// Basic decoder to a speaker layout (max-rE-flavoured weights, then
// power-normalised per sample block). Returns one buffer per speaker.
std::vector<std::vector<float>> foaDecode(const FoaBuffer& in,
                                          const std::vector<Speaker>& layout);

struct DoaReport {
    bool valid = false;
    double azimuthDeg = 0.0, elevationDeg = 0.0;
    double diffuseness01 = 1.0;   // 0 = single plane wave, 1 = diffuse
    double energyDbFs = -120.0;
};
// Intensity-vector DOA over the whole buffer: I = -<w * (x,y,z)>.
DoaReport foaDirectionOfArrival(const FoaBuffer& in);
std::string doaJson(const DoaReport& r);
std::string explainDoa(const DoaReport& r);

// ---- Binaural + distance --------------------------------------------------
struct BinauralReport {
    bool valid = false;
    StereoBuffer audio;
    double itdMicroSec = 0.0;   // signed: + = left ear first (source left)
    double ildDb = 0.0;         // signed: + = left louder
};
// Woodworth ITD (head radius 8.75 cm) + ILD/head-shadow lowpass model.
// Not a measured HRTF — documented approximation for preview.
BinauralReport renderBinaural(std::span<const float> mono, int sampleRate,
                              double azimuthDeg, double elevationDeg = 0.0,
                              double distanceM = 2.0);
double woodworthItdMicroSec(double azimuthDeg);

struct DistanceModel {
    double gainDb = 0.0;        // vs 1 m reference, clamped -60..+12
    double delayMs = 0.0;       // propagation at 343 m/s
    double airLowpassHz = 20000.0;  // crude HF air absorption corner
};
DistanceModel distanceModel(double distanceM);

} // namespace lumen::audio10

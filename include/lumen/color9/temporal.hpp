#pragma once
// LUMEN color9 — temporal colour: Talbot-Plateau time averaging, PWM
// waveforms and low-duty chromaticity shift, frame-rate-control (FRC)
// temporal dithering sequences, sequential-colour (DLP colour wheel)
// duty/brightness/colour-breakup estimates, persistence & motion blur
// (MPRT), aliasing/beat frequencies against camera sampling, rolling-
// shutter banding counts, strobe freeze blur and modulation depth.
// Complements led6 flicker metrics (not duplicated). Virtual only.
#include "lumen/color/color.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace lumen::color9 {

using color::Srgb;
using color::Xy;

// ------------------------------------------------------- time averaging
// Talbot-Plateau: above fusion, perceived level = time average.
double talbotPlateauLevel(const std::vector<double>& waveform);
Srgb talbotPlateauColor(const std::vector<Srgb>& frames); // linear average
// Modulation depth (max-min)/(max+min) of a waveform, 0..1.
double modulationDepth(const std::vector<double>& waveform);
// Duty cycle of a waveform above a threshold fraction of its peak.
double waveformDuty(const std::vector<double>& waveform, double thresholdFrac = 0.5);

// ------------------------------------------------------------ PWM
// Ideal square PWM waveform sampled at sampleRateHz for durationSec.
std::vector<double> pwmWaveform(double duty01, double frequencyHz,
                                double sampleRateHz, double durationSec);
// Perceived linear level of PWM dimming is the duty cycle (Talbot).
double pwmPerceivedLevel(double duty01);
// LED chromaticity typically shifts at very low duty (junction cooling /
// current-density effects): blend full-drive xy toward a low-drive xy.
Xy pwmChromaticity(Xy fullDrive, Xy lowDrive, double duty01);
// Minimum PWM frequency so the period holds `steps` dimming steps with a
// timer tick of tickNs (resolution vs frequency trade-off).
double pwmMaxFrequencyForSteps(int steps, double tickNs);
int pwmStepsAtFrequency(double frequencyHz, double tickNs);

// ------------------------------------------------------------ FRC
// Frame-rate control: sequence of `frames` code values (0..2^bits-1)
// whose time average best matches level01, extra-LSB frames spread as
// evenly as possible (Bresenham distribution).
std::vector<int> frcFrameValues(double level01, int bits, std::size_t frames);
double frcPerceivedLevel(const std::vector<int>& values, int bits);
// Effective extra bits FRC adds: log2(frames) when frames is a power of 2.
double frcEffectiveBits(int bits, std::size_t frames);

// ------------------------------------------------- sequential colour
struct WheelSegment {
    std::string name;
    Srgb color{};
    double angleDeg = 0;
};
enum class WheelPreset { Rgb, Rgbw, Rgbrgb, Rgbcyw };
const char* wheelPresetName(WheelPreset p);
std::vector<WheelSegment> colorWheel(WheelPreset preset);
// Fraction of the wheel period a named segment is lit (0 if absent).
double wheelSegmentDuty(const std::vector<WheelSegment>& wheel,
                        const std::string& name);
// White-segment brightness gain vs pure RGB at the same lamp power
// (white segment passes ~3x the light of a colour segment).
double wheelBrightnessGain(const std::vector<WheelSegment>& wheel);
// Colour-field rate (Hz): segments per revolution x wheel revolutions.
double sequentialFieldRateHz(const std::vector<WheelSegment>& wheel,
                             double wheelHz);
// Colour breakup: retinal separation (arcmin) between successive colour
// fields for an eye sweeping at eyeVelocityDegPerSec.
double colorBreakupArcmin(double eyeVelocityDegPerSec, double fieldRateHz);
// Risk band for a separation: "invisible" / "slight" / "visible" / "severe".
const char* colorBreakupBand(double separationArcmin);

// ------------------------------------------------- persistence / motion
// Exponential phosphor/pixel persistence: level remaining after t.
double persistenceLevel(double seconds, double tauSec);
// Motion-picture response time (ms) from persistence tau (10-90% span).
double mprtMs(double tauSec);
// Blur width (px) for an object moving at px/s under sample-and-hold
// with the given frame rate and persistence.
double motionBlurPx(double velocityPxPerSec, double frameRateHz, double tauSec = 0.0);
// Strobe freeze: blur (mm) of a subject moving at m/s during a flash.
double strobeFreezeBlurMm(double velocityMPerSec, double flashDurationSec);

// ------------------------------------------------- aliasing / camera
// Alias (beat) frequency when sampling signalHz at sampleHz.
double beatFrequencyHz(double signalHz, double sampleHz);
// True when a camera shutter duration integrates whole PWM periods
// (banding-free), within tolerance.
bool shutterIntegratesPwm(double shutterSec, double pwmHz, double toleranceFrac = 0.01);
// Banding-free shutter durations near a target: multiples of the PWM
// period, longest first, up to `count` entries.
std::vector<double> bandingFreeShutters(double pwmHz, double targetSec,
                                        std::size_t count = 4);
// Number of bright bands across a rolling-shutter frame.
double rollingShutterBands(double pwmHz, double readoutSec);

std::string explainTemporal(double pwmHz, double duty01);

} // namespace lumen::color9

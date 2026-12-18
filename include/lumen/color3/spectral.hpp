#pragma once
// LUMEN color3 — spectral power distributions (SPD).
// 380..780 nm in 5 nm steps (81 samples). CIE 1931 2-degree colour matching
// functions use the published multi-lobe Gaussian analytic fit (Wyman, Sloan
// & Shirley 2013), documented as an approximation: good to ~0.001-0.003 in xy
// for broadband sources, not a substitute for tabulated CIE data in metrology.
// Demo mode only: virtual light, no physical output.
#include "lumen/color/color.hpp"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace lumen::color3 {

using color::Srgb;
using color::Xy;
using color::Xyz;

inline constexpr double kSpdMinNm = 380.0;
inline constexpr double kSpdMaxNm = 780.0;
inline constexpr double kSpdStepNm = 5.0;
inline constexpr std::size_t kSpdSamples = 81;
inline constexpr double spdWavelength(std::size_t i) {
    return kSpdMinNm + kSpdStepNm * static_cast<double>(i);
}

// Analytic CIE 1931 2deg CMFs at a wavelength (approximation, see header).
struct Cmf { double x = 0, y = 0, z = 0; };
Cmf cie1931Cmf(double wavelengthNm);
// Chromaticity of a monochromatic stimulus; nullopt outside 380..780.
// The analytic fit is clamped to its trustworthy 400..640 nm range, so
// deep-violet/far-red locus points saturate at the corners.
std::optional<Xy> spectrumLocusXy(double wavelengthNm);

struct Spd {
    std::array<double, kSpdSamples> v{}; // relative power per sample, >= 0 nominal
    [[nodiscard]] bool isFinite() const;
    [[nodiscard]] bool isBlack(double eps = 1e-15) const;
    [[nodiscard]] double totalPower() const;      // sum * step (relative units)
    [[nodiscard]] double peak() const;
    [[nodiscard]] double peakWavelengthNm() const; // 0 if black
    [[nodiscard]] double centroidNm() const;       // power-weighted mean, 0 if black
    // Full width at half maximum around the global peak (nm); 0 if black,
    // full range if the half level is never crossed on a side.
    [[nodiscard]] double fwhmNm() const;
    [[nodiscard]] double valueAt(double wavelengthNm) const; // linear interp, 0 outside
    Spd operator+(const Spd& o) const;
    Spd operator*(double s) const;
    // Scale so peak == 1 (black stays black).
    [[nodiscard]] Spd normalizedToPeak() const;
    // Scale so totalPower == 1 (black stays black).
    [[nodiscard]] Spd normalizedToPower() const;
    // XYZ with Y scaled to `luminanceY` (relative); black -> {0,0,0}.
    [[nodiscard]] Xyz toXyz(double luminanceY = 1.0) const;
    [[nodiscard]] std::optional<Xy> toXy() const;
    [[nodiscard]] Srgb toSrgbPreview() const; // gamut-clamped preview
    // Luminous efficacy of radiation: 683 * int(S*ybar) / int(S), lm/W.
    [[nodiscard]] double luminousEfficacyLmPerW() const;
    // Fraction of radiant power inside [loNm, hiNm].
    [[nodiscard]] double powerFraction(double loNm, double hiNm) const;
};

// ------------------------------------------------------------ SPD sources
Spd spdBlackbody(double kelvin);                    // Planck's law, peak-normalized
Spd spdEqualEnergy();                               // flat
Spd spdGaussian(double centerNm, double fwhmNm, double amplitude = 1.0);
// Phosphor-converted white LED model: blue pump + broad phosphor hump(s).
// Warm whites get a stronger red shoulder. Original parametric model.
Spd spdPhosphorLed(double kelvin);
// Narrowband RGB LED mix from per-die centre wavelengths and drives 0..1.
Spd spdRgbLed(double rDrive, double gDrive, double bDrive,
              double rNm = 625.0, double gNm = 530.0, double bNm = 465.0);
// Sum of weighted Gaussian emitters (name, centre, fwhm, drive).
struct GaussianEmitter { std::string name; double centerNm = 550, fwhmNm = 25, drive = 0; };
Spd spdFromEmitters(const std::vector<GaussianEmitter>& emitters);

// Resample arbitrary (wavelength, value) data onto the SPD grid (linear,
// clamped ends outside the data range to 0). Input need not be sorted.
Spd spdFromSamples(std::vector<std::pair<double, double>> samples);
// CSV-ish text: lines "nm,value" (comma/space/tab separated, # comments).
std::optional<Spd> spdFromText(const std::string& text);
std::string spdToText(const Spd& spd);

// ------------------------------------------------- dominant wavelength etc.
struct DominantWavelength {
    double wavelengthNm = 0;   // dominant, or complementary if isComplementary
    bool isComplementary = false; // purples: no dominant wavelength exists
    double excitationPurity = 0;  // 0 at white point, 1 on spectrum locus
    bool valid = false;
};
// Ray from white point through xy to the spectrum locus (or, for purples,
// backwards to the complementary wavelength).
DominantWavelength dominantWavelength(Xy xy, Xy white = color::whiteXy(color::WhitePoint::D65));

// Spectral similarity 0..1 (cosine similarity of peak-normalized SPDs).
double spdCosineSimilarity(const Spd& a, const Spd& b);
// RMS spectral difference after both are scaled to the same Y.
double spdRmsDifference(const Spd& a, const Spd& b);
// Metamerism report: how alike the colours are vs how different the spectra
// (and hence rendering of objects) can be. renderingDeltaE is the mean
// CIEDE2000 over the synthetic reflectance set in quality.hpp.
struct MetamerReport {
    double colorDeltaE = 0;      // between the two SPDs as colours (same Y)
    double spectralRms = 0;      // 0 = identical spectra
    double cosineSimilarity = 0; // 1 = identical shape
    bool areMetamers = false;    // colour match but spectra differ materially
};
MetamerReport metamerReport(const Spd& a, const Spd& b);

} // namespace lumen::color3

#pragma once
// LUMEN color15 — metal patina / scenic ageing: two-stage oxidation
// colour (substrate -> early tarnish -> mature patina), parabolic film
// growth, humidity/salt/coating environment factors, polishing back and
// age estimation from an observed colour. Virtual/parametric prop and
// set-dressing planning only: not calibrated, not photometry, not a
// corrosion-engineering model.
#include "lumen/color/color.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lumen::color15 {

using color::LinearRgb;
using color::Srgb;

struct PatinaPreset {
    const char* name;
    Srgb substrate;   // fresh metal
    Srgb early;       // first tarnish / oxide
    Srgb mature;      // fully developed patina
    double tauYears;  // effective age at which coverage = 1 - 1/e
    double filmMicronsPerSqrtYear; // parabolic film-growth coefficient
};
std::vector<PatinaPreset> patinaPresets();
std::optional<PatinaPreset> patinaByName(const std::string& name);

// Environment speed-up of ageing: dry indoor air is slow, humid salty
// air fast. humidity01/salt01 are clamped 0..1; a clear coat
// (coating01) slows ageing by up to 90%.
double environmentFactor(double humidity01, double salt01,
                         double coating01 = 0.0);
// Effective (reference-environment) age in years.
double effectiveAgeYears(double ageYears, double humidity01, double salt01,
                         double coating01 = 0.0);
// Patina coverage 0..1: 1 - exp(-sqrt(effectiveAge / tau)).
double patinaCoverage(const PatinaPreset& metal, double ageYears,
                      double humidity01, double salt01,
                      double coating01 = 0.0);
// Inverse: calendar years to reach a coverage in this environment;
// +inf for coverage >= 1, 0 for coverage <= 0.
double yearsForCoverage(const PatinaPreset& metal, double coverage,
                        double humidity01, double salt01,
                        double coating01 = 0.0);
// Two-stage colour: coverage 0..0.5 mixes substrate -> early,
// 0.5..1 mixes early -> mature (linear light).
Srgb patinaColorAtCoverage(const PatinaPreset& metal, double coverage);
Srgb patinaColor(const PatinaPreset& metal, double ageYears,
                 double humidity01, double salt01, double coating01 = 0.0);

// Parabolic oxide-film thickness (micrometres): k * sqrt(effectiveAge).
double filmThicknessMicrons(const PatinaPreset& metal, double ageYears,
                            double humidity01, double salt01,
                            double coating01 = 0.0);
// Inverse of the above; +inf never happens for finite targets, 0 for
// target <= 0.
double yearsForFilmThickness(const PatinaPreset& metal, double microns,
                             double humidity01, double salt01,
                             double coating01 = 0.0);

// Polishing removes a fraction of the coverage (polish01 = 1 returns
// the bare substrate colour).
double polishedCoverage(double coverage, double polish01);
Srgb polishedColor(const PatinaPreset& metal, double ageYears,
                   double humidity01, double salt01, double polish01,
                   double coating01 = 0.0);

// Estimate the age whose patina colour best matches an observed colour
// (golden-section search over coverage). `deltaE` reports the residual,
// so a poor match is honest rather than hidden.
struct AgeEstimate {
    double ageYears = 0;
    double coverage = 0;
    double deltaE = 0;
};
AgeEstimate estimateAge(const PatinaPreset& metal, const Srgb& observed,
                        double humidity01, double salt01,
                        double coating01 = 0.0);

std::string explainPatina(const PatinaPreset& metal);

} // namespace lumen::color15

#pragma once
// LUMEN color14 — responsive ("smart") colour materials: thermochromic
// (temperature, with heating/cooling hysteresis), photochromic (UV dose
// kinetics: darken under UV, fade thermally) and electrochromic (charge /
// optical density / switching energy). Virtual materials for set, costume
// and prop planning; presets are original approximations of common
// material classes, not manufacturer data.
#include "lumen/color/color.hpp"

#include <string>
#include <vector>

namespace lumen::color14 {

using color::LinearRgb;
using color::Srgb;

// ---------------------------------------------------------- thermochromic
struct ThermoMaterial {
    const char* name;
    Srgb cold;
    Srgb hot;
    double transitionC;  // midpoint on heating
    double widthC;       // 10%..90% transition width, > 0
    double hysteresisC;  // cooling midpoint sits this far below heating
};

// Leuco-dye / liquid-crystal style presets (planning approximations).
std::vector<ThermoMaterial> thermoPresets();

// Fraction in the hot state 0..1: logistic in temperature. On cooling the
// midpoint shifts down by hysteresisC, so the colour at a given
// temperature depends on the direction of travel.
double thermoFraction(const ThermoMaterial& m, double tempC, bool heating);
Srgb thermoColor(const ThermoMaterial& m, double tempC, bool heating);
// Inverse: temperature at which the hot fraction equals `fraction`
// (clamped to (0,1)) for the given direction of travel.
double tempForThermoFraction(const ThermoMaterial& m, double fraction,
                             bool heating);
// Colour difference between heating and cooling branches at one
// temperature (the visible hysteresis loop width, CIEDE2000).
double hysteresisDeltaE(const ThermoMaterial& m, double tempC);

// ----------------------------------------------------------- photochromic
struct PhotoMaterial {
    const char* name;
    Srgb clear;
    Srgb dark;
    double darkenRate; // per unit UV index, 1/s
    double fadeRate;   // thermal fade, 1/s
    double maxDarkening; // saturation fraction 0..1
};

std::vector<PhotoMaterial> photoPresets();

// Steady-state dark fraction under constant UV index:
// maxDarkening * kUv*UV / (kUv*UV + kFade).
double photoSteadyFraction(const PhotoMaterial& m, double uvIndex);
// Dark fraction after `seconds` at constant UV, starting from `fraction0`
// (exponential approach to steady state).
double photoFractionAfter(const PhotoMaterial& m, double fraction0,
                          double uvIndex, double seconds);
// Seconds to reach `targetFraction` from `fraction0` at constant UV;
// +inf if the target is beyond the steady state (or already passed in the
// wrong direction), 0 if already there.
double photoTimeToFraction(const PhotoMaterial& m, double fraction0,
                           double uvIndex, double targetFraction);
Srgb photoColor(const PhotoMaterial& m, double fraction);
// UV index needed for a steady dark fraction; +inf at/above saturation.
double uvForPhotoFraction(const PhotoMaterial& m, double fraction);

// --------------------------------------------------------- electrochromic
struct ElectroMaterial {
    const char* name;
    Srgb bleached;
    Srgb colored;
    double bleachedTransmittance;  // 0..1
    double colorationEfficiency;   // cm^2/C: optical density per charge
    double driveVoltage;           // nominal switching voltage
};

std::vector<ElectroMaterial> electroPresets();

// Optical density added by charge density q (C/cm^2): OD = CE * q.
double electroOpticalDensity(const ElectroMaterial& m,
                             double chargeDensityCPerCm2);
// Transmittance after injecting charge: T_bleached * 10^-OD.
double electroTransmittance(const ElectroMaterial& m,
                            double chargeDensityCPerCm2);
// Charge density needed for a target transmittance (<= bleached);
// +inf for target <= 0, 0 if target >= bleached.
double chargeForTransmittance(const ElectroMaterial& m, double targetT);
// Coloured fraction 0..1 implied by the optical density, saturating:
// fraction = 1 - 10^-OD.
double electroFraction(const ElectroMaterial& m,
                       double chargeDensityCPerCm2);
Srgb electroColor(const ElectroMaterial& m, double chargeDensityCPerCm2);
// Switching energy per area (J/cm^2) = driveVoltage * chargeDensity.
double electroSwitchingEnergyJPerCm2(const ElectroMaterial& m,
                                     double chargeDensityCPerCm2);
// Voltage-driven fraction (logistic around a threshold voltage, for
// quick previews where charge bookkeeping is overkill).
double electroFractionForVoltage(double voltage, double thresholdV,
                                 double widthV);

std::string explainResponsive(const ThermoMaterial& m);
std::string explainPhoto(const PhotoMaterial& m, double uvIndex);
std::string explainElectro(const ElectroMaterial& m,
                           double chargeDensityCPerCm2);

} // namespace lumen::color14

#pragma once
// LUMEN color13 — flame & pyrotechnic colour planning: blackbody flame
// colour vs temperature, metal-salt colourant emission presets
// (strontium red, barium green, copper blue, sodium yellow...), soot
// continuum washout of a colourant, and deterministic flame flicker.
// Colour planning for virtual looks / LED flame simulation ONLY: no
// compositions, quantities or construction information, and no physical
// output. Gas-discharge line sources live in color11; this is combustion
// colour. Presets are original planning approximations.
#include "lumen/color/color.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lumen::color13 {

using color::LinearRgb;
using color::Srgb;

// Planckian-locus preview colour for a flame temperature (Kim et al. xy
// approximation, 1667..25000 K clamped), normalised to full brightness.
// ~1400 K candle orange, ~1900 K wood flame, ~3000 K magnesium white.
Srgb flameColorForTemperature(double kelvin);
// Inverse by bisection on the green/red ratio over 1200..6000 K;
// nullopt for near-black or non-flame-like (green/blue dominant) input.
std::optional<double> temperatureForFlameColor(const Srgb& color);

enum class FlameKind { Candle, OilLamp, WoodFire, GasBlue, Magnesium, SodiumFlare };
const char* flameKindName(FlameKind kind);
struct FlamePreset {
    FlameKind kind;
    double temperatureK = 1400;
    double flickerDepth = 0.1;  // relative luminance modulation 0..1
    double flickerRateHz = 10;  // dominant flicker frequency
    Srgb color{};               // preview at nominal temperature
};
FlamePreset flamePreset(FlameKind kind);
std::vector<FlameKind> allFlameKinds();

// ---------------------------------------------------------- colourants
struct Colourant {
    std::string name;       // e.g. "strontium-red"
    std::string emitter;    // emitting species, e.g. "SrCl/SrOH bands"
    double dominantNm = 606;
    Srgb color{};           // saturated preview colour
    double purity = 0.8;    // excitation purity 0..1, planning value
};
std::vector<Colourant> colourants();
std::optional<Colourant> colourantByName(const std::string& name);
// Colourant light washed out by a soot/blackbody continuum: mixes the
// colourant colour toward the continuum colour in linear light.
// continuumFraction 0 = pure colourant, 1 = plain flame.
Srgb colourantWithContinuum(const Colourant& c, double continuumFraction,
                            double continuumKelvin = 1800);
// CIEDE2000 lost to washout vs the pure colourant (>= 0, grows with the
// continuum fraction).
double washoutDeltaE(const Colourant& c, double continuumFraction,
                     double continuumKelvin = 1800);
// Continuum fraction at which washout reaches a target delta-E
// (bisection; clamps to [0,1] when unreachable).
double continuumForWashout(const Colourant& c, double targetDeltaE,
                           double continuumKelvin = 1800);
// Blend two colourants (linear light, weight = share of b). Note the
// classic trap this exposes: red + green colourants mix toward yellow-
// white, not toward a saturated secondary.
Srgb blendColourants(const Colourant& a, const Colourant& b, double weightB);

// -------------------------------------------------------------- flicker
// Deterministic flame luminance factor around 1.0 at time t (sum of
// incommensurate sines scaled by the preset depth; same t -> same value,
// so cues are reproducible). Clamped to [0.2, 1.8].
double flameFlickerFactor(FlameKind kind, double timeSec);
// Flickering preview colour: preset colour scaled in linear light.
Srgb flameColorAt(FlameKind kind, double timeSec);
// Mean |factor-1| over a window — a flicker-strength measure that grows
// with depth (candle << wood fire).
double flickerStrength(FlameKind kind, double windowSec = 2.0);

std::string explainFlame(FlameKind kind);
std::string explainColourant(const Colourant& c, double continuumFraction);

} // namespace lumen::color13

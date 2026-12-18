#pragma once
// LUMEN color15 — scenic food colour: Maillard browning and
// caramelisation kinetics (Arrhenius-scaled, parametric), fruit
// ripeness colour stages with a Q10 ripening clock, and chlorophyll
// blanching (bright green -> olive). Virtual/parametric prop-food
// planning only: not calibrated, not photometry, and NOT food-safety
// guidance.
#include "lumen/color/color.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lumen::color15 {

using color::LinearRgb;
using color::Srgb;

// Arrhenius rate relative to 180 C for a nominal activation energy:
// rate(180) = 1, roughly doubling every ~15-20 C in the cooking range.
double browningRate(double tempC);
// Maillard degree 0..1: 1 - exp(-rate * minutes * sqrt(sugar*protein)
// scaled so 10 min at 180 C with sugar = protein = 1 is well browned).
// Needs both sugar and protein: either at 0 gives degree 0.
double maillardDegree(double minutes, double tempC, double sugar01,
                      double protein01);
// Caramelisation degree 0..1: sugar only, but only above ~150 C
// (smooth logistic gate), then exponential in time.
double caramelDegree(double minutes, double tempC, double sugar01);
// Three-stop colour for a browning degree: pale -> golden -> dark.
Srgb browningColor(double degree);
// Inverse: minutes to reach a Maillard degree at this temperature;
// +inf if unreachable (degree >= 1, or no sugar/protein).
double minutesForMaillard(double degree, double tempC, double sugar01,
                          double protein01);
// Inverse: temperature (bisection 20..320 C) to reach a degree in the
// given minutes; +inf if even 320 C is not enough, 20 if already there.
double tempForMaillard(double degree, double minutes, double sugar01,
                       double protein01);

struct FruitPreset {
    const char* name;
    Srgb unripe;
    Srgb ripe;
    Srgb overripe;
    double daysToRipenAt20C; // unripe -> ripe at 20 C
};
std::vector<FruitPreset> fruitPresets();
std::optional<FruitPreset> fruitByName(const std::string& name);
// Colour along unripe (0) -> ripe (0.5) -> overripe (1), linear light.
Srgb ripenessColor(const FruitPreset& fruit, double ripeness01);
// Ripeness whose colour best matches an observed colour (search over
// 0..1) with the residual deltaE reported honestly.
struct RipenessEstimate {
    double ripeness01 = 0;
    double deltaE = 0;
};
RipenessEstimate estimateRipeness(const FruitPreset& fruit,
                                  const Srgb& observed);
// Q10 clock: ripening rate doubles per +10 C. Days from unripe to ripe
// at a storage temperature; cold storage stretches it, warm shortens it.
double daysToRipen(const FruitPreset& fruit, double storageTempC);
// Ripeness reached after `days` at a storage temperature (0.5 = ripe,
// capped at 1 = fully overripe).
double ripenessAfterDays(const FruitPreset& fruit, double days,
                         double storageTempC);

// Chlorophyll retention 0..1 when blanching: exp(-k(T) * minutes),
// k doubling per +12 C above 60 C and negligible below it.
double chlorophyllRetention(double minutes, double tempC);
// Blanched-green colour: bright green at retention 1, olive at 0.
Srgb blanchedColor(double retention01);
// Minutes to fall to a retention target; +inf if the water is too cool
// to get there in the model, 0 for target >= 1.
double minutesForRetention(double retention01, double tempC);

std::string explainFruit(const FruitPreset& fruit);

} // namespace lumen::color15

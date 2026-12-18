#pragma once
// LUMEN color15 — stained-glass window colour: cathedral vs opalescent
// glass over a parametric backlight, lead-came coverage geometry,
// area-weighted window average/variance, grisaille paint, relative
// backlight scaling and a time-of-day backlight sweep. Virtual /
// parametric scenic planning only: relative units, not calibrated,
// not photometry (no lux/lumen claims anywhere).
#include "lumen/color/color.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lumen::color15 {

using color::LinearRgb;
using color::Srgb;

struct GlassPreset {
    const char* name;
    Srgb tint;          // transmittance colour at the reference thickness
    double diffusion01; // 0 clear cathedral .. 1 milky opalescent
};
std::vector<GlassPreset> glassPresets();
std::optional<GlassPreset> glassByName(const std::string& name);

// Colour of one pane lit from behind: backlight (linear) multiplied by
// tint^(thickness / 3 mm reference); diffusion mixes the result toward
// the backlight colour itself (milky scatter washes the tint out) and
// loses a little light.
Srgb paneColor(const GlassPreset& glass, const Srgb& backlight,
               double thicknessMm = 3.0);
// Relative backlight scale needed for this pane to reach a target
// relative luminance (0..1 scale of the unscaled pane): target /
// current. +inf if the pane is black (no finite backlight helps).
double backlightScaleForLuminance(const GlassPreset& glass,
                                  const Srgb& backlight, double thicknessMm,
                                  double targetLuminance);

// Fraction of a window's area covered by lead came: a cols x rows grid
// of panes in a widthMm x heightMm window with came of `cameWidthMm`
// (border included, intersections counted once). 0..1.
double leadCoverage(double widthMm, double heightMm, int cols, int rows,
                    double cameWidthMm);

struct GlassPanel {
    GlassPreset glass;
    double areaFraction; // normalised internally; <= 0 ignored
    double thicknessMm = 3.0;
};
// Area-weighted average window colour (linear light), then mixed
// toward the lead colour by leadCoverage01. Empty input returns the
// lead colour.
Srgb windowAverageColor(const std::vector<GlassPanel>& panels,
                        const Srgb& backlight, double leadCoverage01,
                        const Srgb& leadColor = {0.16, 0.16, 0.18});
// Area-weighted mean CIEDE2000 of the panes from their average: how
// varied the window reads (0 for a single pane / empty).
double windowVarianceDeltaE(const std::vector<GlassPanel>& panels,
                            const Srgb& backlight);

// Grisaille (painted detail fired onto the glass): mixes the pane
// colour toward a sepia-brown paint by coverage.
Srgb grisailleColor(const Srgb& pane, double paintCoverage01);

// Parametric daylight backlight colour by hour (0..24, wraps):
// night blue -> dawn amber -> noon near-white -> dusk amber -> night.
Srgb daylightBacklight(double hourOfDay);
// Relative daylight strength 0..1 by hour (0 at night, 1 at noon),
// a raised-cosine over 6:00-18:00.
double daylightStrength(double hourOfDay);

struct GlassMatch {
    GlassPreset glass;
    double deltaE = 0;
    double runnerUpDeltaE = 0;
};
// Nearest preset pane colour under a white backlight at 3 mm.
GlassMatch nearestGlass(const Srgb& color);

std::string explainGlass(const GlassPreset& glass);

} // namespace lumen::color15

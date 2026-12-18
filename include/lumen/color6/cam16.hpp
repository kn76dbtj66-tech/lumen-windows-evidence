#pragma once
// LUMEN color6 — CAM16 colour-appearance model (Li et al. 2017, the
// CIECAM02 successor): forward XYZ -> J/C/h/Q/M/s/H correlates, inverse,
// CAM16-UCS/LCD/SCD uniform spaces and differences, viewing-condition
// presets and corresponding-colour prediction between two viewing setups.
// XYZ inputs use LUMEN's Y(white)=1 convention (scaled to Y=100 internally).
// Preview/appearance work only; demo mode, no physical output.
#include "lumen/color/color.hpp"

#include <optional>
#include <string>

namespace lumen::color6 {

using color::Srgb;
using color::Xyz;

enum class Surround6 { Average, Dim, Dark };
const char* surround6Name(Surround6 s);
std::optional<Surround6> surround6FromName(const std::string& name);

struct ViewingConditions {
    Xyz white{0.95047, 1.0, 1.08883};   // adopted white, Y = 1
    double adaptingLuminance = 64.0;    // La, cd/m^2 (> 0)
    double backgroundY = 20.0;          // Yb, relative 0..100 (grey ~20)
    Surround6 surround = Surround6::Average;
    std::optional<double> degreeOfAdaptation; // override D, 0..1
    [[nodiscard]] bool isValid() const;
    // Surround factors F (adaptation), c (lightness exponent), Nc (chroma).
    [[nodiscard]] double factorF() const;
    [[nodiscard]] double factorC() const;
    [[nodiscard]] double factorNc() const;
    [[nodiscard]] double degreeD() const;  // resolved, clamped 0..1
    [[nodiscard]] double luminanceFactorFL() const;
};

// Presets: bright stage wash, dim house, dark theatre, sRGB reference
// (La ~ 64 cd/m^2, dim surround), daylight exterior.
ViewingConditions vcStageBright();
ViewingConditions vcHouseDim();
ViewingConditions vcTheatreDark();
ViewingConditions vcSrgbReference();
ViewingConditions vcDaylight();

struct Cam16 {
    double j = 0;        // lightness 0..~100
    double c = 0;        // chroma
    double hDeg = 0;     // hue angle [0,360)
    double q = 0;        // brightness
    double m = 0;        // colourfulness
    double s = 0;        // saturation
    double hueQuadrature = 0; // H, 0..400 (unique hues R/Y/G/B at 0/100/200/300)
    bool valid = false;
};

// Forward model. Invalid viewing conditions / non-finite XYZ -> valid=false.
// Negative XYZ components are handled sign-preservingly (no NaNs).
Cam16 xyzToCam16(const Xyz& xyz, const ViewingConditions& vc);
Cam16 srgbToCam16(const Srgb& c, const ViewingConditions& vc);

// Inverse from J/C/h (q/m/s/H ignored). J<0 or C<0 -> nullopt.
std::optional<Xyz> cam16JchToXyz(double j, double c, double hDeg,
                                 const ViewingConditions& vc);
std::optional<Xyz> cam16ToXyz(const Cam16& cam, const ViewingConditions& vc);
// Inverse specified by Q/M/h or J/s/h instead of J/C/h.
std::optional<Xyz> cam16QmhToXyz(double q, double m, double hDeg,
                                 const ViewingConditions& vc);
std::optional<Xyz> cam16JshToXyz(double j, double s, double hDeg,
                                 const ViewingConditions& vc);

// Hue quadrature H (0..400) and its inverse, plus the nearest unique hue.
double hueQuadratureFromHue(double hDeg);
double hueFromQuadrature(double quadrature);
const char* nearestUniqueHueName(double hDeg); // "red"/"yellow"/"green"/"blue"

// Corresponding colour: same J/C/h appearance under `to` as `xyz` has
// under `from`. Identity (within rounding) when from == to.
std::optional<Xyz> correspondingColor(const Xyz& xyz,
                                      const ViewingConditions& from,
                                      const ViewingConditions& to);
Srgb correspondingSrgb(const Srgb& c, const ViewingConditions& from,
                       const ViewingConditions& to); // clamped preview

// ------------------------------------------------------- uniform spaces
enum class Cam16Space { Ucs, Lcd, Scd }; // general / large / small diffs
const char* cam16SpaceName(Cam16Space s);
struct Cam16Ucs { double j = 0, a = 0, b = 0; }; // J', a', b'
Cam16Ucs cam16ToUcs(const Cam16& cam, Cam16Space space = Cam16Space::Ucs);
Cam16Ucs xyzToCam16Ucs(const Xyz& xyz, const ViewingConditions& vc,
                       Cam16Space space = Cam16Space::Ucs);
// Euclidean difference in the uniform space (KL-weighted J' term).
double deltaECam16(const Xyz& a, const Xyz& b, const ViewingConditions& vc,
                   Cam16Space space = Cam16Space::Ucs);
double deltaECam16Srgb(const Srgb& a, const Srgb& b,
                       const ViewingConditions& vc,
                       Cam16Space space = Cam16Space::Ucs);

} // namespace lumen::color6

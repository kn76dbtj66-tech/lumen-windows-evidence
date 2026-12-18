#pragma once
// LUMEN color3 — extra colour spaces, HDR transfer functions, tone mapping
// and simple appearance adjustments. Builds on lumen::color / color2.
// Demo mode only.
#include "lumen/color/color.hpp"

namespace lumen::color3 {

using color::LinearRgb;
using color::Srgb;
using color::WhitePoint;
using color::Xyz;

// ------------------------------------------------------------ CIE L*u*v*
struct Luv { double l = 0, u = 0, v = 0; };
struct LchUv { double l = 0, c = 0, hDeg = 0; };
Luv xyzToLuv(const Xyz& xyz, WhitePoint wp = WhitePoint::D65);
Xyz luvToXyz(const Luv& luv, WhitePoint wp = WhitePoint::D65);
LchUv luvToLchUv(const Luv& luv);
Luv lchUvToLuv(const LchUv& lch);
double deltaEuv(const Luv& a, const Luv& b); // CIE76 in Luv

// ------------------------------------------------------------ HWB
struct Hwb { double hDeg = 0, w = 0, b = 0; }; // CSS Color 4 HWB
Hwb srgbToHwb(const Srgb& c);
Srgb hwbToSrgb(const Hwb& hwb);

// ------------------------------------------------------------ YCbCr / YIQ
enum class LumaStandard { Bt601, Bt709, Bt2020 };
struct YCbCr { double y = 0, cb = 0, cr = 0; }; // full range, cb/cr centred 0
YCbCr srgbToYCbCr(const Srgb& c, LumaStandard std = LumaStandard::Bt709);
Srgb yCbCrToSrgb(const YCbCr& ycc, LumaStandard std = LumaStandard::Bt709);
// Limited (studio) range 8-bit encoding, as on video outputs.
struct YCbCr8 { int y = 16, cb = 128, cr = 128; };
YCbCr8 srgbToYCbCr8Limited(const Srgb& c, LumaStandard std = LumaStandard::Bt709);
Srgb yCbCr8LimitedToSrgb(const YCbCr8& v, LumaStandard std = LumaStandard::Bt709);

// ------------------------------------------------- HDR transfer functions
// SMPTE ST 2084 (PQ): linear 0..1 == 0..10000 cd/m2.
double pqEncode(double linear01);
double pqDecode(double pq01);
// ARIB STD-B67 (HLG) OETF/EOTF pair for a single channel, scene-linear 0..1.
double hlgEncode(double linear01);
double hlgDecode(double hlg01);
// ICtCp (BT.2100) from linear Rec.2020 RGB, PQ-encoded components.
struct ICtCp { double i = 0, ct = 0, cp = 0; };
ICtCp linearRec2020ToICtCp(const LinearRgb& lin);
LinearRgb iCtCpToLinearRec2020(const ICtCp& v);
// Delta E in ICtCp (Euclidean * 720, the BT.2124 scaling).
double deltaEItp(const ICtCp& a, const ICtCp& b);

// ------------------------------------------------------------ tone mapping
enum class ToneMap { None, Reinhard, ReinhardExtended, AcesApprox, Filmic, Exponential };
const char* toneMapName(ToneMap t);
// Per-channel tone map of linear HDR RGB; exposure in stops applied first.
LinearRgb toneMap(const LinearRgb& hdr, ToneMap t, double exposureStops = 0.0,
                  double whitePoint = 4.0);
Srgb toneMapToSrgb(const LinearRgb& hdr, ToneMap t, double exposureStops = 0.0,
                   double whitePoint = 4.0);
// Luminance-preserving variant (scales RGB by mapped/orig luminance).
LinearRgb toneMapLuminance(const LinearRgb& hdr, ToneMap t, double exposureStops = 0.0,
                           double whitePoint = 4.0);

// ------------------------------------------------------- appearance tweaks
// Helmholtz-Kohlrausch: saturated colours look brighter. Returns the
// perceived-brightness multiplier (>= 1) for an sRGB colour; documented
// heuristic from LCh chroma/hue, for preview/dimmer compensation only.
double helmholtzKohlrauschFactor(const Srgb& c);
// Dimmer level that makes `c` read as bright as `reference` (same level),
// compensating the HK effect. Result clamped 0..1.
double hkCompensatedLevel(const Srgb& c, const Srgb& reference, double level01);
// Hunt effect heuristic: perceived colourfulness grows with luminance.
// Returns chroma scale to apply in OKLCh when moving from ref to actual
// luminance (both relative 0..1). 1.0 when equal.
double huntChromaScale(double luminance, double referenceLuminance = 0.5);
// Simultaneous-contrast preview: colour as it tends to read on a surround.
// Shifts OKLab away from the surround by `strength` (0..1, default subtle).
Srgb simultaneousContrastPreview(const Srgb& c, const Srgb& surround, double strength = 0.12);
// Chromatic-aberration-free "glow" estimate: bloom colour of a bright source
// (desaturated toward white as intensity rises past 1).
Srgb bloomColor(const Srgb& c, double intensity);

} // namespace lumen::color3

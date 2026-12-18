#pragma once
// LUMEN color6 — ICC profile depth: build matrix/TRC display profiles
// (v4.3, D50 PCS, Bradford-adapted primaries, chromatic-adaptation tag),
// parse/validate arbitrary profile bytes, extract primaries/white/TRCs,
// convert device RGB <-> XYZ through a parsed profile, profile-ID (MD5)
// computation. Pure byte manipulation; no OS colour management is touched.
#include "lumen/color/color.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::color6 {

using color::LinearRgb;
using color::RgbSpace;
using color::Xy;
using color::Xyz;

enum class RenderingIntent6 { Perceptual, RelativeColorimetric, Saturation,
                              AbsoluteColorimetric };
const char* renderingIntent6Name(RenderingIntent6 i);
std::optional<RenderingIntent6> renderingIntent6FromName(const std::string& n);

enum class TrcKind { Gamma, SrgbParametric, Identity, Table };
struct TrcSpec {
    TrcKind kind = TrcKind::SrgbParametric;
    double gamma = 2.2;                 // for Gamma
    std::vector<double> table;          // for Table, device->linear samples
    // Device value 0..1 -> linear 0..1 (the direction stored in a profile).
    [[nodiscard]] double decode(double device) const;
    [[nodiscard]] double encode(double linear) const; // inverse (bisection)
};

struct IccBuildOptions {
    std::string description = "LUMEN display";
    std::string copyright = "LUMEN (original profile)";
    RenderingIntent6 intent = RenderingIntent6::RelativeColorimetric;
    TrcSpec trc{};                       // same TRC for R/G/B
    bool includeBlackPoint = true;
    // Deterministic creation timestamp (UTC) so builds are reproducible.
    int year = 2026, month = 1, day = 1, hour = 0, minute = 0, second = 0;
};

// Build a display-class ('mntr') RGB matrix profile for a working space.
std::vector<std::uint8_t> buildIccProfile(const RgbSpace& space,
                                          const IccBuildOptions& opts = {});
// Convenience presets.
std::vector<std::uint8_t> iccProfileSrgb();
std::vector<std::uint8_t> iccProfileDisplayP3();
std::vector<std::uint8_t> iccProfileRec2020();
std::vector<std::uint8_t> iccProfileAdobeRgb();

// --------------------------------------------------------------- parsing
struct IccTagInfo {
    std::string signature; // 4 chars
    std::uint32_t offset = 0, size = 0;
    std::string typeSignature;
};
struct IccProfileInfo {
    bool valid = false;
    std::uint32_t declaredSize = 0;
    std::string version;          // e.g. "4.3.0"
    std::string deviceClass;      // e.g. "mntr"
    std::string colorSpace;       // e.g. "RGB "
    std::string pcs;              // e.g. "XYZ "
    RenderingIntent6 intent = RenderingIntent6::RelativeColorimetric;
    std::string description;
    std::string copyright;
    Xyz mediaWhite{};             // wtpt (PCS, normally D50)
    std::optional<Xyz> blackPoint;
    std::optional<Xyz> redPrimary, greenPrimary, bluePrimary; // PCS XYZ
    std::optional<TrcSpec> redTrc, greenTrc, blueTrc;
    std::vector<IccTagInfo> tags;
    std::array<std::uint8_t, 16> profileId{};
    bool profileIdIsZero = true;
    std::vector<std::string> issues; // validation findings (empty = clean)
    [[nodiscard]] bool hasTag(const std::string& sig) const;
};
IccProfileInfo parseIccProfile(const std::vector<std::uint8_t>& bytes);

// ICC profile ID: MD5 of the profile with flags (bytes 44..47), rendering
// intent (64..67) and profile ID (84..99) zeroed, per ICC.1.
std::array<std::uint8_t, 16> iccProfileId(const std::vector<std::uint8_t>& bytes);
std::string iccProfileIdHex(const std::vector<std::uint8_t>& bytes);
// Recompute and stamp the profile ID in place; false if too small.
bool stampIccProfileId(std::vector<std::uint8_t>& bytes);

// Convert through a parsed matrix profile. rgbToXyz returns PCS (D50)
// XYZ; xyzToRgb expects PCS XYZ and may leave 0..1 (gamut check by caller).
std::optional<Xyz> iccRgbToXyz(const IccProfileInfo& info,
                               const std::array<double, 3>& deviceRgb);
std::optional<std::array<double, 3>> iccXyzToRgb(const IccProfileInfo& info,
                                                 const Xyz& pcsXyz);
// Recover the original (un-adapted) primaries/white chromaticities when a
// chromatic-adaptation tag is present; falls back to PCS values.
std::optional<RgbSpace> iccToRgbSpace(const IccProfileInfo& info,
                                      const std::vector<std::uint8_t>& bytes);

} // namespace lumen::color6

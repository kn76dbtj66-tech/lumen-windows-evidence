#pragma once
// LUMEN color3 — mapping colours onto fixture channel layouts (virtual
// channel values only; demo mode, nothing is transmitted). Covers the
// layouts a console meets in the wild: RGB/RGBW/RGBAW/RGBAWC dimmer+colour,
// CMY+CTO, colour-wheel slots, hue/sat, xy and kelvin channels, 8/16-bit.
#include "lumen/color/color.hpp"
#include "lumen/color/mixing.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::color3 {

using color::EmitterSet;
using color::Srgb;
using color::Xy;

enum class ChannelRole {
    Dimmer, DimmerFine, Red, Green, Blue, White, Amber, Cyan, Lime, Uv,
    CyanFlag, MagentaFlag, YellowFlag, Cto, Ctb, ColorWheel, Hue, Saturation,
    XChromaticity, YChromaticity, Kelvin, Strobe, Other,
};
const char* channelRoleName(ChannelRole r);
std::optional<ChannelRole> channelRoleFromName(const std::string& name); // aliases ok

struct ChannelDef {
    ChannelRole role = ChannelRole::Other;
    std::string name;
    int bits = 8;              // 8 or 16 (16 occupies this + next slot as fine)
    double defaultValue01 = 0; // home value
};

struct FixtureLayout {
    std::string name;
    std::vector<ChannelDef> channels;
    [[nodiscard]] int footprint() const { return static_cast<int>(channels.size()); }
    [[nodiscard]] int indexOf(ChannelRole r) const; // -1 if absent
    [[nodiscard]] bool has(ChannelRole r) const { return indexOf(r) >= 0; }
};
// Standard layouts (original generic definitions).
FixtureLayout layoutRgb();
FixtureLayout layoutRgbw();
FixtureLayout layoutRgbaw();
FixtureLayout layoutRgbawc();
FixtureLayout layoutDimmerRgb16();   // dimmer + RGB 16-bit
FixtureLayout layoutCmyCto();        // dimmer + CMY + CTO
FixtureLayout layoutColorWheel();    // dimmer + wheel
FixtureLayout layoutHueSat();        // dimmer + hue + saturation
FixtureLayout layoutXy();            // dimmer + x + y chromaticity
FixtureLayout layoutKelvin();        // dimmer + kelvin channel
std::vector<FixtureLayout> standardLayouts();
std::optional<FixtureLayout> layoutByName(const std::string& name);

// What the operator asked for; encoder fills whatever the layout supports.
struct ColorRequest {
    Srgb color{1, 1, 1};
    double intensity = 1.0;       // master 0..1
    double kelvin = 0;            // >0: white request at this CCT (overrides color)
    bool useKelvin = false;
    // Emitter set for RGBW(AWC) solving; empty -> default per layout.
    EmitterSet emitters;
    bool hasEmitters = false;
    color::WhiteStrategy whiteStrategy = color::WhiteStrategy::BalancedWhite;
};

struct EncodeResult {
    std::vector<std::uint8_t> values; // one byte per channel slot
    double achievedDeltaE = 0;        // colour error of the encoded result
    bool approximated = false;        // layout cannot express the request exactly
    std::string note;                 // e.g. "nearest wheel slot 4"
};
// Encode into a fresh frame of layout.footprint() bytes (defaults applied).
EncodeResult encodeColor(const FixtureLayout& layout, const ColorRequest& req);
// Encode into an existing frame at `offset` (patch position); false if it
// does not fit. Other slots untouched.
bool encodeColorInto(std::vector<std::uint8_t>& frame, std::size_t offset,
                     const FixtureLayout& layout, const ColorRequest& req,
                     EncodeResult* report = nullptr);

// Decode a frame slice back to an approximate colour+intensity (for
// programmer feedback / "what is this fixture doing" views).
struct DecodedColor {
    Srgb color{0, 0, 0};
    double intensity = 0;
    double kelvin = 0; // estimated CCT of the colour, 0 if black
    bool valid = false;
};
DecodedColor decodeColor(const FixtureLayout& layout, const std::uint8_t* values,
                         std::size_t count);

// --------------------------------------------------------- colour wheel
struct WheelSlot { std::string name; Srgb color; double center01 = 0; };
std::vector<WheelSlot> standardColorWheel(); // open + 11 colours, original set
// Nearest slot for a colour (CIEDE2000); returns slot index.
std::size_t nearestWheelSlot(const std::vector<WheelSlot>& wheel, const Srgb& c,
                             double* deltaEOut = nullptr);
// Wheel channel value for a slot, with optional split-colour position
// (fraction toward the next slot, for fixtures that allow half positions).
std::uint8_t wheelChannelValue(const std::vector<WheelSlot>& wheel, std::size_t slot,
                               double splitTowardNext = 0.0);

// Kelvin channel mapping: linear in mired between fixture min/max kelvin
// (channel 0 = warmest or coolest per `zeroIsWarm`).
std::uint8_t kelvinChannelValue(double kelvin, double minKelvin = 2700,
                                double maxKelvin = 6500, bool zeroIsWarm = true);
double kelvinFromChannel(std::uint8_t v, double minKelvin = 2700,
                         double maxKelvin = 6500, bool zeroIsWarm = true);
// CTO channel value to shift a source from->to kelvin (0..255, 0 = open).
std::uint8_t ctoChannelValue(double fromKelvin, double toKelvin);
// xy chromaticity channels: x,y mapped 0..0.8 -> 0..255 (common convention).
std::uint8_t xyChannelValue(double xyCoord);
double xyFromChannel(std::uint8_t v);

} // namespace lumen::color3

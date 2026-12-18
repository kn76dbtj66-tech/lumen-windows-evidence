#pragma once
// LUMEN universal fixture model.
//
// One normalized representation for every fixture definition, whatever its
// source format (Open Fixture Library JSON today; other importers can target
// the same model). Channel *functions* carry the DMX semantics (ranges,
// colours, angles, speeds); *attributes* are the canonical console-level
// names (Dimmer, Pan, ColorAdd_R, ...) derived from those functions, which
// is what patching, programming, Finder and Matching reason about.
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "lumen/fixtures/json.hpp"

namespace lumen::fixtures {

// ---------------------------------------------------------------- provenance
struct Provenance {
    std::string source;    // e.g. "Open Fixture Library", "LUMEN originals", "user"
    std::string license;   // e.g. "CC0-1.0", "MIT"; empty = unknown
    std::string revision;  // definition revision, free-form
    std::vector<std::string> authors;
    std::string created;   // ISO date as given by the source
    std::string modified;  // ISO date as given by the source
    bool original = false; // authored for LUMEN, not copied from a vendor library
};

// ------------------------------------------------------------------ physical
struct Physical {
    std::optional<std::array<double, 3>> dimensionsMm; // width, height, depth
    std::optional<double> weightKg;
    std::optional<double> powerW;
    std::string dmxConnector; // "3-pin", "5-pin", "3-pin and 5-pin", ...
    std::string bulbType;     // "LED", "discharge", ...
    std::optional<double> colorTemperatureK;
    std::optional<double> lumens;
    std::string lensName;
    std::optional<double> lensDegreesMin;
    std::optional<double> lensDegreesMax;
};

// ------------------------------------------------------------- geometry/optics
// Derived from capability data where the source provides it (Pan/Tilt angle
// ranges, BeamAngle/Zoom ranges, lens data); absent values stay absent --
// unknown is never silently replaced by a plausible default.
struct Optics {
    std::optional<double> panRangeDeg;
    std::optional<double> tiltRangeDeg;
    std::optional<double> beamAngleMinDeg;
    std::optional<double> beamAngleMaxDeg;
    bool hasZoom = false;
    bool hasFocus = false;
    bool hasIris = false;
    bool hasFrost = false;
    bool hasPrism = false;
    bool hasGoboWheel = false;
    bool hasColorWheel = false;
    bool hasShutter = false;
    bool hasStrobe = false;
};

// -------------------------------------------------------------- channel model
// One DMX range of a channel with one meaning (OFL "capability"). A channel
// with several capabilities is a set of channel functions / channel sets.
struct ChannelFunction {
    std::string type;                    // OFL capability type, e.g. "ColorIntensity"
    std::array<int, 2> dmxRange{0, 255}; // inclusive, 8-bit domain of the coarse channel
    std::string color;                   // for ColorIntensity: Red/Green/Blue/White/...
    std::string wheel;                   // wheel name for WheelSlot etc.
    std::optional<int> slotNumber;
    std::optional<double> angleStartDeg;
    std::optional<double> angleEndDeg;
    std::optional<double> speedStartHz;
    std::optional<double> speedEndHz;
    std::optional<double> brightnessStartPct;
    std::optional<double> brightnessEndPct;
    std::optional<double> colorTemperatureStartK;
    std::optional<double> colorTemperatureEndK;
    std::optional<double> distanceStartM;
    std::optional<double> distanceEndM;
    bool shutterOpen = false;   // ShutterStrobe with shutterEffect "Open"
    bool shutterClosed = false; // ShutterStrobe with shutterEffect "Closed"
    std::string comment;
    // Any source fields we do not model explicitly, kept verbatim so nothing
    // is lost on round-trip (key -> JSON text of the value).
    std::map<std::string, std::string> extra;
};

struct Channel {
    std::string key;       // definition key, e.g. "Pan", "Red 3", "Pan fine"
    std::string attribute; // canonical attribute, e.g. "Pan", "ColorAdd_R"
    std::vector<ChannelFunction> functions;
    std::vector<std::string> fineChannelAliases; // keys of this channel's fine channels
    std::string fineOf;                          // coarse key if this is a fine channel
    int resolutionBits = 8;                      // 8, 16 (coarse+1 fine), 24, ...
    std::optional<int> defaultValue;             // 0-255 (coarse domain)
    std::optional<int> highlightValue;
    bool invert = false;
    bool constant = false;
    std::optional<std::string> pixelKey; // set for matrix/pixel channels
    std::string comment;

    bool isFine() const { return !fineOf.empty(); }
    // Primary (first / widest) function type, "" when the channel has none.
    std::string primaryFunctionType() const;
};

struct Mode {
    std::string name;
    std::string shortName;
    // Resolved channel keys in DMX order; nullopt = empty/unused slot.
    std::vector<std::optional<std::string>> channels;
    int footprint() const { return static_cast<int>(channels.size()); }
};

// --------------------------------------------------------------- pixel matrix
struct PixelMatrix {
    std::array<int, 3> pixelCount{0, 0, 0}; // x, y, z
    std::vector<std::string> pixelKeys;     // e.g. ["1","2",...] or ["A","B"]
    std::map<std::string, std::vector<std::string>> pixelGroups;
    int pixelTotal() const {
        const int x = pixelCount[0] > 0 ? pixelCount[0] : 1;
        const int y = pixelCount[1] > 0 ? pixelCount[1] : 1;
        const int z = pixelCount[2] > 0 ? pixelCount[2] : 1;
        return (pixelCount[0] || pixelCount[1] || pixelCount[2]) ? x * y * z : 0;
    }
};

struct Emitter {
    std::string id;
    std::string kind;  // "LED", "discharge", "halogen", "laser", ...
    std::string color; // dominant colour if single-colour, else ""
    std::optional<std::string> pixelKey;
    std::optional<double> beamAngleDeg;
    std::optional<double> lumens;
};

// ------------------------------------------------------------ the definition
struct FixtureDefinition {
    std::string manufacturer;
    std::string model;     // OFL "name"
    std::string shortName;
    std::vector<std::string> categories; // OFL categories, verbatim
    std::string comment;
    std::map<std::string, std::string> links; // manual/product/video/... -> URL
    Provenance provenance;
    Physical physical;
    Optics optics;
    std::optional<PixelMatrix> matrix;
    std::vector<Emitter> emitters;
    // All channels by key, including fine channels and expanded pixel
    // channels. std::map keeps a deterministic order.
    std::map<std::string, Channel> channels;
    std::vector<Mode> modes;
    // Template channels before pixel expansion (OFL templateChannels), kept
    // for provenance/inspection; modes reference the expanded channels.
    std::map<std::string, Channel> templateChannels;

    const Channel* channel(const std::string& key) const;
    const Mode* mode(const std::string& nameOrShortName) const;
    bool hasCategory(const std::string& category) const;
    bool isMovingHead() const;
    // Canonical attributes present in a mode (coarse channels only, in order,
    // duplicates kept: two red pixels are two ColorAdd_R entries).
    std::vector<std::string> modeAttributes(const Mode& mode) const;
    // Distinct canonical attributes across all modes (or one mode if given).
    std::vector<std::string> distinctAttributes(const Mode* onlyMode = nullptr) const;
    int minFootprint() const; // 0 when there are no modes
    int maxFootprint() const;
    std::string displayName() const; // "Manufacturer Model"
};

// Canonical console attribute for an OFL capability. Examples:
//   Intensity -> Dimmer, ColorIntensity/Red -> ColorAdd_R, Pan -> Pan,
//   ShutterStrobe -> Shutter, WheelSlot (gobo wheel) -> Gobo, ...
// Unknown types map to "Generic_<type>" so they stay distinguishable.
std::string attributeForFunction(const ChannelFunction& fn, const std::string& channelKey);

// Recompute derived data (optics flags/ranges, emitters) from channels,
// physical data and matrix. Importers call this after building a definition.
void deriveOpticsAndEmitters(FixtureDefinition& fixture);

// ------------------------------------------------------- universal JSON form
// LUMEN's own lossless JSON representation ("lumen-fixture/1"). Export is
// total: everything in the model is written; import reads it back.
json::Value toUniversalJson(const FixtureDefinition& fixture);
std::string exportUniversalJson(const FixtureDefinition& fixture, int indent = 2);

struct ImportResult {
    std::optional<FixtureDefinition> fixture;
    std::vector<std::string> errors;   // fatal: fixture is empty
    std::vector<std::string> warnings; // non-fatal oddities worth surfacing
    bool ok() const { return fixture.has_value(); }
};
ImportResult importUniversalJson(const std::string& text);

} // namespace lumen::fixtures

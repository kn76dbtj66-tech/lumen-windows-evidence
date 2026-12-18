#pragma once
// Lighting plot export model: hang positions + placed fixture symbols with
// unit/address/colour callouts, legend and a deterministic SVG rendering.
//
// stage3/print_plot draws generic stage items; this model is the lighting
// department view of the same rig: symbols are inferred from the fixture
// profile, callouts come from the patch + paperwork meta, and validation
// flags unplaced fixtures, duplicate/unknown placements and symbols drawn
// on top of each other. Plan coordinates in metres: x = stage right,
// y = upstage (drawn at the top, audience at the bottom).
#include "lumen/core/fixture.hpp"
#include "lumen/paper2/common.hpp"
#include "lumen/paperwork/paperwork.hpp"
#include <optional>
#include <string>
#include <vector>

namespace lumen::paper2 {

enum class SymbolKind {
    Conventional,  // dimmer-only profile
    LedWash,       // colour mixing, no movement
    MovingSpot,    // pan/tilt
    MovingWash,    // pan/tilt + wash in the profile name
    Strobe,        // STROBE attribute, no movement
    Blinder,       // name contains blinder/audience
    Laser,         // LASER attribute or name
    Effect,        // smoke/haze/fan style device
    Other
};
[[nodiscard]] const char* toString(SymbolKind k);
// Inference from profile attributes/name; unknown profile -> Other.
[[nodiscard]] SymbolKind inferSymbol(const core::FixtureProfile* profile,
                                     const std::string& modeName);

struct Placement {
    int fixtureId = 0;
    double xM = 0.0;          // plan position, metres
    double yM = 0.0;
    double heightM = 0.0;     // trim height (annotation only)
    double rotationDeg = 0.0; // symbol tick direction, 0 = toward audience
    std::string focusNote;
};

// A hang position drawn as a line (truss/bar/boom in plan view).
struct PlotPosition {
    std::string name;         // matches FixtureMeta::position
    double x1M = 0.0, y1M = 0.0, x2M = 0.0, y2M = 0.0;
    double heightM = 0.0;
    [[nodiscard]] double lengthM() const;
};

struct PlotFixture {
    int fixtureId = 0;
    std::string name;
    std::string type;         // manufacturer + profile name
    std::string mode;
    int universe = 1;
    int address = 1;
    int footprint = 0;        // 0 = unknown profile/mode
    std::string position;
    std::string unit;
    std::string color;
    std::string purpose;
    SymbolKind symbol = SymbolKind::Other;
    std::optional<Placement> placement;
    [[nodiscard]] bool placed() const { return placement.has_value(); }
    // Callout under the symbol, e.g. "2.001 · L201" (parts omitted when empty).
    [[nodiscard]] std::string callout(bool showAddress, bool showColor) const;
};

struct LegendEntry {
    SymbolKind symbol = SymbolKind::Other;
    std::string type;
    int count = 0;
    int placed = 0;
};

struct PlotOptions {
    DocumentHeader header;
    bool showAddress = true;
    bool showColor = true;
    bool showUnit = true;          // unit number inside the symbol (else fixture id)
    double symbolRadiusM = 0.22;
    double overlapWarnM = 0.30;    // placed symbols closer than this warn
    double marginM = 1.0;          // world margin around bounds in the SVG
    bool warnUnplaced = true;
};

struct PlotBounds {
    double minX = 0.0, minY = 0.0, maxX = 0.0, maxY = 0.0;
    bool empty = true;
    [[nodiscard]] double widthM() const { return empty ? 0.0 : maxX - minX; }
    [[nodiscard]] double heightM() const { return empty ? 0.0 : maxY - minY; }
};

struct LightingPlot {
    DocumentHeader header;
    PlotOptions options;
    std::vector<PlotFixture> fixtures;   // sorted by position, unit, fixture id
    std::vector<PlotPosition> positions;
    std::vector<LegendEntry> legend;     // by symbol, then type
    std::vector<Issue> issues;
    PlotBounds bounds;                   // placed fixtures + position lines
    int placedCount = 0;
    int unplacedCount = 0;

    // Schedule (all fixtures) + legend + unplaced tables for CSV/HTML/text.
    [[nodiscard]] paperwork::Report toReport() const;
    // Standalone SVG sheet (mm viewBox), title block, legend, scale bar,
    // audience arrow, 1 m grid. Deterministic for identical input.
    [[nodiscard]] std::string toSvg(double widthMm = 420.0, double heightMm = 297.0) const;
};

[[nodiscard]] LightingPlot buildPlot(const core::PatchManager& patch,
                                     const paperwork::FixtureMetaMap& meta,
                                     const std::vector<Placement>& placements,
                                     const std::vector<PlotPosition>& positions = {},
                                     PlotOptions options = {});

} // namespace lumen::paper2

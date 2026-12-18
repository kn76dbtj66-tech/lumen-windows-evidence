#pragma once
// LUMEN opt3 — optical chain: frost, focus, iris, gobo, prism, gel.
// Each element transforms a FixturePhotometry (photometry.hpp) with an
// explicit transmission budget so losses are accounted, not hand-waved.
// All values are documented approximations from rated data — demo mode only.
#include "lumen/opt3/photometry.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::opt3 {

// --------------------------------------------------------------------- frost
struct FrostParams {
    double insertion01 = 0.0;      // 0 = out, 1 = fully in
    double maxBeamAngleDeg = 55.0; // beam angle at full frost (wash-like)
    double transmission = 0.86;    // flux surviving full frost
    double goboContrastKill = 0.92;// fraction of gobo contrast removed at full frost
};
// Frost widens the cone toward maxBeamAngleDeg (flux-conserving apart from
// transmission, so peak candela collapses), morphs the profile toward
// Gaussian and softens the edge. Partial insertion interpolates in log-angle.
FixturePhotometry applyFrost(const FixturePhotometry& f, const FrostParams& p);
// Remaining gobo contrast 0..1 after frost (1 = untouched).
double goboContrastAfterFrost(const FrostParams& p);

// --------------------------------------------------------------- focus / iris
struct FocusParams {
    double focus01 = 0.5;      // 0.5 = sharp; extremes defocus
    double maxBlurDeg = 2.5;   // added blur half-angle at full defocus
};
double defocusBlurDeg(const FocusParams& p);          // 0 at sharp
// Defocus widens beam/field in quadrature with the blur angle, flux kept.
FixturePhotometry applyFocus(const FixturePhotometry& f, const FocusParams& p);
// Iris: aperture diameter fraction 0..1. Flux scales ~area (r^2) with a
// small-angle floor; cone angles barely change (gate imaging), peak follows flux.
FixturePhotometry applyIris(const FixturePhotometry& f, double iris01);
double irisTransmission(double iris01);

// ---------------------------------------------------------------------- gobo
enum class GoboPattern { Open, Dots, Breakup, Lines, Grid, Star, Rings, Triangles, Leaves, Custom };
const char* toString(GoboPattern p);

struct GoboParams {
    GoboPattern pattern = GoboPattern::Open;
    double rotationDeg = 0.0;
    double softness01 = 0.0;    // edge softness (focus/frost driven)
    double shake01 = 0.0;       // shake amplitude 0..1
    std::uint32_t seed = 1;     // breakup/leaves layout
    double customCoverage = 1.0;// for Custom: mean transmission 0..1
};
// Analytic transmission 0..1 at disc coords u,v in -1..1 (outside disc = 0).
// Deterministic; softness widens edges via smoothstep width.
double goboTransmission(const GoboParams& g, double u, double v, double timeSec = 0.0);
// Mean transmission over the disc (numeric, deterministic grid) = flux factor.
double goboCoverage(const GoboParams& g, int gridN = 96);
// Edge sharpness: mean |gradient| over the disc (higher = crisper). Falls
// with softness/frost — the metric behind "frost kills the gobo" warnings.
double goboEdgeSharpness(const GoboParams& g, int gridN = 64);
// Projected pattern diameter on a perpendicular plane at throw (field disc),
// and blur width there from defocus/frost softness.
double goboProjectedDiameterM(const FixturePhotometry& f, double throwM);
double goboBlurAtThrowM(const FixturePhotometry& f, double throwM, double softness01);

// Gobo wheel: slots with snap / split (between slots) / spin behaviour.
struct GoboWheel {
    std::vector<GoboPattern> slots{GoboPattern::Open, GoboPattern::Dots, GoboPattern::Breakup,
                                   GoboPattern::Lines, GoboPattern::Star, GoboPattern::Rings};
    int nearestSlot(double position01) const;
    double snapPosition(double position01) const;
    // Blend factor toward next slot when parked between slots (0 = centred).
    double splitBlend(double position01) const;
    double advance(double position01, double rpm, double dtSec) const;
    // Transmission with split-blend between adjacent slots.
    double transmissionAt(double position01, double u, double v, double rotationDeg,
                          double softness01, double timeSec = 0.0) const;
};

// --------------------------------------------------------------------- prism
enum class PrismKind { None, Facet3, Facet4, Facet6, Facet8, Linear };
const char* toString(PrismKind k);
int prismFacetCount(PrismKind k); // Linear = 2 images

struct PrismParams {
    PrismKind kind = PrismKind::None;
    double rotationDeg = 0.0;
    double spreadDeg = 6.0;      // half-angle of facet cone (linear: half separation)
    double transmission = 0.92;  // flux surviving the prism
};
struct SubBeam {
    Vec3 direction{0, -1, 0};    // unit
    double fluxFraction = 1.0;   // of pre-prism flux (sums to transmission)
    FixturePhotometry photometry;// per-facet photometry (peak scaled)
    int facet = 0;
};
// Split into facet sub-beams around `axis`. Facet peak = total peak *
// fluxFraction (same cone shape per facet — the standard visual approx;
// real facets also shrink the apparent source, noted in README).
std::vector<SubBeam> prismSplit(const FixturePhotometry& f, Vec3 axis, const PrismParams& p);
// Facet centre separation on a perpendicular plane at throw, and overlap
// state vs the beam disc: 0 = merged, 1 = touching, >1 = separated.
double prismSeparationM(const PrismParams& p, double throwM);
double prismOverlapRatio(const FixturePhotometry& f, const PrismParams& p, double throwM);
std::string prismOverlapState(const FixturePhotometry& f, const PrismParams& p, double throwM);
// Combined on-axis peak with prism in (facets off-axis, so centre drops by
// profile shape at the spread angle, summed over facets).
double prismCenterCandela(const FixturePhotometry& f, const PrismParams& p);

// ------------------------------------------------------------------ full chain
struct OpticalChain {
    double dimmer01 = 1.0;
    DimmerCurve dimmerCurve = DimmerCurve::Square;
    double iris01 = 1.0;
    FocusParams focus;
    FrostParams frost;
    GoboParams gobo;
    PrismParams prism;
    double gelTransmission = 1.0;      // colour filter / CTO / CMY aggregate
    ColorRgb gelTint{1, 1, 1};
    double strobeHz = 0.0;             // >0: time-averaged flux *= duty
    double strobeDuty01 = 0.5;
};
struct ChainResult {
    FixturePhotometry effective;       // after all elements (pre-prism split)
    std::vector<SubBeam> subBeams;     // 1 entry when no prism
    double totalTransmission = 1.0;    // flux out / flux in
    // Per-element budget (multiplicative factors, 1 = no loss).
    double dimmerFactor = 1, irisFactor = 1, frostFactor = 1, goboFactor = 1,
           prismFactor = 1, gelFactor = 1, strobeFactor = 1;
    double goboContrast = 1.0;         // remaining pattern contrast 0..1
    std::vector<Diagnostic> warnings;
};
// Order matters and follows the real optical path:
// source -> dimmer -> iris -> gobo -> prism -> frost -> focus -> gel.
// (Frost after prism/gobo is why it washes both out.)
ChainResult evaluateChain(const FixturePhotometry& fixture, Vec3 axis,
                          const OpticalChain& chain, double throwM = 10.0);
// Explain/suggest hook: plain-language summary + biggest loss contributor.
std::string explainChain(const ChainResult& r, double throwM);

} // namespace lumen::opt3

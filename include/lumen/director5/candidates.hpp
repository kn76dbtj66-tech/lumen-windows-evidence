#pragma once
// LUMEN director5 — depth wave over director4. director4 conditioned a
// single look over the long horizon (arc / phrase / exposure / autonomy).
// director5 adds the *choice* a human LD makes between several legal
// looks: candidate generation + multi-objective scoring + Pareto
// selection, spatial choreography, transition-path safety, and offline
// rehearsal simulation / what-if comparison.
//
// HONESTY / SAFETY: deterministic rule-based search, NOT a trained
// model (provenance says so). Demo / virtual only: intents are data for
// the visualizer and channel monitor — no DMX, network or hardware
// output, and no output-enable path exists here. Every candidate is a
// tightening or rebalancing of the director4-granted intent: intensity,
// strobe, movement speed/amplitude and audience/house zone weights
// NEVER exceed the granted base. Emergency and operator blackout pass
// through as the single, unchanged candidate.
#include "lumen/director4/director4.hpp"

namespace lumen::director5 {

namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d4 = lumen::director4;

// --- Candidate generation & scoring -------------------------------------
enum class VariantKind {
    AsGranted,      // director4 intent, untouched (always present)
    Calmer,         // dimmer + slower movement
    NoStrobe,       // strobe removed, intensity kept
    PaletteRotate,  // hues rotated away (never into saturated red)
    Desaturated,    // saturation + contrast pulled back
    AudienceSafe,   // audience/house zones pulled down hard
    Focused,        // narrower beam, centre-weighted zones
    WideWash        // wider beam, flatter zones (audience still capped)
};
const char* toString(VariantKind v);
std::optional<VariantKind> parseVariantKind(const std::string& id);

struct CandidateConfig {
    std::size_t maxCandidates = 8;   // [1,32]; AsGranted always kept
    double rotateHue = 0.18;         // palette rotation step [0.02,0.5]
    double calmerFactor = 0.8;       // intensity factor for Calmer (0,1]
    bool valid(std::string* err = nullptr) const;
};

// Context the scorer is allowed to see. All [0,1]; -1 = unknown (the
// corresponding term then contributes neutrally, never a guess).
struct ScoreContext {
    double energy = -1;           // musical energy the look should match
    double fatigue = 0;           // director4 arc fatigue
    double exposureHeadroom = 1;  // director4 exposure headroom
    double novelty = -1;          // novelty of the as-granted look
    double crowdEnergy = -1;
    bool valid(std::string* err = nullptr) const;
};

// Objective weights; normalised on use. All >= 0, at least one > 0.
struct ScoreWeights {
    double energyMatch = 1.0;
    double novelty = 0.6;
    double lowCost = 0.8;    // fatigue + exposure cost of the look
    double taste = 0.5;      // closeness to operator taste scales
    double calm = 0.0;       // preference for calmer looks (teachable)
    bool valid(std::string* err = nullptr) const;
};

struct Candidate {
    VariantKind kind = VariantKind::AsGranted;
    d2::Intent intent;
    double score = 0;              // weighted total [0,1]
    double energyMatch = 0, noveltyTerm = 0, cost = 0;  // cost: lower=better
    double tasteTerm = 0, calmTerm = 0;
    bool pareto = false;           // on the Pareto frontier (see below)
    std::vector<std::string> codes;
};

// Generate legal variants of a director4-granted intent. Duplicates
// (e.g. NoStrobe when strobe is already 0, PaletteRotate while strobing
// or for house/speech/emergency) are dropped with the reason recorded
// in `dropped` when non-null. Deterministic order = VariantKind order.
std::vector<Candidate> generateCandidates(
    const d2::Intent& granted, d3::Situation19 kind,
    const CandidateConfig& cfg = {},
    std::vector<std::string>* dropped = nullptr);

// Score every candidate in place and mark the Pareto frontier over
// (energyMatch, noveltyTerm, tasteTerm, calmTerm maximised; cost
// minimised). A candidate is pareto=false only if another is >= on
// every objective and > on at least one.
void scoreCandidates(std::vector<Candidate>& cands, const ScoreContext& ctx,
                     const d2::TasteProfile& taste = {},
                     const ScoreWeights& weights = {});

// Index of the best-scoring candidate; ties break toward the earlier
// (less invasive) VariantKind, so AsGranted wins exact ties. -1 empty.
int selectBest(const std::vector<Candidate>& cands);

// Human-readable ranking (AI hook: explain) — one line per candidate,
// best first, with score, frontier flag and codes.
std::string explainCandidates(const std::vector<Candidate>& cands);

} // namespace lumen::director5

#pragma once
// Motif memory: theme and variation across the show. A human LD gives
// the chorus a colour identity the audience learns, then varies it so
// the fourth chorus is not a photocopy of the first. director4's arc
// tracked fatigue/novelty as scalars; director6 remembers the actual
// granted looks (bounded ring) and can therefore (a) pull a look back
// toward its situation's established motif hue when it drifts far, and
// (b) rotate/desaturate when the same look keeps recurring inside a
// window. Palette-only rebalancing: intensity, strobe, movement and
// zone weights are never touched here, and never while strobing, in
// calm/house/speech kinds, or into saturated red.
#include "lumen/director6/robust.hpp"

namespace lumen::director6 {

struct MotifConfig {
    std::size_t capacity = 64;              // remembered looks [1,1024]
    std::int64_t windowMs = 600000;         // repetition window (10 min)
    double variationStep = 0.09;            // hue rotation [0.02,0.5]
    double repetitionThreshold = 0.65;      // score that earns variation
    double recallPull = 0.35;               // hue pull toward motif [0,1]
    double recallMinDistance = 0.25;        // drift that earns recall
    bool valid(std::string* err = nullptr) const;
};

struct MotifEntry {
    d3::Situation19 kind = d3::Situation19::Unknown;
    double hue = 0;          // first palette hue of the granted look
    double intensity = 0;
    d2::Movement movement = d2::Movement::Static;
    std::int64_t atMs = 0;
};

// Stable signature key, e.g. "chorus|h7|i3|beat_pulse"-style buckets:
// situation + 12-step hue bucket + intensity quartile + movement.
std::string motifSignature(const MotifEntry& e);
MotifEntry motifEntryOf(const d2::Intent& intent, d3::Situation19 kind,
                        std::int64_t nowMs);
// Similarity of two looks in [0,1]: same situation, hue closeness and
// intensity closeness. Pure and symmetric.
double motifSimilarity(const MotifEntry& a, const MotifEntry& b);

class MotifMemory {
public:
    explicit MotifMemory(MotifConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : MotifConfig{}) {}
    const MotifConfig& config() const { return cfg_; }
    // Record a look that was actually granted to the virtual output.
    // Bounded: oldest entries evict first, counted in evictions().
    void record(const d2::Intent& intent, d3::Situation19 kind,
                std::int64_t nowMs);
    // [0,1]: how photocopied this look would be right now — similarity
    // to recent looks scaled by how many near-copies already played.
    double repetitionScore(const d2::Intent& intent, d3::Situation19 kind,
                           std::int64_t nowMs) const;
    int occurrences(d3::Situation19 kind) const;
    // Most recent remembered hue for a situation, if any.
    std::optional<double> motifHue(d3::Situation19 kind) const;
    std::size_t size() const { return entries_.size(); }
    int totalRecorded() const { return total_; }
    int evictions() const { return evictions_; }
    std::string summary() const;  // deterministic per-kind counts
    void clear();
private:
    MotifConfig cfg_;
    std::deque<MotifEntry> entries_;
    int total_ = 0, evictions_ = 0;
};

struct GuardedMotif {
    d2::Intent intent;
    std::vector<std::string> codes;
    double repetition = 0;
    bool recalled = false, varied = false;
};

// Theme recall first (identity), variation second (anti-photocopy);
// never both in one tick. Passthrough: Emergency / house / calm kinds,
// blackout, and any look that is strobing (palette must not move under
// a strobe). A move that would land in saturated red is skipped or
// rotated past, with the code saying which.
GuardedMotif applyMotif(const d2::Intent& granted, d3::Situation19 kind,
                        const MotifMemory& memory, std::int64_t nowMs,
                        const MotifConfig& cfg = {});

} // namespace lumen::director6

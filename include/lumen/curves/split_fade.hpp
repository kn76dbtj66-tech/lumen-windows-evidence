#pragma once
// LUMEN curves/split_fade: split (directional) fade depth.
//
// Two related professional concepts, both covered:
//  1. Split fade times: attributes moving UP use the "in" timing,
//     attributes moving DOWN use the "out" timing (ETC split fade /
//     grandMA fade-in vs fade-out per cue), resolvable per class etc.
//     through two TimingLayers.
//  2. Crossfade shape analysis: when an outgoing look fades down while
//     the incoming fades up with different times/curves/delay offset,
//     the combined intensity can dip (hole in the middle) or bump
//     (overlap flare). analyzeCrossfade() measures dip/bump/black-gap/
//     overlap so UI/AI can warn before the operator hits GO, and
//     suggestSplit() proposes in/out times that avoid a dip.
#include "lumen/curves/timing.hpp"

#include <map>
#include <string>
#include <vector>

namespace lumen::curves {

enum class FadeDirection { Up, Down, None };
FadeDirection directionOf(double from, double to, double epsilon = 1e-9);

// Up/down timing layers for one cue. `up` is the cue's normal layers;
// `down` overrides apply only to attributes whose value decreases.
struct SplitTiming {
    TimingLayers up;
    TimingLayers down;
    bool splitEnabled = true;  // false: everything uses `up`
    double epsilon = 1e-9;

    [[nodiscard]] ResolvedTiming resolve(const AttrRef& attr, double from,
                                         double to) const;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] std::string describe(const std::map<AttrRef, double>& from,
                                       const std::map<AttrRef, double>& to) const;
};

// Build a transition honouring split timing per attribute direction.
CueTransition buildSplitTransition(const std::map<AttrRef, double>& from,
                                   const std::map<AttrRef, double>& to,
                                   const SplitTiming& split, double startTime,
                                   double fallback = 0.0,
                                   bool releaseMissing = false);

// ------------------------------------------------------- crossfade analysis
struct CrossfadeSpec {
    ResolvedTiming out;        // outgoing look: 1 -> 0
    ResolvedTiming in;         // incoming look: 0 -> 1
    double inOffset = 0.0;     // incoming starts this many s after outgoing
                               // (negative = incoming starts first)
    double outLevel = 1.0;     // starting level of outgoing look
    double inLevel = 1.0;      // final level of incoming look
};

struct CrossfadeAnalysis {
    double duration = 0.0;          // until both sides settle
    double minCombined = 1.0;       // min over time of out + in (total light)
    double dipDepth = 0.0;          // min(outLevel,inLevel) - minCombined, >=0
    double dipAtSec = 0.0;          // time of the deepest dip
    double maxSum = 1.0;            // max over time of out + in
    double bump = 0.0;              // maxSum - max(outLevel, inLevel), >= 0
    double bumpAtSec = 0.0;
    double blackGapSec = 0.0;       // time with out + in < blackThreshold
    double overlapSec = 0.0;        // time with out + in > 1 + 1e-6
    double blackThreshold = 0.02;
    bool hasDip = false;            // dipDepth > 0.05
    bool hasBump = false;           // bump > 0.05
    [[nodiscard]] std::string describe() const;
};

// Sampled analysis (samples >= 16). Deterministic; curves may overshoot,
// levels are clamped at >= 0 for the combined metrics.
CrossfadeAnalysis analyzeCrossfade(const CrossfadeSpec& spec, int samples = 2000);

// Propose split times with no dip: keep the slower side, stretch the
// faster side to match (classic "equal split"), preserving delays/curves.
// Returns the adjusted spec; analyze it to confirm.
CrossfadeSpec suggestNoDipSplit(CrossfadeSpec spec);

// Dip-to-black: outgoing fades out, optional black hold, incoming fades
// in. Returned as a CrossfadeSpec with inOffset = out.total + hold.
CrossfadeSpec dipToBlack(ResolvedTiming out, ResolvedTiming in, double holdSec);

// Split-curve helper: first-half curve + second-half curve in one fade
// (e.g. slow theatrical start, snappy arrival). Thin wrapper over
// Curve::chain with the split point as the value at the join.
Curve splitCurve(Curve firstHalf, Curve secondHalf, double splitAt = 0.5);

}  // namespace lumen::curves

#pragma once
// Transition-path safety: director4 decided *when* a change fires
// (phrase quantisation); director5 checks the *path* between looks.
// A crossfade is sampled step by step and every intermediate frame is
// clamped so intensity / strobe / movement / audience / house never
// exceed the brighter of the two endpoints — a fade must not invent a
// peak neither look had. Large jumps refuse a snap (except Emergency /
// house, where immediacy is the safe behaviour) and may route through
// a blackout dip; strobe is faded out before the palette moves.
#include "lumen/director5/candidates.hpp"

namespace lumen::director5 {

struct Transition5Config {
    int steps = 16;                 // sampled intermediate frames [2,128]
    double snapMaxDistance = 0.25;  // intent distance allowed to snap
    double dipDistance = 0.75;      // distance that earns a blackout dip
    double minFadeSec = 0.05;
    double maxFadeSec = 12.0;
    bool valid(std::string* err = nullptr) const;
};

struct TransitionPlan5 {
    std::vector<d2::Intent> frames;  // sampled path, front=from, back=to
    double fadeSec = 0;              // recommended duration
    double distance = 0;             // intentDistance(from,to)
    bool dip = false;                // path routes through near-blackout
    bool snapRefused = false;
    std::vector<std::string> codes;
};

// Plan a safe path from `from` to `to`. `requestedSec` <= 0 means
// "size it from the distance". Emergency target: immediate, single
// frame = target (egress never waits for a fade). Blackout target
// fades fast but still sampled. Every frame is a valid intent.
TransitionPlan5 planTransition(const d2::Intent& from, const d2::Intent& to,
                               d3::Situation19 toKind, double requestedSec,
                               const Transition5Config& cfg = {});

// Worst intermediate overshoot of a sampled path vs its endpoints
// (max over intensity/strobe/10/movement/audience/house of
// frame - max(from,to)); <= 1e-9 for any planTransition output.
double pathOvershoot(const TransitionPlan5& plan);

} // namespace lumen::director5

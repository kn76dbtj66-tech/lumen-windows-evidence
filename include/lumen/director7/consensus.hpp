#pragma once
// LUMEN director7 — depth wave over director6 (robust / motif /
// forecast / audit). director6 asked whether the *inputs* deserve
// trust; director7 asks who else is in the room and what the show can
// still afford: multi-operator consensus, a show-long multi-resource
// budget, per-situation teach calibration, and a seeded scenario /
// trace-audit harness for regression evidence.
//
// HONESTY / SAFETY: deterministic rule/statistical logic, NOT a
// trained model. Demo / virtual only: intents are data for the
// visualizer and channel monitor — no DMX, network or hardware
// output, and no output-enable path exists here. Every director7
// stage only tightens what director6 granted (intensity / strobe /
// movement speed+amplitude / audience+house weights never rise).
// Emergency passes through untouched (operator-declared fact, never
// voted down); house looks are never dimmed (egress light), though a
// house look's strobe is still removed; operator blackout is held.
#include "lumen/director6/director6.hpp"
#include <map>

namespace lumen::director7 {

namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d4 = lumen::director4;
namespace d5 = lumen::director5;
namespace d6 = lumen::director6;

// --- Multi-operator consensus -------------------------------------------
// A real show can have several humans with authority: LD, operator,
// stage manager, venue safety. director2-6 modelled exactly one
// OperatorState. Consensus collects *votes* — approve, cap, veto
// strobe, veto the look — and resolves them fail-safe:
//   * any accepted veto wins, whatever the weights (safety is not a
//     popularity contest);
//   * caps combine by minimum (the most cautious cap binds);
//   * disagreement tightens modestly, agreement never loosens;
//   * stale / future / invalid votes are counted and ignored, never
//     silently trusted; a voter's newest vote replaces their old one.
enum class VoteKind { Approve, Cap, VetoStrobe, VetoLook };
const char* toString(VoteKind k);

struct Vote {
    std::string voter;              // stable id, non-empty
    std::string role;               // free label (ld/operator/safety...)
    VoteKind kind = VoteKind::Approve;
    double capIntensity = 1.0;      // Cap only: [0,1]
    double capStrobeHz = -1.0;      // Cap only: -1 = no strobe cap, else >=0
    double weight = 1.0;            // (0,10]
    std::int64_t atMs = 0;          // vote timestamp (monotonic ms)
    bool valid(std::string* err = nullptr) const;
};

struct ConsensusConfig {
    std::int64_t maxAgeMs = 5000;   // votes older than this expire
    double quorumWeight = 1.0;      // total accepted weight for quorum
    double disagreementTighten = 0.25;  // max factor loss at agreement 0
    double speechFactorFloor = 0.7; // faces stay lit under disagreement
    std::size_t maxVoters = 64;     // extra distinct voters ignored+counted
    bool valid(std::string* err = nullptr) const;
};

struct Consensus {
    bool anyVotes = false;
    bool quorum = false;
    double approveWeight = 0, capWeight = 0, vetoWeight = 0;
    double totalWeight = 0;
    double agreement = 1.0;         // [0,1]; 1 when nobody dissents
    double intensityCap = 1.0;      // min accepted cap, 1 = uncapped
    double strobeCapHz = -1.0;      // min accepted strobe cap, -1 = none
    bool strobeVeto = false;
    bool lookVeto = false;
    int accepted = 0, stale = 0, invalid = 0, duplicates = 0, overflow = 0;
    std::vector<std::string> codes;
};

Consensus evaluateConsensus(const std::vector<Vote>& votes,
                            std::int64_t nowMs,
                            const ConsensusConfig& cfg = {});

struct GuardedConsensus {
    d2::Intent intent;
    std::vector<std::string> codes;
    double appliedFactor = 1.0;     // disagreement factor actually used
};

// Tighten a director6-granted intent by the consensus verdict.
// Emergency: exact passthrough (a vote cannot dim an emergency).
// House: never dimmed, look-veto ignored+labelled, strobe still
// capped/vetoed. Look-veto elsewhere: intensity 0 (operator safety
// wins over the speech floor; disagreement alone does not).
GuardedConsensus applyConsensus(const d2::Intent& granted,
                                d3::Situation19 kind,
                                const Consensus& consensus,
                                const ConsensusConfig& cfg = {});

} // namespace lumen::director7

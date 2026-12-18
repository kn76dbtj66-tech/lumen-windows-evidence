#include "lumen/director7/consensus.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::director7 {
namespace {
bool finite(double v) { return std::isfinite(v); }
void downgradeStrobe(d2::Intent& in) {
    if (in.strobeHz <= 0 && in.movement == d2::Movement::StrobeBurst)
        in.movement = d2::Movement::BeatPulse;
}
} // namespace

const char* toString(VoteKind k) {
    switch (k) {
        case VoteKind::Approve: return "approve";
        case VoteKind::Cap: return "cap";
        case VoteKind::VetoStrobe: return "veto_strobe";
        case VoteKind::VetoLook: return "veto_look";
    }
    return "approve";
}

bool Vote::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (voter.empty() || voter.size() > 128) return fail("vote_voter");
    if (!finite(weight) || weight <= 0 || weight > 10)
        return fail("vote_weight_range");
    if (atMs < 0) return fail("vote_time_negative");
    if (kind == VoteKind::Cap) {
        if (!d2::finite01(capIntensity)) return fail("vote_cap_intensity");
        if (!finite(capStrobeHz) || capStrobeHz < -1 || capStrobeHz > 30)
            return fail("vote_cap_strobe");
    }
    return true;
}

bool ConsensusConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (maxAgeMs < 0 || maxAgeMs > 3600000) return fail("consensus_max_age");
    if (!finite(quorumWeight) || quorumWeight <= 0 || quorumWeight > 1000)
        return fail("consensus_quorum");
    if (!d2::finite01(disagreementTighten))
        return fail("consensus_disagreement");
    if (!d2::finite01(speechFactorFloor) || speechFactorFloor <= 0)
        return fail("consensus_speech_floor");
    if (maxVoters < 1 || maxVoters > 10000) return fail("consensus_voters");
    return true;
}

Consensus evaluateConsensus(const std::vector<Vote>& votes,
                            std::int64_t nowMs,
                            const ConsensusConfig& cfgIn) {
    const ConsensusConfig cfg = cfgIn.valid() ? cfgIn : ConsensusConfig{};
    Consensus out;
    out.anyVotes = !votes.empty();
    // Newest vote per voter wins (ties: later in the list wins).
    std::map<std::string, Vote> byVoter;
    for (const Vote& v : votes) {
        if (!v.valid()) { ++out.invalid; continue; }
        if (v.atMs > nowMs) { ++out.invalid; continue; }  // future vote
        if (nowMs - v.atMs > cfg.maxAgeMs) { ++out.stale; continue; }
        auto it = byVoter.find(v.voter);
        if (it != byVoter.end()) {
            ++out.duplicates;
            if (v.atMs >= it->second.atMs) it->second = v;
        } else if (byVoter.size() >= cfg.maxVoters) {
            ++out.overflow;
        } else {
            byVoter.emplace(v.voter, v);
        }
    }
    for (const auto& [id, v] : byVoter) {
        (void)id;
        ++out.accepted;
        out.totalWeight += v.weight;
        switch (v.kind) {
            case VoteKind::Approve: out.approveWeight += v.weight; break;
            case VoteKind::Cap:
                out.capWeight += v.weight;
                out.intensityCap = std::min(out.intensityCap, v.capIntensity);
                if (v.capStrobeHz >= 0)
                    out.strobeCapHz = out.strobeCapHz < 0
                        ? v.capStrobeHz
                        : std::min(out.strobeCapHz, v.capStrobeHz);
                break;
            case VoteKind::VetoStrobe:
                out.vetoWeight += v.weight; out.strobeVeto = true; break;
            case VoteKind::VetoLook:
                out.vetoWeight += v.weight; out.lookVeto = true;
                out.strobeVeto = true; break;
        }
    }
    out.quorum = out.totalWeight >= cfg.quorumWeight;
    if (out.totalWeight > 0) {
        // Cap = partial agreement (look may proceed, calmer); veto = none.
        out.agreement = d2::clamp01(
            (out.approveWeight + 0.5 * out.capWeight) / out.totalWeight);
    }
    if (!out.anyVotes) out.codes.push_back("consensus:no_votes");
    if (out.stale) out.codes.push_back("consensus:stale_votes_ignored");
    if (out.invalid) out.codes.push_back("consensus:invalid_votes_ignored");
    if (out.duplicates) out.codes.push_back("consensus:duplicate_voter_latest_wins");
    if (out.overflow) out.codes.push_back("consensus:voter_overflow_ignored");
    if (out.accepted && !out.quorum) out.codes.push_back("consensus:no_quorum");
    if (out.lookVeto) out.codes.push_back("consensus:veto_look");
    else if (out.strobeVeto) out.codes.push_back("consensus:veto_strobe");
    if (out.intensityCap < 1) out.codes.push_back("consensus:cap_intensity");
    if (out.strobeCapHz >= 0) out.codes.push_back("consensus:cap_strobe");
    if (out.quorum && out.agreement >= 0.999)
        out.codes.push_back("consensus:unanimous");
    return out;
}

GuardedConsensus applyConsensus(const d2::Intent& granted,
                                d3::Situation19 kind,
                                const Consensus& c,
                                const ConsensusConfig& cfgIn) {
    const ConsensusConfig cfg = cfgIn.valid() ? cfgIn : ConsensusConfig{};
    GuardedConsensus out;
    out.intent = granted;
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("consensus:emergency_passthrough");
        return out;  // a vote cannot dim an emergency
    }
    const bool house = d3::isHouse19(kind);
    // Strobe caps/vetoes bind everywhere except emergency (above).
    if (c.strobeVeto && out.intent.strobeHz > 0) {
        out.intent.strobeHz = 0;
        out.codes.push_back("consensus:strobe_vetoed");
    }
    if (c.strobeCapHz >= 0 && out.intent.strobeHz > c.strobeCapHz) {
        out.intent.strobeHz = c.strobeCapHz;
        out.codes.push_back("consensus:strobe_capped");
    }
    downgradeStrobe(out.intent);
    if (house) {
        if (c.lookVeto || c.intensityCap < out.intent.intensity)
            out.codes.push_back("consensus:house_never_dimmed");
        out.intent.normalize();
        return out;
    }
    if (c.lookVeto) {
        if (out.intent.intensity > 0)
            out.codes.push_back("consensus:look_vetoed");
        out.intent.intensity = 0;
        out.appliedFactor = 0;
        out.intent.normalize();
        return out;
    }
    // Disagreement tightens only with quorum (a lone dissent without
    // quorum still binds via its cap/veto, not via the factor).
    double factor = 1.0;
    if (c.quorum && c.totalWeight > 0)
        factor = 1.0 - cfg.disagreementTighten * (1.0 - c.agreement);
    if (kind == d3::Situation19::Speech)
        factor = std::max(factor, cfg.speechFactorFloor);
    out.appliedFactor = factor;
    if (factor < 1.0) {
        out.intent.intensity *= factor;
        out.intent.movementSpeed *= factor;
        out.intent.movementAmplitude *= factor;
        out.intent.confidence *=
            0.5 + 0.5 * d2::clamp01(c.agreement);
        out.codes.push_back("consensus:disagreement_tightened");
    }
    if (out.intent.intensity > c.intensityCap) {
        out.intent.intensity = c.intensityCap;  // explicit cap beats floor
        out.codes.push_back("consensus:intensity_capped");
    }
    out.intent.normalize();
    return out;
}

} // namespace lumen::director7

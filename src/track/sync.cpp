#include "lumen/track/sync.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::track {

const char* toString(SyncState s) {
    switch (s) {
        case SyncState::Unknown: return "unknown";
        case SyncState::Uncertain: return "uncertain";
        case SyncState::Locked: return "locked";
        case SyncState::Reacquire: return "reacquire";
    }
    return "unknown";
}

void RecognitionSync::setState(SyncState s, double t, const std::string& reason) {
    if (s == state_) return;
    transitions_.push_back({t, state_, s, reason});
    state_ = s;
    stateSince_ = t;
}
void RecognitionSync::anchor(double tMono, double pos, double tempo) {
    anchorT_ = tMono; anchorPos_ = pos;
    if (tempo > 0) tempoRatio_ = tempo;
}
double RecognitionSync::predictedPositionSec(double tMono) const {
    if (trackId_.empty() || state_ == SyncState::Unknown) return -1;
    if (paused_) return anchorPos_;
    return anchorPos_ + (tMono - anchorT_) * tempoRatio_ * (1.0 + driftPpm_ * 1e-6);
}
bool RecognitionSync::consistentWithPrediction(const SyncObservation& obs) const {
    double pred = predictedPositionSec(obs.tMonoSec);
    return pred >= 0 && std::abs(obs.positionSec - pred) <= cfg_.residualToleranceSec;
}
void RecognitionSync::reset() {
    state_ = SyncState::Unknown;
    trackId_.clear(); candidateId_.clear(); mixIncomingId_.clear();
    confidence_ = 0; driftPpm_ = 0; consistentCount_ = 0; missCount_ = 0;
    paused_ = false; mixing_ = false;
    transitions_.clear();
}

void RecognitionSync::observe(const SyncObservation& obs) {
    lastObsT_ = obs.tMonoSec;
    const bool hasId = !obs.trackId.empty() && obs.confidence >= cfg_.uncertainConfidence;
    // During a mix, observations of the incoming track do not steal the
    // lock; the primary stays authoritative until MixEnd/TrackChange.
    if (mixing_ && hasId && obs.trackId == mixIncomingId_ && obs.trackId != trackId_)
        return;

    auto badObservation = [&](const std::string& why) {
        confidence_ *= 0.7;
        if (state_ == SyncState::Locked) {
            if (++missCount_ >= cfg_.missesToReacquire) {
                missCount_ = 0; consistentCount_ = 0;
                setState(SyncState::Reacquire, obs.tMonoSec, why);
            }
        } else if (state_ == SyncState::Uncertain) {
            consistentCount_ = 0;
            if (obs.tMonoSec - stateSince_ > cfg_.uncertainTimeoutSec) {
                trackId_.clear();
                setState(SyncState::Unknown, obs.tMonoSec, "uncertain timeout");
            }
        }
    };

    if (!hasId) { badObservation("no/low-confidence recognition"); return; }

    // Candidate-run bookkeeping: a run of mutually consistent observations
    // of one track (even after a seek jump) earns a lock.
    auto feedCandidate = [&]() -> bool {
        if (candidateId_ != obs.trackId) {
            candidateId_ = obs.trackId;
            candAnchorT_ = obs.tMonoSec; candAnchorPos_ = obs.positionSec;
            consistentCount_ = 1;
            return false;
        }
        double expected = candAnchorPos_ + (obs.tMonoSec - candAnchorT_) *
                                               (obs.tempoRatio > 0 ? obs.tempoRatio : 1.0);
        if (std::abs(obs.positionSec - expected) <= cfg_.residualToleranceSec) {
            ++consistentCount_;
            // Re-anchor candidate each time to bound noise accumulation.
            candAnchorT_ = obs.tMonoSec; candAnchorPos_ = obs.positionSec;
        } else {
            candAnchorT_ = obs.tMonoSec; candAnchorPos_ = obs.positionSec;
            consistentCount_ = 1;
        }
        return consistentCount_ >= cfg_.observationsToLock &&
               obs.confidence >= cfg_.lockConfidence;
    };

    switch (state_) {
        case SyncState::Unknown: {
            trackId_ = obs.trackId;
            anchor(obs.tMonoSec, obs.positionSec, obs.tempoRatio);
            confidence_ = obs.confidence;
            candidateId_.clear(); consistentCount_ = 0;
            setState(SyncState::Uncertain, obs.tMonoSec, "first candidate");
            if (feedCandidate()) { /* cannot lock on first obs by design */ }
            break;
        }
        case SyncState::Uncertain: {
            if (obs.trackId != trackId_) {
                // A different candidate replaces the old one, still uncertain.
                trackId_ = obs.trackId;
                candidateId_.clear(); consistentCount_ = 0;
                anchor(obs.tMonoSec, obs.positionSec, obs.tempoRatio);
                confidence_ = obs.confidence;
                feedCandidate();
                break;
            }
            confidence_ = 0.5 * confidence_ + 0.5 * obs.confidence;
            if (feedCandidate()) {
                anchor(obs.tMonoSec, obs.positionSec, obs.tempoRatio);
                missCount_ = 0;
                setState(SyncState::Locked, obs.tMonoSec, "consistent observations");
            } else {
                anchor(obs.tMonoSec, obs.positionSec, obs.tempoRatio);
            }
            break;
        }
        case SyncState::Locked: {
            if (obs.trackId != trackId_) { badObservation("different track while locked"); break; }
            if (!consistentWithPrediction(obs)) {
                badObservation("position residual too large (seek?)");
                // Seed candidate run at the new position so a real seek
                // re-locks quickly once we drop to Reacquire.
                candidateId_ = obs.trackId;
                candAnchorT_ = obs.tMonoSec; candAnchorPos_ = obs.positionSec;
                consistentCount_ = 1;
                break;
            }
            missCount_ = 0;
            lastGoodT_ = obs.tMonoSec;
            // Drift estimate: observed vs predicted slope error, EMA + clamp.
            double dt = obs.tMonoSec - anchorT_;
            if (dt > 0.5 && !paused_) {
                double observedRate = (obs.positionSec - anchorPos_) / dt;
                double expectedRate = tempoRatio_;
                if (expectedRate > 0) {
                    double ppm = (observedRate / expectedRate - 1.0) * 1e6;
                    driftPpm_ = std::clamp(0.8 * driftPpm_ + 0.2 * ppm, -5000.0, 5000.0);
                }
            }
            // Smooth anchor: mostly observation, keeps prediction honest.
            double pred = predictedPositionSec(obs.tMonoSec);
            anchor(obs.tMonoSec, 0.7 * obs.positionSec + 0.3 * pred, obs.tempoRatio);
            confidence_ = 0.6 * confidence_ + 0.4 * obs.confidence;
            break;
        }
        case SyncState::Reacquire: {
            confidence_ = 0.5 * confidence_ + 0.5 * obs.confidence;
            bool sameTrack = (obs.trackId == trackId_);
            if (feedCandidate() && (sameTrack || candidateId_ == obs.trackId)) {
                bool changed = !sameTrack;
                trackId_ = obs.trackId;
                anchor(obs.tMonoSec, obs.positionSec, obs.tempoRatio);
                missCount_ = 0;
                setState(SyncState::Locked, obs.tMonoSec,
                         changed ? "reacquired on new track" : "reacquired");
            }
            break;
        }
    }
}

void RecognitionSync::onEvent(const PlaybackEvent& ev) {
    switch (ev.kind) {
        case PlaybackEventKind::Seek:
        case PlaybackEventKind::LoopWrap: {
            // Known jump: move prediction, require brief re-confirmation.
            anchor(ev.tMonoSec, ev.targetPositionSec, tempoRatio_);
            candidateId_ = trackId_;
            candAnchorT_ = ev.tMonoSec; candAnchorPos_ = ev.targetPositionSec;
            consistentCount_ = 0; missCount_ = 0;
            if (state_ == SyncState::Locked || state_ == SyncState::Uncertain)
                setState(SyncState::Reacquire, ev.tMonoSec,
                         ev.kind == PlaybackEventKind::Seek ? "seek event" : "loop wrap");
            break;
        }
        case PlaybackEventKind::TempoChange: {
            // Re-anchor at current prediction so position is continuous.
            double pred = predictedPositionSec(ev.tMonoSec);
            if (pred >= 0) anchor(ev.tMonoSec, pred, ev.tempoRatio);
            else if (ev.tempoRatio > 0) tempoRatio_ = ev.tempoRatio;
            break;  // tempo change alone never drops the lock
        }
        case PlaybackEventKind::MixStart:
            mixing_ = true; mixIncomingId_ = ev.trackId;
            break;
        case PlaybackEventKind::MixEnd:
            mixing_ = false;
            if (!mixIncomingId_.empty() && mixIncomingId_ != trackId_) {
                // Incoming track won the mix: reacquire onto it.
                candidateId_.clear(); consistentCount_ = 0;
                setState(SyncState::Reacquire, ev.tMonoSec, "mix ended on incoming track");
            }
            mixIncomingId_.clear();
            break;
        case PlaybackEventKind::Pause: {
            double pred = predictedPositionSec(ev.tMonoSec);
            if (pred >= 0) anchor(ev.tMonoSec, pred, tempoRatio_);
            paused_ = true;
            break;
        }
        case PlaybackEventKind::Resume:
            paused_ = false;
            anchor(ev.tMonoSec, anchorPos_, ev.tempoRatio > 0 ? ev.tempoRatio : tempoRatio_);
            break;
        case PlaybackEventKind::TrackChange:
            mixing_ = false; mixIncomingId_.clear();
            candidateId_.clear(); consistentCount_ = 0; missCount_ = 0;
            if (state_ != SyncState::Unknown)
                setState(SyncState::Reacquire, ev.tMonoSec, "track change");
            break;
    }
}

void RecognitionSync::tick(double tMono) {
    if (paused_) return;  // frozen playback: no silence timeouts
    if (state_ == SyncState::Locked && tMono - lastObsT_ > cfg_.lockedSilenceTimeoutSec) {
        consistentCount_ = 0;
        setState(SyncState::Reacquire, tMono, "observation silence");
    } else if (state_ == SyncState::Reacquire &&
               tMono - stateSince_ > cfg_.reacquireTimeoutSec) {
        trackId_.clear(); candidateId_.clear(); confidence_ = 0;
        setState(SyncState::Unknown, tMono, "reacquire timeout");
    } else if (state_ == SyncState::Uncertain &&
               tMono - stateSince_ > cfg_.uncertainTimeoutSec) {
        trackId_.clear(); confidence_ = 0;
        setState(SyncState::Unknown, tMono, "uncertain timeout");
    }
}

std::string RecognitionSync::explain() const {
    std::ostringstream o;
    o << "state=" << toString(state_) << " track=" << (trackId_.empty() ? "-" : trackId_)
      << " confidence=" << confidence_ << " tempoRatio=" << tempoRatio_
      << " driftPpm=" << driftPpm_ << " paused=" << paused_ << " mixing=" << mixing_
      << " transitions=" << transitions_.size();
    return o.str();
}

// ---------------------------------------------------------------- simulation
SimulationResult runSyncSimulation(const SimulationSpec& spec, const SyncConfig& cfg) {
    SimulationResult r;
    r.provenance = "simulated playback + noisy observations; not a live-audio measurement";
    RecognitionSync sync(cfg);
    std::string truthTrack = spec.trackId, incoming;
    double truthPos = spec.startPositionSec, tempo = 1.0;
    bool paused = false, mixing = false;
    std::size_t evIdx = 0;
    double errSum = 0; std::size_t errN = 0;
    std::uint64_t rngState = spec.seed ? spec.seed : 1;
    auto noise = [&]() {
        rngState ^= rngState << 13; rngState ^= rngState >> 7; rngState ^= rngState << 17;
        double u = (rngState >> 11) * (1.0 / 9007199254740992.0);
        return (u * 2 - 1) * spec.positionNoiseSec;
    };
    for (double t = 0; t <= spec.durationSec; t += spec.observationIntervalSec) {
        // Apply events up to t, advancing truth between them coarsely
        // (events are expected on observation boundaries in tests).
        while (evIdx < spec.events.size() && spec.events[evIdx].tMonoSec <= t + 1e-9) {
            const auto& ev = spec.events[evIdx++];
            switch (ev.kind) {
                case PlaybackEventKind::Seek:
                case PlaybackEventKind::LoopWrap: truthPos = ev.targetPositionSec; break;
                case PlaybackEventKind::TempoChange: tempo = ev.tempoRatio; break;
                case PlaybackEventKind::MixStart: mixing = true; incoming = ev.trackId; break;
                case PlaybackEventKind::MixEnd:
                    mixing = false;
                    if (!incoming.empty()) { truthTrack = incoming; truthPos = 0; }
                    incoming.clear();
                    break;
                case PlaybackEventKind::Pause: paused = true; break;
                case PlaybackEventKind::Resume: paused = false; break;
                case PlaybackEventKind::TrackChange:
                    truthTrack = ev.trackId; truthPos = 0; mixing = false; incoming.clear();
                    break;
            }
            sync.onEvent(ev);
        }
        bool dropout = false;
        for (auto& w : spec.dropoutWindows)
            if (t >= w.first && t < w.second) dropout = true;
        sync.tick(t);
        if (!dropout) {
            SyncObservation obs;
            obs.tMonoSec = t;
            obs.trackId = truthTrack;
            obs.positionSec = truthPos + noise();
            obs.confidence = spec.baseConfidence;
            obs.tempoRatio = tempo;
            sync.observe(obs);
            // During a mix, also emit incoming-track observations.
            if (mixing && !incoming.empty()) {
                SyncObservation in = obs;
                in.trackId = incoming; in.positionSec = 10 + t * 0.1;
                in.confidence = 0.6;
                sync.observe(in);
            }
        }
        if (sync.state() == SyncState::Locked && sync.trackId() == truthTrack) {
            double pred = sync.predictedPositionSec(t);
            if (pred >= 0) {
                double err = std::abs(pred - truthPos);
                errSum += err; ++errN;
                r.maxPositionErrorSec = std::max(r.maxPositionErrorSec, err);
            }
        }
        if (!paused) truthPos += spec.observationIntervalSec * tempo;
    }
    r.transitions = sync.transitions();
    for (auto& tr : r.transitions) {
        if (tr.to == SyncState::Locked) {
            ++r.lockCount;
            if (r.lockLatencySec < 0) r.lockLatencySec = tr.tMonoSec;
        }
        if (tr.to == SyncState::Reacquire) ++r.reacquireCount;
        if (tr.to == SyncState::Unknown) ++r.unknownCount;
    }
    r.positionMaeSec = errN ? errSum / errN : -1;
    r.finalState = sync.state();
    r.finalTrackId = sync.trackId();
    return r;
}

}  // namespace lumen::track

// Track Intelligence tests: synthetic analysis, structure, fingerprint,
// show proposal, sync state machine (seek/loop/tempo/mix simulated),
// dataset pipeline, evaluation harness vs honest targets.
// Standalone: g++ -std=c++20 -I include src/track/*.cpp tests/track/main.cpp
#include "lumen/track/dataset.hpp"
#include "lumen/track/evaluation.hpp"
#include "lumen/track/sync.hpp"
#include "lumen/track/track.hpp"
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

using namespace lumen::track;
static int failures = 0, checks = 0;
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { ++failures; \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); } } while (0)
#define CHECK_NEAR(a, b, tol, msg) CHECK(std::abs((a) - (b)) <= (tol), msg)

int main() {
    std::map<std::string, double> metrics;

    // ---- Synthetic generation determinism + ground truth ----
    SyntheticSpec spec; spec.seed = 11; spec.bpm = 128;
    auto track = generateSyntheticTrack(spec);
    auto track2 = generateSyntheticTrack(spec);
    CHECK(track.samples == track2.samples, "synthetic deterministic");
    CHECK(track.truth.sections.size() == 5, "5 truth sections");
    CHECK(track.samples.size() > 20000, "samples generated");
    double dur = double(track.samples.size()) / track.sampleRate;
    CHECK_NEAR(dur, 45.0, 0.1, "24 bars at 128bpm = 45s");

    // ---- Analysis ----
    auto a = analyzeTrack("synth-11", track.samples, track.sampleRate);
    std::printf("analysis bpm=%.2f conf=%.2f key=%s sections=%zu onsets=%zu\n",
                a.grid.bpm, a.grid.confidence, a.estimatedKey.c_str(),
                a.sections.size(), a.onsetTimesSec.size());
    for (auto& s : a.sections)
        std::printf("  section %s %.1f-%.1f conf=%.2f\n", toString(s.kind),
                    s.startSec, s.endSec, s.confidence);
    CHECK_NEAR(a.grid.bpm, 128.0, 3.0, "bpm near truth");
    metrics["bpm_mae"] = std::abs(a.grid.bpm - 128.0);
    auto beatScore = eventF1(a.grid.beatTimesSec, track.truth.beatTimesSec, 0.070);
    metrics["beat_f1_70ms"] = beatScore.f1;
    std::printf("beat F1@70ms=%.3f (p=%.3f r=%.3f)\n", beatScore.f1,
                beatScore.precision, beatScore.recall);
    CHECK(a.waveformPeaks.size() == 512, "waveform buckets");
    CHECK(a.peak > 0.5 && a.rms > 0.01, "levels sane");
    CHECK(!a.sections.empty(), "sections found");
    CHECK(a.sections.front().kind == SectionKind::Intro, "starts with intro");
    bool hasDrop = false;
    for (auto& s : a.sections) if (s.kind == SectionKind::Drop) hasDrop = true;
    CHECK(hasDrop, "drop detected");
    // Section boundary + label metrics (per-second labels).
    std::vector<double> predBounds, truthBounds;
    for (std::size_t i = 1; i < a.sections.size(); ++i) predBounds.push_back(a.sections[i].startSec);
    for (std::size_t i = 1; i < track.truth.sections.size(); ++i)
        truthBounds.push_back(track.truth.sections[i].startSec);
    metrics["section_boundary_f1_1s"] = eventF1(predBounds, truthBounds, 1.0).f1;
    std::vector<std::string> predLabels, truthLabels;
    for (double t = 0.5; t < dur - 0.5; t += 1.0) {
        const auto* ps = a.sectionAt(t);
        predLabels.push_back(ps ? toString(ps->kind) : "unknown");
        std::string tl = "unknown";
        for (auto& s : track.truth.sections)
            if (t >= s.startSec && t < s.endSec) tl = toString(s.kind);
        truthLabels.push_back(tl);
    }
    metrics["section_label_accuracy"] = labelAccuracy(predLabels, truthLabels);
    std::printf("section boundary F1=%.3f label acc=%.3f\n",
                metrics["section_boundary_f1_1s"], metrics["section_label_accuracy"]);

    // Different tempo / seed.
    SyntheticSpec spec2; spec2.seed = 99; spec2.bpm = 100; spec2.rootHz = 98;
    auto trackB = generateSyntheticTrack(spec2);
    auto aB = analyzeTrack("synth-99", trackB.samples, trackB.sampleRate);
    std::printf("trackB bpm=%.2f (truth 100)\n", aB.grid.bpm);
    CHECK_NEAR(aB.grid.bpm, 100.0, 4.0, "bpm 100 detected");
    metrics["bpm_mae"] = (metrics["bpm_mae"] + std::abs(aB.grid.bpm - 100.0)) / 2;

    // Degenerate inputs: no crash, explicit warnings.
    auto empty = analyzeTrack("empty", {}, 22050);
    CHECK(!empty.warnings.empty() && empty.grid.bpm == 0, "empty handled");
    std::vector<float> silence(22050 * 3, 0.0f);
    auto sil = analyzeTrack("silence", silence, 22050);
    CHECK(sil.silenceRatio > 0.9, "silence detected");

    // ---- Fingerprint enrol + recognise excerpt (gain change + noise) ----
    FingerprintIndex index;
    auto fpA = enrollFingerprint("synth-11", track.samples, track.sampleRate);
    auto fpB = enrollFingerprint("synth-99", trackB.samples, trackB.sampleRate);
    CHECK(fpA.landmarks.size() > 100, "landmarks enrolled");
    index.add(fpA); index.add(fpB);
    CHECK(index.size() == 2 && index.contains("synth-11"), "index contents");
    // Serialise round-trip.
    Fingerprint restored; std::string err;
    CHECK(deserializeFingerprint(serializeFingerprint(fpA), restored, err), "fp roundtrip");
    CHECK(restored.landmarks.size() == fpA.landmarks.size() &&
          restored.contentDigest == fpA.contentDigest, "fp roundtrip fidelity");
    CHECK(!deserializeFingerprint("garbage", restored, err) && !err.empty(), "fp rejects garbage");

    int recognised = 0, trials = 0, falseAccept = 0, impostorTrials = 0;
    for (double startSec : {8.0, 20.0, 30.0}) {
        std::size_t s0 = std::size_t(startSec * track.sampleRate);
        std::size_t n = std::size_t(6.0 * track.sampleRate);
        std::vector<float> excerpt(track.samples.begin() + s0, track.samples.begin() + s0 + n);
        std::uint64_t rs = 12345;
        for (float& v : excerpt) {  // gain 0.5 + light noise
            rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17;
            double u = (rs >> 11) * (1.0 / 9007199254740992.0);
            v = v * 0.5f + float((u - 0.5) * 0.02);
        }
        auto res = index.query(excerpt, track.sampleRate);
        ++trials;
        std::printf("query@%.0fs state=%d top=%s votes=%zu score=%.3f pos=%.2f\n", startSec,
                    int(res.state),
                    res.candidates.empty() ? "-" : res.candidates[0].trackId.c_str(),
                    res.candidates.empty() ? std::size_t(0) : res.candidates[0].votes,
                    res.candidates.empty() ? 0.0 : res.candidates[0].score,
                    res.candidates.empty() ? -1.0 : res.candidates[0].positionSec);
        if (res.state == RecognitionState::Recognized &&
            !res.candidates.empty() && res.candidates[0].trackId == "synth-11") {
            ++recognised;
            CHECK_NEAR(res.candidates[0].positionSec, startSec, 1.0, "position estimate");
        }
    }
    for (std::uint64_t seed : {555ull, 777ull}) {  // unenrolled impostors
        SyntheticSpec is; is.seed = seed; is.bpm = 122; is.rootHz = 130.8;
        auto imp = generateSyntheticTrack(is);
        std::size_t s0 = std::size_t(15.0 * imp.sampleRate);
        std::vector<float> excerpt(imp.samples.begin() + s0,
                                   imp.samples.begin() + s0 + std::size_t(6.0 * imp.sampleRate));
        auto res = index.query(excerpt, imp.sampleRate);
        ++impostorTrials;
        std::printf("impostor seed=%llu state=%d top=%s votes=%zu score=%.3f\n",
                    (unsigned long long)seed, int(res.state),
                    res.candidates.empty() ? "-" : res.candidates[0].trackId.c_str(),
                    res.candidates.empty() ? std::size_t(0) : res.candidates[0].votes,
                    res.candidates.empty() ? 0.0 : res.candidates[0].score);
        if (res.state == RecognitionState::Recognized) ++falseAccept;
    }
    metrics["fingerprint_recall"] = trials ? double(recognised) / trials : 0;
    metrics["fingerprint_false_accept"] =
        impostorTrials ? double(falseAccept) / impostorTrials : 0;
    CHECK(index.remove("synth-99") && index.size() == 1, "index remove");

    // ---- Show proposal + session undo/redo/teach ----
    ProposalOptions po; po.maxStrobeHz = 10.0;  // must clamp to 3
    auto proposal = proposeShow(a, po);
    CHECK(!proposal.cues.empty(), "cues proposed");
    bool strobeOk = true, sorted = true;
    for (std::size_t i = 0; i < proposal.cues.size(); ++i) {
        if (proposal.cues[i].strobeHz > 3.0) strobeOk = false;
        if (i && proposal.cues[i].timeSec < proposal.cues[i - 1].timeSec) sorted = false;
        CHECK(!proposal.cues[i].rationale.empty(), "cue rationale present");
    }
    CHECK(strobeOk, "strobe hard-capped at 3Hz");
    CHECK(sorted, "cues time-sorted");
    CHECK(!proposal.warnings.empty(), "clamp warning surfaced");
    std::printf("%s", explainProposal(proposal).c_str());
    ProposalSession session(proposal);
    CHECK(session.applyAll() && session.appliedCues().size() == proposal.cues.size(), "apply all");
    CHECK(!session.applyAll(), "double apply rejected");
    CHECK(session.undo() && session.appliedCues().empty(), "undo");
    CHECK(session.redo() && session.appliedCues().size() == proposal.cues.size(), "redo");
    CHECK(session.rejectCue(proposal.cues[0].id), "reject cue (teach)");
    CHECK(session.teachLog().size() >= 4, "teach log recorded");
    CHECK(!session.applyCue("no-such-cue"), "unknown cue rejected");

    // ---- Sync state machine: direct transitions ----
    {
        RecognitionSync sync;
        CHECK(sync.state() == SyncState::Unknown, "starts unknown");
        CHECK(sync.predictedPositionSec(0) == -1, "no prediction unknown");
        for (int i = 0; i < 6; ++i)
            sync.observe({i * 0.5, "t1", 10.0 + i * 0.5, 0.9, 1.0});
        CHECK(sync.state() == SyncState::Locked, "locks after consistent obs");
        CHECK_NEAR(sync.predictedPositionSec(3.0), 13.0, 0.2, "prediction advances");
        // Tempo change keeps lock, position continuous.
        sync.onEvent({PlaybackEventKind::TempoChange, 3.0, 0, 1.08, ""});
        CHECK(sync.state() == SyncState::Locked, "tempo change keeps lock");
        sync.observe({3.5, "t1", 13.0 + 0.5 * 1.08, 0.9, 1.08});
        CHECK(sync.state() == SyncState::Locked, "locked at new tempo");
        // Pause freezes prediction; resume continues.
        sync.onEvent({PlaybackEventKind::Pause, 4.0, 0, 1.08, ""});
        double frozen = sync.predictedPositionSec(9.0);
        CHECK_NEAR(frozen, sync.predictedPositionSec(4.0), 1e-9, "pause freezes");
        sync.onEvent({PlaybackEventKind::Resume, 9.0, 0, 1.08, ""});
        CHECK(sync.predictedPositionSec(10.0) > frozen, "resume advances");
        // Known seek -> Reacquire -> re-lock at target.
        sync.onEvent({PlaybackEventKind::Seek, 10.0, 60.0, 1.08, ""});
        CHECK(sync.state() == SyncState::Reacquire, "seek -> reacquire");
        for (int i = 0; i < 5; ++i)
            sync.observe({10.5 + i * 0.5, "t1", 60.0 + (0.5 + i * 0.5) * 1.08, 0.9, 1.08});
        CHECK(sync.state() == SyncState::Locked, "re-locks after seek");
        CHECK_NEAR(sync.predictedPositionSec(13.0), 60.0 + 3.0 * 1.08, 0.3, "seek position");
        // Silence -> Reacquire -> Unknown.
        sync.tick(20.0);
        CHECK(sync.state() == SyncState::Reacquire, "silence -> reacquire");
        sync.tick(40.0);
        CHECK(sync.state() == SyncState::Unknown, "reacquire timeout -> unknown");
        std::printf("sync explain: %s\n", sync.explain().c_str());
    }
    // Low confidence never locks.
    {
        RecognitionSync sync;
        for (int i = 0; i < 10; ++i)
            sync.observe({i * 0.5, "t1", 5.0 + i * 0.5, 0.2, 1.0});
        CHECK(sync.state() != SyncState::Locked, "low confidence no lock");
    }

    // ---- Sync simulation: seek + loop + tempo + mix + dropout ----
    {
        SimulationSpec sim;
        sim.durationSec = 60;
        sim.events = {
            {PlaybackEventKind::TempoChange, 10.0, 0, 1.06, ""},
            {PlaybackEventKind::Seek, 20.0, 90.0, 1.06, ""},
            {PlaybackEventKind::LoopWrap, 30.0, 82.0, 1.06, ""},
            {PlaybackEventKind::MixStart, 40.0, 0, 1.0, "incoming-track"},
            {PlaybackEventKind::MixEnd, 48.0, 0, 1.0, ""},
        };
        sim.dropoutWindows = {{14.0, 15.0}};
        auto res = runSyncSimulation(sim);
        std::printf("sim lock=%.1fs mae=%.3f max=%.3f locks=%d reacq=%d final=%s/%s\n",
                    res.lockLatencySec, res.positionMaeSec, res.maxPositionErrorSec,
                    res.lockCount, res.reacquireCount, toString(res.finalState),
                    res.finalTrackId.c_str());
        for (auto& tr : res.transitions)
            std::printf("  t=%.1f %s->%s (%s)\n", tr.tMonoSec, toString(tr.from),
                        toString(tr.to), tr.reason.c_str());
        CHECK(res.lockLatencySec >= 0 && res.lockLatencySec <= 3.0, "sim locks fast");
        CHECK(res.positionMaeSec >= 0 && res.positionMaeSec < 0.15, "sim MAE small");
        CHECK(res.finalState == SyncState::Locked, "sim ends locked");
        CHECK(res.finalTrackId == "incoming-track", "mix hands over to incoming");
        metrics["sync_lock_latency_sec"] = res.lockLatencySec;
        metrics["sync_position_mae_sec"] = res.positionMaeSec;
        // Seek reacquire time: seek at 20 -> next Locked transition.
        double seekReacquire = -1;
        for (auto& tr : res.transitions)
            if (tr.tMonoSec >= 20.0 && tr.to == SyncState::Locked) {
                seekReacquire = tr.tMonoSec - 20.0; break;
            }
        CHECK(seekReacquire >= 0, "seek reacquired");
        metrics["seek_reacquire_sec"] = seekReacquire;
    }

    // ---- Dataset pipeline ----
    {
        DatasetPipeline pipe;
        std::vector<DatasetItem> items;
        for (int i = 0; i < 40; ++i) {
            DatasetItem it;
            it.id = "item-" + std::to_string(i);
            it.sourceId = "synthetic-generator";
            it.groupId = "track-" + std::to_string(i / 4);  // 4 clips per track
            it.license = License::SyntheticOwn;
            it.provenance = "generated in-repo, seed recorded";
            it.contentHash = "hash-" + std::to_string(i);
            it.durationSec = 6;
            items.push_back(it);
        }
        DatasetItem bad = items[0]; bad.id = "bad-licence"; bad.license = License::Unknown;
        bad.contentHash = "hash-bad";
        DatasetItem noConsent = items[0]; noConsent.id = "bad-consent";
        noConsent.license = License::ConsentedPrivate; noConsent.consent = false;
        noConsent.contentHash = "hash-bad2";
        DatasetItem dup = items[0]; dup.id = "dup";  // same contentHash
        items.push_back(bad); items.push_back(noConsent); items.push_back(dup);
        auto rep = pipe.ingest(items);
        CHECK(rep.accepted == 40 && rep.quarantined == 2 && rep.duplicates == 1,
              "ingest gating counts");
        pipe.assignSplits(42);
        auto counts = pipe.splitCounts();
        std::printf("splits train=%zu val=%zu test=%zu version=%s\n",
                    counts["train"], counts["val"], counts["test"], pipe.version().c_str());
        CHECK(counts["train"] > counts["test"], "train largest");
        CHECK(counts["train"] + counts["val"] + counts["test"] == 40, "all assigned");
        CHECK(!pipe.hasLeakage(), "no group leakage across splits");
        // Deterministic splits + version.
        DatasetPipeline pipe2;
        pipe2.ingest(std::vector<DatasetItem>(items.begin(), items.begin() + 40));
        pipe2.assignSplits(42);
        CHECK(pipe.version() == pipe2.version(), "version deterministic");
        CHECK(pipe.manifestJson().find("\"leakage\": false") != std::string::npos,
              "manifest reports leakage false");
        CHECK(licenseFromString("cc-by") == License::CCBY, "licence parse");
    }

    // ---- Evaluation harness vs targets (honest) ----
    auto results = evaluateAgainstTargets(metrics);
    std::printf("%s", evaluationReportText(results,
        "synthetic tracks + simulated sync only").c_str());
    // A missing metric is reported, never passed.
    auto partial = evaluateAgainstTargets({});
    CHECK(!partial[0].measured && !partial[0].passed, "unmeasured != pass");

    std::printf("track tests: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

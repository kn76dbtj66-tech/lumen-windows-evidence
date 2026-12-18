// LUMEN audio6 — session facade: stereo PCM (+ optional room IR) in,
// one snapshot with preview-only Director intents out. No DMX/network output.
#pragma once
#include "lumen/audio6/room.hpp"
#include "lumen/audio6/setlist.hpp"
#include "lumen/audio6/spatial.hpp"
#include "lumen/audio6/transcription.hpp"
#include <string>
#include <vector>

namespace lumen::audio6 {

struct DirectorIntent6 {
    std::string kind;    // e.g. "melody-follow", "wide-wash", "mono-safe"
    double confidence01 = 0;
    std::string reason;  // explainability: why this was suggested
    bool previewOnly = true;
};

struct Session6Snapshot {
    std::vector<NoteEvent6> notes;
    NoteStats noteStats;
    StereoMetrics stereo;
    DelayEstimate delay;
    double azimuthDeg = 0;
    StemSet stems;
    TrackFeatures6 timbre;
    MoodScores mood;
    bool hasRoom = false;
    RoomAnalysis room;
    std::vector<EqSuggestion> eqSuggestions;
    std::vector<DirectorIntent6> intents;
};

struct Session6Config {
    double micSpacingM = 0.17; // head-width default for azimuth
    TranscriptionOptions transcription;
    bool extractStems = true;
};

class Session6 {
public:
    explicit Session6(Session6Config cfg = {}) : cfg_(cfg) {}
    // Analyse one stereo buffer (equal lengths; shorter side wins).
    Session6Snapshot analyze(std::span<const float> left, std::span<const float> right,
                             int sampleRate,
                             std::span<const float> roomIr = {}) const;
    std::string diagnosticsJson(const Session6Snapshot& snap) const;
    std::string explain(const Session6Snapshot& snap) const;
private:
    Session6Config cfg_;
};

std::vector<DirectorIntent6> suggestIntents6(const Session6Snapshot& snap);

} // namespace lumen::audio6

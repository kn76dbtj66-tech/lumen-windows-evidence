#include "lumen/audio6/session.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace lumen::audio6 {

std::vector<DirectorIntent6> suggestIntents6(const Session6Snapshot& s) {
    std::vector<DirectorIntent6> out;
    if (s.stereo.silent) {
        out.push_back({"hold-safe", 0.9, "input silent: hold a safe house look", true});
        return out;
    }
    if (s.stereo.phaseRisk)
        out.push_back({"mono-safe", 0.85,
                       "negative L/R correlation: avoid wide stereo-reactive looks, "
                       "mono systems will cancel", true});
    if (s.noteStats.count > 0 && s.noteStats.maxPolyphony <= 2)
        out.push_back({"melody-follow", 0.7,
                       "sparse melodic line detected: a single moving beam can follow it", true});
    if (s.noteStats.maxPolyphony >= 4)
        out.push_back({"chord-wash", 0.65,
                       "dense harmony detected: broad wash fits better than chases", true});
    if (s.stereo.width01 > 0.35)
        out.push_back({"wide-wash", 0.6, "wide stereo image: mirror it with a wide stage look", true});
    if (s.mood.dominant == "driving" || s.mood.dominant == "tense")
        out.push_back({"high-energy", s.mood.confidence01,
                       "mood heuristic says " + s.mood.dominant + ": faster, tighter looks", true});
    if (s.mood.dominant == "chill" || s.mood.dominant == "dark")
        out.push_back({"low-energy", s.mood.confidence01,
                       "mood heuristic says " + s.mood.dominant + ": slow fades, deep colours", true});
    if (s.hasRoom && feedbackRisk01(s.room) > 0.5)
        out.push_back({"room-caution", 0.75,
                       "room feedback risk is high: suggest EQ notches before raising gain", true});
    if (out.empty())
        out.push_back({"follow-energy", 0.4,
                       "no strong melodic/spatial cue: follow overall energy", true});
    std::sort(out.begin(), out.end(), [](const DirectorIntent6& a, const DirectorIntent6& b) {
        return a.confidence01 > b.confidence01;
    });
    return out;
}

Session6Snapshot Session6::analyze(std::span<const float> left, std::span<const float> right,
                                   int sampleRate, std::span<const float> roomIr) const {
    Session6Snapshot s;
    const std::size_t n = std::min(left.size(), right.size());
    if (n == 0 || sampleRate <= 0) {
        s.intents = suggestIntents6(s);
        return s;
    }
    const auto l = left.first(n), r = right.first(n);
    std::vector<float> mono(n);
    for (std::size_t i = 0; i < n; ++i) mono[i] = 0.5f * (l[i] + r[i]);
    s.notes = transcribeMono(mono, sampleRate, cfg_.transcription);
    s.noteStats = noteStats(s.notes, double(n) / sampleRate);
    s.stereo = stereoMetrics(l, r);
    s.delay = gccPhatDelay(l, r, sampleRate);
    s.azimuthDeg = azimuthDegrees(s.delay.lagSec, cfg_.micSpacingM);
    if (cfg_.extractStems) s.stems = extractStems(l, r, sampleRate);
    s.timbre = timbreFromPcm(mono, sampleRate, "live");
    s.timbre.vocal01 = std::clamp(s.stems.centerEnergy01, 0.0, 1.0);
    s.timbre.bass01 = std::clamp(std::max(s.timbre.bass01, s.stems.bassEnergy01), 0.0, 1.0);
    s.mood = classifyMood(s.timbre);
    if (!roomIr.empty()) {
        s.room = analyzeImpulseResponse(roomIr, sampleRate);
        s.hasRoom = s.room.valid;
        if (s.hasRoom) s.eqSuggestions = suggestRoomEq(s.room);
    }
    s.intents = suggestIntents6(s);
    return s;
}

std::string Session6::diagnosticsJson(const Session6Snapshot& s) const {
    std::ostringstream os;
    char buf[640];
    std::snprintf(buf, sizeof buf,
                  "{\"notes\":%d,\"max_polyphony\":%d,\"correlation\":%.3f,\"width\":%.3f,"
                  "\"balance\":%.3f,\"mono_loss_db\":%.2f,\"delay_samples\":%.2f,"
                  "\"azimuth_deg\":%.1f,\"mood\":\"%s\",\"center_energy\":%.3f,"
                  "\"bass_energy\":%.3f,\"intents\":[",
                  s.noteStats.count, s.noteStats.maxPolyphony, s.stereo.correlation,
                  s.stereo.width01, s.stereo.balance01, s.stereo.monoLossDb,
                  s.delay.lagSamples, s.azimuthDeg, s.mood.dominant.c_str(),
                  s.stems.centerEnergy01, s.stems.bassEnergy01);
    os << buf;
    for (std::size_t i = 0; i < s.intents.size(); ++i) {
        if (i) os << ",";
        os << "{\"kind\":\"" << s.intents[i].kind << "\",\"confidence\":"
           << s.intents[i].confidence01 << ",\"preview_only\":true}";
    }
    os << "]}";
    return os.str();
}

std::string Session6::explain(const Session6Snapshot& s) const {
    std::string out = explainTranscription(s.notes) + " " +
                      explainSpatial(s.stereo, s.delay) + " Mood: " + s.mood.dominant + ".";
    if (s.hasRoom) out += " " + explainRoom(s.room);
    if (!s.intents.empty())
        out += " Top suggestion (preview only): " + s.intents[0].kind + " — " + s.intents[0].reason + ".";
    return out;
}

} // namespace lumen::audio6

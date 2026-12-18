// LUMEN audio6 — note transcription depth (above audio5 spectral/harmony).
// Heuristic, dependency-free: per-note Goertzel analysis with harmonic
// suppression + hysteresis segmentation. Preview/analysis only; no output.
#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio6 {

struct NoteEvent6 {
    int midi = 60;
    double startSec = 0.0;
    double endSec = 0.0;
    double velocity01 = 0.0;   // peak level, normalised to loudest note
    double confidence01 = 0.0; // mean frame score vs. segmentation threshold
    double cents = 0.0;        // reserved: 0 = on-pitch (estimator is bin-based)
    double durationSec() const { return endSec - startSec; }
};

struct TranscriptionOptions {
    int minMidi = 36;          // C2
    int maxMidi = 96;          // C7
    int frameSize = 2048;
    int hopSize = 512;
    double relativeThreshold = 0.18; // of the loudest note-frame score
    double absoluteFloor = 1e-4;     // mean-square-ish floor; silence => no notes
    double minDurationSec = 0.06;
    double mergeGapSec = 0.07;       // bridge dropouts shorter than this
    int maxPolyphony = 8;            // strongest notes kept per frame
};

// Transcribe mono PCM. Empty/invalid input => empty result (never throws).
std::vector<NoteEvent6> transcribeMono(std::span<const float> mono, int sampleRate,
                                       TranscriptionOptions opt = {});

// ---- note-list utilities (pure, undo-friendly value semantics) -------------
std::vector<NoteEvent6> mergeOverlapping(std::vector<NoteEvent6> notes,
                                         double gapSec = 0.0);
std::vector<NoteEvent6> filterNotes(const std::vector<NoteEvent6>& notes,
                                    int minMidi, int maxMidi,
                                    double minDurationSec, double minVelocity01);
std::vector<NoteEvent6> transposeNotes(std::vector<NoteEvent6> notes, int semitones);
// Snap starts (and optionally ends) to a beat grid; strength 0..1 blends.
std::vector<NoteEvent6> quantizeNotes(std::vector<NoteEvent6> notes, double bpm,
                                      double firstBeatSec = 0.0,
                                      int subdivisionsPerBeat = 4,
                                      double strength01 = 1.0, bool quantizeEnds = false);

struct NoteStats {
    int count = 0;
    int minMidi = -1, maxMidi = -1;
    int maxPolyphony = 0;
    double meanPolyphony = 0.0;
    double notesPerSecond = 0.0;
    double meanDurationSec = 0.0;
    double meanVelocity01 = 0.0;
    std::vector<int> pitchClassHistogram; // 12, index 0=C
};
NoteStats noteStats(const std::vector<NoteEvent6>& notes, double spanSec = 0.0);

// ---- interchange ------------------------------------------------------------
std::string notesToCsv(const std::vector<NoteEvent6>& notes);
std::vector<NoteEvent6> notesFromCsv(const std::string& csv, std::string* error = nullptr);
std::string notesToJson(const std::vector<NoteEvent6>& notes);

// Standard MIDI File (format 0, one track, PPQ 480, tempo meta-event).
// Returns empty bytes on invalid bpm. parseMidi reads format 0/1 note on/off
// (running status supported) back into seconds at the file's tempo.
std::vector<std::uint8_t> writeMidi(const std::vector<NoteEvent6>& notes, double bpm = 120.0);
std::vector<NoteEvent6> parseMidi(std::span<const std::uint8_t> bytes,
                                  std::string* error = nullptr);

std::string explainTranscription(const std::vector<NoteEvent6>& notes);

} // namespace lumen::audio6

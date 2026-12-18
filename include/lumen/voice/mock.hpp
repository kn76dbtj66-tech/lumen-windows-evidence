#pragma once
// Deterministic mocks for the voice slice: tests and UI previews run the
// full push-to-talk / wake / TTS flow with no microphone, model or network.
// Also used to prove the privacy gates (e.g. a Cloud-locality mock must be
// refused by VoiceController).
#include "lumen/voice/voice.hpp"

#include <deque>
#include <string>
#include <vector>

namespace lumen::voice::mock {

class MockStt : public ISpeechToText {
public:
    Locality localityValue = Locality::Local;
    bool availableValue = true;
    std::deque<SttResult> script;   // consumed in order; then defaultResult
    SttResult defaultResult{true, "accendi le luci", 0.92, "it", ""};
    int calls = 0;
    std::size_t lastAudioSamples = 0;
    std::string lastLanguageHint;

    std::string name() const override { return "mock-stt"; }
    Locality locality() const override { return localityValue; }
    bool available() const override { return availableValue; }
    SttResult transcribe(const AudioBuffer& audio,
                         const std::string& languageHint) override {
        ++calls;
        lastAudioSamples = audio.samples.size();
        lastLanguageHint = languageHint;
        if (!availableValue) return {false, "", 0.0, "", "model not installed"};
        if (!script.empty()) {
            SttResult r = script.front();
            script.pop_front();
            return r;
        }
        return defaultResult;
    }
};

class MockTts : public ITextToSpeech {
public:
    Locality localityValue = Locality::Local;
    bool availableValue = true;
    std::vector<std::string> spoken;  // every synthesized text, in order
    int cancelCalls = 0;

    std::string name() const override { return "mock-tts"; }
    Locality locality() const override { return localityValue; }
    bool available() const override { return availableValue; }
    TtsResult synthesize(const std::string& text,
                         const std::string&) override {
        if (!availableValue) return {false, {}, "voice not installed"};
        spoken.push_back(text);
        // 60 ms of quiet tone per character: duration scales with text.
        AudioBuffer audio;
        audio.samples.assign(text.size() * 960, 800);
        return {true, std::move(audio), ""};
    }
    void cancel() override { ++cancelCalls; }
};

class MockWakeWord : public IWakeWordDetector {
public:
    Locality localityValue = Locality::Local;
    bool availableValue = true;
    std::deque<double> scriptedConfidences;  // one per process() call
    int processCalls = 0;
    int resetCalls = 0;

    std::string name() const override { return "mock-wake"; }
    Locality locality() const override { return localityValue; }
    bool available() const override { return availableValue; }
    std::optional<WakeEvent> process(const AudioFrame& frame) override {
        ++processCalls;
        if (!availableValue || scriptedConfidences.empty())
            return std::nullopt;
        double c = scriptedConfidences.front();
        scriptedConfidences.pop_front();
        if (c <= 0.0) return std::nullopt;
        return WakeEvent{c, frame.timestampMs};
    }
    void reset() override { ++resetCalls; }
};

class MockMicrophone : public IMicrophone {
public:
    bool startSucceeds = true;
    int startCalls = 0;
    int stopCalls = 0;
    bool start() override {
        ++startCalls;
        capturing_ = startSucceeds;
        return capturing_;
    }
    void stop() override {
        ++stopCalls;
        capturing_ = false;
    }
    bool capturing() const override { return capturing_; }
private:
    bool capturing_ = false;
};

// Helpers to synthesize frames for tests/previews.
inline AudioFrame toneFrame(int durationMs, std::int16_t amplitude = 6000,
                            std::int64_t timestampMs = 0) {
    AudioFrame f;
    f.timestampMs = timestampMs;
    f.samples.assign(static_cast<std::size_t>(durationMs) *
                         kCanonicalSampleRateHz / 1000,
                     amplitude);
    return f;
}
inline AudioFrame silenceFrame(int durationMs, std::int64_t timestampMs = 0) {
    return toneFrame(durationMs, 0, timestampMs);
}

}  // namespace lumen::voice::mock

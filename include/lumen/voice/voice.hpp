#pragma once
// LUMEN optional voice interface (voice slice) — design + model only.
//
// Voice is an OPTIONAL, OFF-BY-DEFAULT input/output channel in front of the
// existing conversational layer (lumen::converse): speech -> text -> the same
// deterministic grammar/safety gates as typed text. Voice never emits intents
// directly and has no path to physical output (demo mode, SAFETY.md).
//
// Privacy contract (non-negotiable, enforced in code, not just documented):
//  - Disabled by default. The microphone is opened ONLY while push-to-talk is
//    held, or while the explicitly consented wake-word mode is armed.
//  - Wake word is optional and OFF by default; enabling it requires an
//    explicit consent flag at runtime, every session (a persisted setting
//    alone never re-arms the microphone).
//  - LOCAL ONLY: STT/TTS/wake providers must declare Locality::Local; the
//    controller refuses to register a cloud provider. No audio or transcript
//    ever leaves the machine; there is no telemetry.
//  - Audio buffers are wiped after transcription; nothing is retained unless
//    retainAudio / retainTranscript are explicitly turned on (default off).
//  - The audit log is content-free: states, durations, counts — never audio,
//    never transcript text.
//
// Real engines (later slices, all local/offline, zero-cost):
//  - STT: whisper.cpp (small/base quantized) or Vosk, 16 kHz mono PCM16.
//  - TTS: Piper (local neural) or eSpeak-NG fallback.
//  - Wake: openWakeWord / Porcupine-style local keyword spotter, or the
//    energy+VAD gate here feeding a tiny local classifier.
// This slice ships the abstractions, the push-to-talk state machine, VAD,
// endpointing, privacy gates and mocks so the whole flow is testable with
// no microphone, no model and no network.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace lumen::voice {

// ================================ audio ===================================
// Canonical capture format for STT/wake: 16 kHz, mono, signed 16-bit PCM.
inline constexpr int kCanonicalSampleRateHz = 16000;

struct AudioFrame {
    std::vector<std::int16_t> samples;  // interleaved if channels > 1
    int sampleRateHz = kCanonicalSampleRateHz;
    int channels = 1;
    std::int64_t timestampMs = 0;
    std::size_t frameCount() const;     // samples per channel
    double durationMs() const;
    bool isCanonical() const;           // 16 kHz mono
};
struct AudioBuffer {
    std::vector<std::int16_t> samples;  // mono PCM16
    int sampleRateHz = kCanonicalSampleRateHz;
    double durationMs() const;
    void wipe();                        // overwrite + clear (privacy)
    bool empty() const { return samples.empty(); }
};
// Downmix to mono; sample rate is preserved (resampling is the capture
// backend's job — a non-canonical rate is reported, never silently used).
AudioBuffer toMono(const AudioFrame& frame);
double rmsLevel(const std::vector<std::int16_t>& samples);   // 0..1
double peakLevel(const std::vector<std::int16_t>& samples);  // 0..1

// Energy VAD with hangover, for wake-mode endpointing and silence rejection.
struct VadConfig {
    double speechRmsThreshold = 0.02;  // ~ -34 dBFS
    int hangoverFrames = 3;            // frames kept "speech" after energy drops
};
class VoiceActivityDetector {
public:
    explicit VoiceActivityDetector(VadConfig cfg = {}) : cfg_(cfg) {}
    bool process(const AudioFrame& frame);  // true = speech (incl. hangover)
    void reset();
    bool inSpeech() const { return hangover_ > 0; }
private:
    VadConfig cfg_;
    int hangover_ = 0;
};

// ============================ providers ===================================
enum class Locality { Local, Cloud };
const char* toString(Locality l);

struct SttResult {
    bool ok = false;
    std::string text;
    double confidence = 0.0;   // 0..1
    std::string language;      // detected/used, e.g. "it"
    std::string error;         // set when !ok
};
struct TtsResult {
    bool ok = false;
    AudioBuffer audio;         // synthesized PCM (played by the app layer)
    std::string error;
};
struct WakeEvent {
    double confidence = 0.0;
    std::int64_t timestampMs = 0;
};

class ISpeechToText {
public:
    virtual ~ISpeechToText() = default;
    virtual std::string name() const = 0;
    virtual Locality locality() const = 0;
    virtual bool available() const = 0;  // model present + loaded
    virtual SttResult transcribe(const AudioBuffer& audio,
                                 const std::string& languageHint) = 0;
};
class ITextToSpeech {
public:
    virtual ~ITextToSpeech() = default;
    virtual std::string name() const = 0;
    virtual Locality locality() const = 0;
    virtual bool available() const = 0;
    virtual TtsResult synthesize(const std::string& text,
                                 const std::string& voiceId) = 0;
    virtual void cancel() {}
};
class IWakeWordDetector {
public:
    virtual ~IWakeWordDetector() = default;
    virtual std::string name() const = 0;
    virtual Locality locality() const = 0;
    virtual bool available() const = 0;
    virtual std::optional<WakeEvent> process(const AudioFrame& frame) = 0;
    virtual void reset() {}
};
// Capture backend abstraction: the controller is the only thing that may
// start/stop it, which is what makes "mic open only while talking" auditable.
class IMicrophone {
public:
    virtual ~IMicrophone() = default;
    virtual bool start() = 0;
    virtual void stop() = 0;
    virtual bool capturing() const = 0;
};

// Null providers: the shipping default when no local model is installed.
// Voice then reports "unavailable" honestly instead of pretending.
class NullStt : public ISpeechToText {
public:
    std::string name() const override { return "null-stt"; }
    Locality locality() const override { return Locality::Local; }
    bool available() const override { return false; }
    SttResult transcribe(const AudioBuffer&, const std::string&) override;
};
class NullTts : public ITextToSpeech {
public:
    std::string name() const override { return "null-tts"; }
    Locality locality() const override { return Locality::Local; }
    bool available() const override { return false; }
    TtsResult synthesize(const std::string&, const std::string&) override;
};
class NullWakeWord : public IWakeWordDetector {
public:
    std::string name() const override { return "null-wake"; }
    Locality locality() const override { return Locality::Local; }
    bool available() const override { return false; }
    std::optional<WakeEvent> process(const AudioFrame&) override {
        return std::nullopt;
    }
};

// ============================== config ====================================
struct VoiceConfig {
    bool enabled = false;            // master switch, OFF by default
    bool wakeWordEnabled = false;    // optional, OFF by default
    std::string wakePhrase = "lumen";
    double wakeThreshold = 0.85;     // min detector confidence to trigger
    bool ttsEnabled = true;          // spoken replies (only if voice enabled)
    std::string language = "it";     // STT hint / TTS voice language
    std::string voiceId;             // TTS voice, empty = provider default
    int maxUtteranceMs = 15000;      // hard cap per utterance
    int minUtteranceMs = 250;        // shorter = accidental tap, discarded
    int wakeSilenceTimeoutMs = 1200; // endpointing silence in wake mode
    int wakeListenTimeoutMs = 8000;  // no speech after wake -> back to armed
    double minSttConfidence = 0.45;  // below: ask to repeat, emit nothing
    bool retainAudio = false;        // privacy: default retain nothing
    bool retainTranscript = false;
    std::size_t maxTtsChars = 600;   // spoken replies are short by design
};
// Returns "" when valid, else a human-readable reason.
std::string validateConfig(const VoiceConfig& cfg);
// key=value persistence (no JSON dependency). Parsing is strict about types
// and ranges; unknown keys are ignored. NOTE: wakeWordEnabled is serialized
// as a *preference* only — loading it never arms the mic (see controller).
std::string configToSettings(const VoiceConfig& cfg);
std::optional<VoiceConfig> configFromSettings(const std::string& text,
                                              std::string* error = nullptr);

// =========================== state machine ================================
enum class VoiceState {
    Disabled,      // master switch off; mic closed
    Idle,          // enabled, mic closed, waiting for push-to-talk
    WakeListening, // wake mode armed (consented); mic open, detector only
    Listening,     // capturing an utterance (PTT held or post-wake)
    Processing,    // STT running on the captured buffer
    Speaking,      // TTS reply synthesized/playing
    Error,         // recoverable; acknowledge() -> Idle/Disabled
};
const char* toString(VoiceState s);
enum class UtteranceSource { PushToTalk, WakeWord };
const char* toString(UtteranceSource s);

struct TranscriptEvent {
    std::string text;
    double confidence = 0.0;
    std::string language;
    UtteranceSource source = UtteranceSource::PushToTalk;
    // Destructive/show-critical wording (blackout, strobe, output, ...) must
    // go through the converse confirmation turn; flagging here lets the UI
    // show "confirm?" before anything is applied. Blackout-to-safe is still
    // flagged: the converse layer decides, voice only warns.
    bool requiresConfirmation = false;
};
bool transcriptRequiresConfirmation(const std::string& text);  // it + en

// Content-free audit: what happened, never what was said.
struct AuditEntry {
    std::int64_t timestampMs = 0;
    VoiceState from = VoiceState::Disabled;
    VoiceState to = VoiceState::Disabled;
    std::string event;  // e.g. "ptt_press", "stt_ok", "wake_rejected_low_conf"
};
struct PrivacyReport {
    bool micCurrentlyOpen = false;
    std::int64_t micOpenTotalMs = 0;
    int utterancesCaptured = 0;
    int utterancesTranscribed = 0;
    int wakeTriggers = 0;
    int wakeRejected = 0;
    std::size_t audioBytesRetained = 0;  // 0 unless retainAudio opted in
    bool transcriptRetained = false;
    bool cloudUsed = false;              // structurally always false
    bool wakeWordArmed = false;
};

struct OpResult {
    bool ok = false;
    std::string error;  // set when !ok; state is unchanged on failure
    static OpResult success() { return {true, ""}; }
    static OpResult fail(std::string e) { return {false, std::move(e)}; }
};

class VoiceController {
public:
    // Providers are non-owning; any may be nullptr (feature unavailable).
    VoiceController(VoiceConfig cfg, ISpeechToText* stt, ITextToSpeech* tts,
                    IWakeWordDetector* wake, IMicrophone* mic);

    VoiceState state() const { return state_; }
    const VoiceConfig& config() const { return cfg_; }
    const std::vector<AuditEntry>& auditLog() const { return audit_; }
    PrivacyReport privacyReport(std::int64_t nowMs) const;
    // Retained data accessors: empty unless the matching retain* opt-in is on.
    const AudioBuffer& retainedAudio() const { return retainedAudio_; }
    const std::string& retainedTranscript() const { return retainedTranscript_; }
    std::string lastError() const { return lastError_; }

    std::function<void(VoiceState, VoiceState)> onStateChanged;
    std::function<void(const TranscriptEvent&)> onTranscript;
    std::function<void(const AudioBuffer&)> onSpeechAudio;  // TTS playback
    std::function<void(const std::string&)> onError;

    // Registration-time privacy gate (also applied in the constructor):
    // a cloud provider is refused, always. Returns "" or the reason.
    static std::string providerRejection(Locality locality, const char* kind);

    OpResult setEnabled(bool on, std::int64_t nowMs);
    // Wake mode needs BOTH config preference and explicit per-session
    // consent; consent=false (or a persisted setting alone) never arms it.
    OpResult setWakeWordArmed(bool arm, bool explicitConsent,
                              std::int64_t nowMs);
    OpResult pressPushToTalk(std::int64_t nowMs);    // barge-in from Speaking
    OpResult releasePushToTalk(std::int64_t nowMs);  // -> Processing -> Idle
    OpResult cancel(std::int64_t nowMs);             // discard, wipe buffer
    OpResult acknowledgeError(std::int64_t nowMs);
    // Feed captured audio. Only accepted in Listening / WakeListening;
    // frames arriving in any other state are dropped (mic should be closed).
    OpResult feedAudio(const AudioFrame& frame, std::int64_t nowMs);
    // Timer tick: enforces max utterance / wake timeouts.
    OpResult tick(std::int64_t nowMs);
    OpResult speak(const std::string& text, std::int64_t nowMs);
    OpResult stopSpeaking(std::int64_t nowMs);
    // Playback finished (app layer callback): Speaking -> Idle/WakeListening.
    OpResult speechFinished(std::int64_t nowMs);

private:
    OpResult transition(VoiceState to, const char* event, std::int64_t nowMs);
    OpResult finishUtterance(std::int64_t nowMs, const char* event);
    void openMic(std::int64_t nowMs);
    void closeMic(std::int64_t nowMs);
    VoiceState restingState() const;  // Idle or WakeListening

    VoiceConfig cfg_;
    ISpeechToText* stt_;
    ITextToSpeech* tts_;
    IWakeWordDetector* wake_;
    IMicrophone* mic_;
    VoiceState state_ = VoiceState::Disabled;
    bool wakeArmed_ = false;
    AudioBuffer buffer_;
    VoiceActivityDetector vad_;
    bool heardSpeech_ = false;
    std::int64_t listenStartMs_ = 0;
    std::int64_t lastSpeechMs_ = 0;
    UtteranceSource source_ = UtteranceSource::PushToTalk;
    std::int64_t micOpenSinceMs_ = -1;
    std::int64_t micOpenTotalMs_ = 0;
    int utterancesCaptured_ = 0;
    int utterancesTranscribed_ = 0;
    int wakeTriggers_ = 0;
    int wakeRejected_ = 0;
    AudioBuffer retainedAudio_;
    std::string retainedTranscript_;
    std::string lastError_;
    std::vector<AuditEntry> audit_;
};

}  // namespace lumen::voice

// LUMEN optional voice interface — see include/lumen/voice/voice.hpp.
#include "lumen/voice/voice.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>
#include <utility>

namespace lumen::voice {
namespace {

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(
                            static_cast<unsigned char>(c)));
    return s;
}
std::string trim(const std::string& s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}
bool parseBool(const std::string& v, bool& out) {
    if (v == "1" || v == "true") { out = true; return true; }
    if (v == "0" || v == "false") { out = false; return true; }
    return false;
}
bool parseInt(const std::string& v, int& out) {
    try {
        std::size_t used = 0;
        int n = std::stoi(v, &used);
        if (used != v.size()) return false;
        out = n;
        return true;
    } catch (...) { return false; }
}
bool parseDouble(const std::string& v, double& out) {
    try {
        std::size_t used = 0;
        double n = std::stod(v, &used);
        if (used != v.size() || !std::isfinite(n)) return false;
        out = n;
        return true;
    } catch (...) { return false; }
}

}  // namespace

// ================================ audio ===================================
std::size_t AudioFrame::frameCount() const {
    return channels > 0 ? samples.size() / static_cast<std::size_t>(channels)
                        : 0;
}
double AudioFrame::durationMs() const {
    return sampleRateHz > 0
               ? 1000.0 * static_cast<double>(frameCount()) / sampleRateHz
               : 0.0;
}
bool AudioFrame::isCanonical() const {
    return sampleRateHz == kCanonicalSampleRateHz && channels == 1;
}
double AudioBuffer::durationMs() const {
    return sampleRateHz > 0
               ? 1000.0 * static_cast<double>(samples.size()) / sampleRateHz
               : 0.0;
}
void AudioBuffer::wipe() {
    std::fill(samples.begin(), samples.end(), std::int16_t{0});
    samples.clear();
    samples.shrink_to_fit();
}
AudioBuffer toMono(const AudioFrame& frame) {
    AudioBuffer out;
    out.sampleRateHz = frame.sampleRateHz;
    if (frame.channels <= 1) {
        out.samples = frame.samples;
        return out;
    }
    out.samples.resize(frame.frameCount());
    for (std::size_t i = 0; i < out.samples.size(); ++i) {
        std::int32_t sum = 0;
        for (int c = 0; c < frame.channels; ++c)
            sum += frame.samples[i * static_cast<std::size_t>(frame.channels) +
                                 static_cast<std::size_t>(c)];
        out.samples[i] = static_cast<std::int16_t>(sum / frame.channels);
    }
    return out;
}
double rmsLevel(const std::vector<std::int16_t>& samples) {
    if (samples.empty()) return 0.0;
    double acc = 0.0;
    for (std::int16_t s : samples) {
        double v = s / 32768.0;
        acc += v * v;
    }
    return std::sqrt(acc / static_cast<double>(samples.size()));
}
double peakLevel(const std::vector<std::int16_t>& samples) {
    std::int32_t peak = 0;
    for (std::int16_t s : samples)
        peak = std::max(peak, std::abs(static_cast<std::int32_t>(s)));
    return peak / 32768.0;
}
bool VoiceActivityDetector::process(const AudioFrame& frame) {
    if (rmsLevel(toMono(frame).samples) >= cfg_.speechRmsThreshold)
        hangover_ = cfg_.hangoverFrames + 1;
    if (hangover_ > 0) {
        --hangover_;
        return true;
    }
    return false;
}
void VoiceActivityDetector::reset() { hangover_ = 0; }

// ============================ providers ===================================
const char* toString(Locality l) {
    return l == Locality::Local ? "local" : "cloud";
}
SttResult NullStt::transcribe(const AudioBuffer&, const std::string&) {
    return {false, "", 0.0, "", "no local speech-to-text model installed"};
}
TtsResult NullTts::synthesize(const std::string&, const std::string&) {
    return {false, {}, "no local text-to-speech voice installed"};
}

// ============================== config ====================================
std::string validateConfig(const VoiceConfig& c) {
    if (c.wakePhrase.empty() || c.wakePhrase.size() > 40)
        return "wake phrase must be 1..40 characters";
    if (c.wakeThreshold < 0.5 || c.wakeThreshold > 0.99)
        return "wake threshold must be 0.50..0.99";
    if (c.language.empty() || c.language.size() > 8)
        return "language must be a short code (e.g. it, en)";
    if (c.maxUtteranceMs < 1000 || c.maxUtteranceMs > 60000)
        return "max utterance must be 1..60 s";
    if (c.minUtteranceMs < 50 || c.minUtteranceMs >= c.maxUtteranceMs)
        return "min utterance must be >=50 ms and below max";
    if (c.wakeSilenceTimeoutMs < 300 || c.wakeSilenceTimeoutMs > 5000)
        return "wake silence timeout must be 0.3..5 s";
    if (c.wakeListenTimeoutMs < 1000 || c.wakeListenTimeoutMs > 30000)
        return "wake listen timeout must be 1..30 s";
    if (c.minSttConfidence < 0.0 || c.minSttConfidence > 0.95)
        return "min STT confidence must be 0..0.95";
    if (c.maxTtsChars < 20 || c.maxTtsChars > 2000)
        return "max TTS chars must be 20..2000";
    return "";
}

std::string configToSettings(const VoiceConfig& c) {
    std::ostringstream os;
    os << "# LUMEN voice settings (local only; wake word needs per-session"
          " consent)\n";
    os << "enabled=" << c.enabled << "\n";
    os << "wake_word_enabled=" << c.wakeWordEnabled << "\n";
    os << "wake_phrase=" << c.wakePhrase << "\n";
    os << "wake_threshold=" << c.wakeThreshold << "\n";
    os << "tts_enabled=" << c.ttsEnabled << "\n";
    os << "language=" << c.language << "\n";
    os << "voice_id=" << c.voiceId << "\n";
    os << "max_utterance_ms=" << c.maxUtteranceMs << "\n";
    os << "min_utterance_ms=" << c.minUtteranceMs << "\n";
    os << "wake_silence_timeout_ms=" << c.wakeSilenceTimeoutMs << "\n";
    os << "wake_listen_timeout_ms=" << c.wakeListenTimeoutMs << "\n";
    os << "min_stt_confidence=" << c.minSttConfidence << "\n";
    os << "retain_audio=" << c.retainAudio << "\n";
    os << "retain_transcript=" << c.retainTranscript << "\n";
    os << "max_tts_chars=" << c.maxTtsChars << "\n";
    return os.str();
}

std::optional<VoiceConfig> configFromSettings(const std::string& text,
                                              std::string* error) {
    VoiceConfig c;
    std::istringstream in(text);
    std::string line;
    auto fail = [&](const std::string& why) {
        if (error) *error = why;
        return std::optional<VoiceConfig>{};
    };
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        std::size_t eq = line.find('=');
        if (eq == std::string::npos) return fail("bad settings line: " + line);
        std::string key = trim(line.substr(0, eq));
        std::string val = trim(line.substr(eq + 1));
        bool b; int i; double d;
        if (key == "enabled") { if (!parseBool(val, b)) return fail(key); c.enabled = b; }
        else if (key == "wake_word_enabled") { if (!parseBool(val, b)) return fail(key); c.wakeWordEnabled = b; }
        else if (key == "wake_phrase") c.wakePhrase = val;
        else if (key == "wake_threshold") { if (!parseDouble(val, d)) return fail(key); c.wakeThreshold = d; }
        else if (key == "tts_enabled") { if (!parseBool(val, b)) return fail(key); c.ttsEnabled = b; }
        else if (key == "language") c.language = val;
        else if (key == "voice_id") c.voiceId = val;
        else if (key == "max_utterance_ms") { if (!parseInt(val, i)) return fail(key); c.maxUtteranceMs = i; }
        else if (key == "min_utterance_ms") { if (!parseInt(val, i)) return fail(key); c.minUtteranceMs = i; }
        else if (key == "wake_silence_timeout_ms") { if (!parseInt(val, i)) return fail(key); c.wakeSilenceTimeoutMs = i; }
        else if (key == "wake_listen_timeout_ms") { if (!parseInt(val, i)) return fail(key); c.wakeListenTimeoutMs = i; }
        else if (key == "min_stt_confidence") { if (!parseDouble(val, d)) return fail(key); c.minSttConfidence = d; }
        else if (key == "retain_audio") { if (!parseBool(val, b)) return fail(key); c.retainAudio = b; }
        else if (key == "retain_transcript") { if (!parseBool(val, b)) return fail(key); c.retainTranscript = b; }
        else if (key == "max_tts_chars") { if (!parseInt(val, i)) return fail(key); c.maxTtsChars = static_cast<std::size_t>(i); }
        // Unknown keys ignored (forward compatibility).
    }
    if (std::string why = validateConfig(c); !why.empty()) return fail(why);
    return c;
}

// =========================== state machine ================================
const char* toString(VoiceState s) {
    switch (s) {
        case VoiceState::Disabled: return "disabled";
        case VoiceState::Idle: return "idle";
        case VoiceState::WakeListening: return "wake-listening";
        case VoiceState::Listening: return "listening";
        case VoiceState::Processing: return "processing";
        case VoiceState::Speaking: return "speaking";
        case VoiceState::Error: return "error";
    }
    return "?";
}
const char* toString(UtteranceSource s) {
    return s == UtteranceSource::PushToTalk ? "push-to-talk" : "wake-word";
}

bool transcriptRequiresConfirmation(const std::string& text) {
    const std::string t = lower(text);
    static const char* kCritical[] = {
        "blackout", "buio totale", "strobe", "strobo", "stroboscop",
        "dmx output", "uscita dmx", "enable output", "abilita uscita",
        "spegni tutto", "turn off everything", "all off",
        "laser", "pyro", "pirotecn", "fuoco", "fire",
    };
    for (const char* k : kCritical)
        if (t.find(k) != std::string::npos) return true;
    return false;
}

std::string VoiceController::providerRejection(Locality locality,
                                               const char* kind) {
    if (locality == Locality::Cloud)
        return std::string(kind) +
               " provider is cloud-based; LUMEN voice is local-only";
    return "";
}

VoiceController::VoiceController(VoiceConfig cfg, ISpeechToText* stt,
                                 ITextToSpeech* tts, IWakeWordDetector* wake,
                                 IMicrophone* mic)
    : cfg_(std::move(cfg)), stt_(stt), tts_(tts), wake_(wake), mic_(mic) {
    // Privacy gate at registration: cloud providers are dropped, not used.
    if (stt_ && stt_->locality() == Locality::Cloud) {
        lastError_ = providerRejection(Locality::Cloud, "STT");
        stt_ = nullptr;
    }
    if (tts_ && tts_->locality() == Locality::Cloud) {
        lastError_ = providerRejection(Locality::Cloud, "TTS");
        tts_ = nullptr;
    }
    if (wake_ && wake_->locality() == Locality::Cloud) {
        lastError_ = providerRejection(Locality::Cloud, "wake-word");
        wake_ = nullptr;
    }
    // Starts Disabled with wake disarmed regardless of persisted config:
    // the app must call setEnabled / setWakeWordArmed explicitly.
}

VoiceState VoiceController::restingState() const {
    return wakeArmed_ ? VoiceState::WakeListening : VoiceState::Idle;
}

OpResult VoiceController::transition(VoiceState to, const char* event,
                                     std::int64_t nowMs) {
    VoiceState from = state_;
    state_ = to;
    audit_.push_back({nowMs, from, to, event});
    if (onStateChanged) onStateChanged(from, to);
    return OpResult::success();
}

void VoiceController::openMic(std::int64_t nowMs) {
    if (micOpenSinceMs_ >= 0) return;
    if (mic_ && !mic_->capturing()) mic_->start();
    if (!mic_ || mic_->capturing()) micOpenSinceMs_ = nowMs;
}
void VoiceController::closeMic(std::int64_t nowMs) {
    if (mic_ && mic_->capturing()) mic_->stop();
    if (micOpenSinceMs_ >= 0) {
        micOpenTotalMs_ += std::max<std::int64_t>(0, nowMs - micOpenSinceMs_);
        micOpenSinceMs_ = -1;
    }
}

PrivacyReport VoiceController::privacyReport(std::int64_t nowMs) const {
    PrivacyReport r;
    r.micCurrentlyOpen = micOpenSinceMs_ >= 0;
    r.micOpenTotalMs = micOpenTotalMs_ +
        (r.micCurrentlyOpen ? std::max<std::int64_t>(0, nowMs - micOpenSinceMs_)
                            : 0);
    r.utterancesCaptured = utterancesCaptured_;
    r.utterancesTranscribed = utterancesTranscribed_;
    r.wakeTriggers = wakeTriggers_;
    r.wakeRejected = wakeRejected_;
    r.audioBytesRetained = retainedAudio_.samples.size() * sizeof(std::int16_t);
    r.transcriptRetained = !retainedTranscript_.empty();
    r.cloudUsed = false;
    r.wakeWordArmed = wakeArmed_;
    return r;
}

OpResult VoiceController::setEnabled(bool on, std::int64_t nowMs) {
    if (on) {
        if (state_ != VoiceState::Disabled)
            return OpResult::fail("voice already enabled");
        if (std::string why = validateConfig(cfg_); !why.empty())
            return OpResult::fail(why);
        bool anyProvider = (stt_ && stt_->available()) ||
                           (tts_ && tts_->available());
        if (!anyProvider)
            return OpResult::fail(
                "no local voice model installed (STT/TTS unavailable)");
        cfg_.enabled = true;
        return transition(VoiceState::Idle, "enable", nowMs);
    }
    if (state_ == VoiceState::Disabled)
        return OpResult::fail("voice already disabled");
    if (state_ == VoiceState::Speaking && tts_) tts_->cancel();
    buffer_.wipe();
    wakeArmed_ = false;
    closeMic(nowMs);
    cfg_.enabled = false;
    return transition(VoiceState::Disabled, "disable", nowMs);
}

OpResult VoiceController::setWakeWordArmed(bool arm, bool explicitConsent,
                                           std::int64_t nowMs) {
    if (!arm) {
        if (!wakeArmed_) return OpResult::fail("wake word not armed");
        if (state_ == VoiceState::Listening)
            return OpResult::fail("utterance in progress; cancel first");
        wakeArmed_ = false;
        if (state_ == VoiceState::WakeListening) {
            closeMic(nowMs);
            return transition(VoiceState::Idle, "wake_disarm", nowMs);
        }
        audit_.push_back({nowMs, state_, state_, "wake_disarm"});
        return OpResult::success();
    }
    if (state_ != VoiceState::Idle)
        return OpResult::fail("enable voice (idle) before arming wake word");
    if (!cfg_.wakeWordEnabled)
        return OpResult::fail("wake word is off in settings");
    if (!explicitConsent)
        return OpResult::fail(
            "wake word needs explicit per-session consent (mic stays open)");
    if (!wake_ || !wake_->available())
        return OpResult::fail("no local wake-word model installed");
    wakeArmed_ = true;
    wake_->reset();
    openMic(nowMs);
    if (mic_ && !mic_->capturing()) {
        wakeArmed_ = false;
        lastError_ = "microphone failed to start";
        transition(VoiceState::Error, "mic_error", nowMs);
        return OpResult::fail(lastError_);
    }
    return transition(VoiceState::WakeListening, "wake_arm", nowMs);
}

OpResult VoiceController::pressPushToTalk(std::int64_t nowMs) {
    if (state_ == VoiceState::Speaking) {  // barge-in: human always wins
        if (tts_) tts_->cancel();
        audit_.push_back({nowMs, state_, state_, "barge_in"});
    } else if (state_ != VoiceState::Idle &&
               state_ != VoiceState::WakeListening) {
        return OpResult::fail(std::string("push-to-talk not available in ") +
                              toString(state_));
    }
    if (!stt_ || !stt_->available())
        return OpResult::fail("no local speech-to-text model installed");
    source_ = UtteranceSource::PushToTalk;
    buffer_.wipe();
    vad_.reset();
    heardSpeech_ = false;
    listenStartMs_ = lastSpeechMs_ = nowMs;
    openMic(nowMs);
    if (mic_ && !mic_->capturing()) {
        lastError_ = "microphone failed to start";
        transition(VoiceState::Error, "mic_error", nowMs);
        return OpResult::fail(lastError_);
    }
    return transition(VoiceState::Listening, "ptt_press", nowMs);
}

OpResult VoiceController::releasePushToTalk(std::int64_t nowMs) {
    if (state_ != VoiceState::Listening ||
        source_ != UtteranceSource::PushToTalk)
        return OpResult::fail("push-to-talk is not held");
    return finishUtterance(nowMs, "ptt_release");
}

OpResult VoiceController::cancel(std::int64_t nowMs) {
    if (state_ == VoiceState::Speaking) return stopSpeaking(nowMs);
    if (state_ != VoiceState::Listening)
        return OpResult::fail("nothing to cancel");
    buffer_.wipe();
    if (!wakeArmed_) closeMic(nowMs);
    return transition(restingState(), "cancel", nowMs);
}

OpResult VoiceController::acknowledgeError(std::int64_t nowMs) {
    if (state_ != VoiceState::Error) return OpResult::fail("no error");
    lastError_.clear();
    if (!cfg_.enabled) return transition(VoiceState::Disabled, "ack", nowMs);
    if (wakeArmed_) openMic(nowMs);
    return transition(restingState(), "ack", nowMs);
}

OpResult VoiceController::feedAudio(const AudioFrame& frame,
                                   std::int64_t nowMs) {
    if (state_ == VoiceState::WakeListening) {
        if (!wake_) return OpResult::fail("wake detector missing");
        std::optional<WakeEvent> ev = wake_->process(frame);
        if (!ev) return OpResult::success();
        if (ev->confidence < cfg_.wakeThreshold) {
            ++wakeRejected_;
            audit_.push_back({nowMs, state_, state_,
                              "wake_rejected_low_confidence"});
            return OpResult::success();
        }
        ++wakeTriggers_;
        source_ = UtteranceSource::WakeWord;
        buffer_.wipe();
        vad_.reset();
        heardSpeech_ = false;
        listenStartMs_ = lastSpeechMs_ = nowMs;
        return transition(VoiceState::Listening, "wake_trigger", nowMs);
    }
    if (state_ != VoiceState::Listening)
        return OpResult::fail("audio dropped: not listening (mic closed)");
    if (frame.sampleRateHz != kCanonicalSampleRateHz)
        return OpResult::fail(
            "capture must be 16 kHz PCM16 (resample in backend)");
    AudioBuffer mono = toMono(frame);
    buffer_.samples.insert(buffer_.samples.end(), mono.samples.begin(),
                           mono.samples.end());
    if (vad_.process(frame)) {
        heardSpeech_ = true;
        lastSpeechMs_ = nowMs;
    }
    if (buffer_.durationMs() >= cfg_.maxUtteranceMs)
        return finishUtterance(nowMs, "max_utterance");
    return OpResult::success();
}

OpResult VoiceController::tick(std::int64_t nowMs) {
    if (state_ != VoiceState::Listening) return OpResult::success();
    if (nowMs - listenStartMs_ >= cfg_.maxUtteranceMs)
        return finishUtterance(nowMs, "max_utterance");
    if (source_ == UtteranceSource::WakeWord) {
        if (heardSpeech_ &&
            nowMs - lastSpeechMs_ >= cfg_.wakeSilenceTimeoutMs)
            return finishUtterance(nowMs, "wake_endpoint");
        if (!heardSpeech_ &&
            nowMs - listenStartMs_ >= cfg_.wakeListenTimeoutMs) {
            buffer_.wipe();
            return transition(VoiceState::WakeListening, "wake_timeout",
                              nowMs);
        }
    }
    return OpResult::success();
}

OpResult VoiceController::finishUtterance(std::int64_t nowMs,
                                          const char* event) {
    const double durMs = buffer_.durationMs();
    if (durMs < cfg_.minUtteranceMs || !heardSpeech_) {
        buffer_.wipe();
        if (!wakeArmed_) closeMic(nowMs);
        transition(restingState(), "utterance_discarded", nowMs);
        return OpResult::fail(durMs < cfg_.minUtteranceMs
                                  ? "utterance too short, discarded"
                                  : "silence only, discarded");
    }
    ++utterancesCaptured_;
    closeMic(nowMs);  // mic closed while processing: capture window is over
    transition(VoiceState::Processing, event, nowMs);
    if (!stt_ || !stt_->available()) {
        buffer_.wipe();
        lastError_ = "no local speech-to-text model installed";
        transition(VoiceState::Error, "stt_unavailable", nowMs);
        if (onError) onError(lastError_);
        return OpResult::fail(lastError_);
    }
    SttResult r = stt_->transcribe(buffer_, cfg_.language);
    if (cfg_.retainAudio) retainedAudio_ = buffer_;
    buffer_.wipe();  // always: the working copy never survives transcription
    if (!r.ok) {
        lastError_ = r.error.empty() ? "speech recognition failed" : r.error;
        transition(VoiceState::Error, "stt_error", nowMs);
        if (onError) onError(lastError_);
        return OpResult::fail(lastError_);
    }
    std::string text = trim(r.text);
    if (text.empty() || r.confidence < cfg_.minSttConfidence) {
        if (wakeArmed_) openMic(nowMs);
        transition(restingState(), "stt_low_confidence", nowMs);
        lastError_ = "not understood, please repeat";
        if (onError) onError(lastError_);
        return OpResult::fail(lastError_);
    }
    ++utterancesTranscribed_;
    retainedTranscript_ = cfg_.retainTranscript ? text : "";
    TranscriptEvent ev;
    ev.text = text;
    ev.confidence = r.confidence;
    ev.language = r.language.empty() ? cfg_.language : r.language;
    ev.source = source_;
    ev.requiresConfirmation = transcriptRequiresConfirmation(text);
    if (wakeArmed_) openMic(nowMs);
    transition(restingState(), "stt_ok", nowMs);
    if (onTranscript) onTranscript(ev);  // may call speak(): state is resting
    return OpResult::success();
}

OpResult VoiceController::speak(const std::string& text, std::int64_t nowMs) {
    if (state_ != VoiceState::Idle && state_ != VoiceState::WakeListening)
        return OpResult::fail(std::string("cannot speak in ") +
                              toString(state_));
    if (!cfg_.ttsEnabled) return OpResult::fail("spoken replies are off");
    if (!tts_ || !tts_->available())
        return OpResult::fail("no local text-to-speech voice installed");
    std::string t = trim(text);
    if (t.empty()) return OpResult::fail("nothing to speak");
    if (t.size() > cfg_.maxTtsChars) {  // truncate at a word boundary
        std::size_t cut = t.rfind(' ', cfg_.maxTtsChars);
        t = t.substr(0, cut == std::string::npos ? cfg_.maxTtsChars : cut) +
            "...";
    }
    closeMic(nowMs);  // never listen to our own voice (feedback/wake loop)
    transition(VoiceState::Speaking, "tts_start", nowMs);
    TtsResult r = tts_->synthesize(t, cfg_.voiceId);
    if (!r.ok) {
        lastError_ = r.error.empty() ? "speech synthesis failed" : r.error;
        transition(VoiceState::Error, "tts_error", nowMs);
        if (onError) onError(lastError_);
        return OpResult::fail(lastError_);
    }
    if (onSpeechAudio) onSpeechAudio(r.audio);
    return OpResult::success();
}

OpResult VoiceController::stopSpeaking(std::int64_t nowMs) {
    if (state_ != VoiceState::Speaking)
        return OpResult::fail("not speaking");
    if (tts_) tts_->cancel();
    if (wakeArmed_) openMic(nowMs);
    return transition(restingState(), "tts_stop", nowMs);
}

OpResult VoiceController::speechFinished(std::int64_t nowMs) {
    if (state_ != VoiceState::Speaking)
        return OpResult::fail("not speaking");
    if (wakeArmed_) openMic(nowMs);
    return transition(restingState(), "tts_finished", nowMs);
}

}  // namespace lumen::voice

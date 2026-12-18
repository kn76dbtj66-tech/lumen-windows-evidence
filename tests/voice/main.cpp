// Tests for LUMEN optional voice interface (mocks only: no mic/model/net).
// Run from repo root:
//   g++ -std=c++20 -O2 -Wall -Wextra -I include tests/voice/main.cpp
//       src/voice/voice.cpp -o /tmp/voice_tests && /tmp/voice_tests
// (CMake integration: add src/voice/*.cpp to lumen_core and `voice` to the
//  test-suite list — CMakeLists.txt is outside this slice.)
#include "lumen/voice/mock.hpp"
#include "lumen/voice/voice.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace lumen::voice;
namespace {
int checks = 0, failures = 0;
void check(bool ok, const std::string& what) {
    ++checks;
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) ++failures;
}
struct Rig {
    mock::MockStt stt;
    mock::MockTts tts;
    mock::MockWakeWord wake;
    mock::MockMicrophone mic;
    VoiceController ctl;
    std::vector<TranscriptEvent> transcripts;
    std::vector<std::string> errors;
    explicit Rig(VoiceConfig cfg = {})
        : ctl(cfg, &stt, &tts, &wake, &mic) {
        ctl.onTranscript = [this](const TranscriptEvent& e) {
            transcripts.push_back(e);
        };
        ctl.onError = [this](const std::string& e) { errors.push_back(e); };
    }
    // One full push-to-talk utterance of `ms` tone starting at t.
    OpResult say(std::int64_t t, int ms = 800) {
        OpResult r = ctl.pressPushToTalk(t);
        if (!r.ok) return r;
        ctl.feedAudio(mock::toneFrame(ms, 6000, t), t + ms);
        return ctl.releasePushToTalk(t + ms);
    }
};
VoiceConfig wakeCfg() {
    VoiceConfig c;
    c.wakeWordEnabled = true;
    return c;
}
}  // namespace

int main() {
    // --- defaults: everything off, nothing retained ---
    {
        VoiceConfig c;
        check(!c.enabled && !c.wakeWordEnabled && !c.retainAudio &&
                  !c.retainTranscript,
              "defaults: voice+wake off, retain nothing");
        check(validateConfig(c).empty(), "default config valid");
        VoiceConfig bad = c; bad.wakeThreshold = 0.1;
        check(!validateConfig(bad).empty(), "wake threshold range enforced");
        bad = c; bad.minUtteranceMs = bad.maxUtteranceMs;
        check(!validateConfig(bad).empty(), "min<max utterance enforced");
    }
    // --- audio helpers / VAD ---
    {
        auto tone = mock::toneFrame(100, 16384);
        check(tone.isCanonical() && std::abs(tone.durationMs() - 100) < 1,
              "canonical frame duration");
        check(rmsLevel(tone.samples) > 0.49 && peakLevel(tone.samples) > 0.49,
              "rms/peak of half-scale tone");
        AudioFrame stereo; stereo.channels = 2;
        stereo.samples = {1000, 3000, -1000, -3000};
        auto mono = toMono(stereo);
        check(mono.samples.size() == 2 && mono.samples[0] == 2000 &&
                  mono.samples[1] == -2000,
              "stereo downmix");
        VoiceActivityDetector vad;
        check(vad.process(tone), "VAD: tone is speech");
        check(vad.process(mock::silenceFrame(50)), "VAD: hangover holds");
        vad.reset();
        check(!vad.process(mock::silenceFrame(50)), "VAD: silence after reset");
    }
    // --- disabled by default: no mic, no PTT, frames dropped ---
    {
        Rig r;
        check(r.ctl.state() == VoiceState::Disabled, "starts disabled");
        check(!r.ctl.pressPushToTalk(0).ok, "PTT refused while disabled");
        check(!r.ctl.feedAudio(mock::toneFrame(100), 0).ok,
              "audio dropped while disabled");
        check(r.mic.startCalls == 0 && !r.mic.capturing(),
              "mic never opened while disabled");
        check(r.ctl.setEnabled(true, 0).ok &&
                  r.ctl.state() == VoiceState::Idle,
              "explicit enable -> idle (mic still closed)");
        check(!r.mic.capturing(), "mic closed in idle");
    }
    // --- enable refused with no local model (honest unavailable) ---
    {
        NullStt stt; NullTts tts; NullWakeWord wake; mock::MockMicrophone mic;
        VoiceController ctl({}, &stt, &tts, &wake, &mic);
        check(!ctl.setEnabled(true, 0).ok &&
                  ctl.state() == VoiceState::Disabled,
              "no local model -> enable refused, stays disabled");
    }
    // --- cloud providers refused at registration (privacy gate) ---
    {
        Rig r;
        r.stt.localityValue = Locality::Cloud;  // after ctor: see below
        mock::MockStt cloudStt; cloudStt.localityValue = Locality::Cloud;
        mock::MockTts cloudTts; cloudTts.localityValue = Locality::Cloud;
        mock::MockWakeWord cloudWake; cloudWake.localityValue = Locality::Cloud;
        mock::MockMicrophone mic;
        VoiceController ctl(wakeCfg(), &cloudStt, &cloudTts, &cloudWake, &mic);
        check(!ctl.lastError().empty(), "cloud provider rejection recorded");
        check(!ctl.setEnabled(true, 0).ok,
              "cloud-only providers cannot enable voice");
        check(!VoiceController::providerRejection(Locality::Cloud, "STT")
                   .empty() &&
                  VoiceController::providerRejection(Locality::Local, "STT")
                      .empty(),
              "providerRejection: cloud refused, local ok");
    }
    // --- happy-path push-to-talk ---
    {
        Rig r;
        r.ctl.setEnabled(true, 0);
        check(r.say(1000).ok, "PTT utterance succeeds");
        check(r.transcripts.size() == 1 &&
                  r.transcripts[0].text == "accendi le luci" &&
                  r.transcripts[0].source == UtteranceSource::PushToTalk &&
                  !r.transcripts[0].requiresConfirmation,
              "transcript emitted with source, no confirmation flag");
        check(r.stt.calls == 1 && r.stt.lastLanguageHint == "it",
              "STT called once with language hint");
        check(r.ctl.state() == VoiceState::Idle && !r.mic.capturing(),
              "back to idle, mic closed after release");
        auto rep = r.ctl.privacyReport(5000);
        check(rep.utterancesTranscribed == 1 && rep.audioBytesRetained == 0 &&
                  !rep.transcriptRetained && !rep.cloudUsed &&
                  rep.micOpenTotalMs == 800,
              "privacy report: nothing retained, mic-open time accounted");
        check(r.ctl.retainedAudio().empty() &&
                  r.ctl.retainedTranscript().empty(),
              "no retained audio/transcript by default");
        bool auditClean = true;
        for (auto& a : r.ctl.auditLog())
            auditClean &= a.event.find("luci") == std::string::npos;
        check(auditClean && !r.ctl.auditLog().empty(),
              "audit log is content-free");
    }
    // --- invalid transitions / discards ---
    {
        Rig r;
        r.ctl.setEnabled(true, 0);
        check(!r.ctl.releasePushToTalk(0).ok, "release without press refused");
        check(r.ctl.pressPushToTalk(0).ok && !r.ctl.pressPushToTalk(10).ok,
              "double press refused");
        r.ctl.feedAudio(mock::toneFrame(100), 100);
        check(!r.ctl.releasePushToTalk(100).ok && r.stt.calls == 0,
              "too-short utterance discarded, STT not called");
        r.ctl.pressPushToTalk(1000);
        r.ctl.feedAudio(mock::silenceFrame(800), 1800);
        check(!r.ctl.releasePushToTalk(1800).ok && r.stt.calls == 0,
              "silence-only utterance discarded");
        r.ctl.pressPushToTalk(2000);
        r.ctl.feedAudio(mock::toneFrame(800), 2800);
        check(r.ctl.cancel(2800).ok && r.stt.calls == 0 &&
                  r.ctl.state() == VoiceState::Idle && !r.mic.capturing(),
              "cancel discards + wipes, mic closed");
        // Non-canonical capture rejected, still listening.
        r.ctl.pressPushToTalk(3000);
        AudioFrame wrong = mock::toneFrame(100);
        wrong.sampleRateHz = 44100;
        check(!r.ctl.feedAudio(wrong, 3100).ok &&
                  r.ctl.state() == VoiceState::Listening,
              "44.1 kHz frame rejected (backend must resample)");
        r.ctl.cancel(3200);
        // Max utterance auto-finishes via feedAudio.
        VoiceConfig c; c.maxUtteranceMs = 1000;
        Rig r2(c);
        r2.ctl.setEnabled(true, 0);
        r2.ctl.pressPushToTalk(0);
        check(r2.ctl.feedAudio(mock::toneFrame(1200), 1200).ok &&
                  r2.transcripts.size() == 1 &&
                  r2.ctl.state() == VoiceState::Idle,
              "max utterance length auto-finishes");
    }
    // --- STT error / low confidence: nothing emitted ---
    {
        Rig r;
        r.ctl.setEnabled(true, 0);
        r.stt.script.push_back({false, "", 0.0, "", "model crashed"});
        check(!r.say(0).ok && r.ctl.state() == VoiceState::Error &&
                  r.transcripts.empty() && !r.mic.capturing(),
              "STT error -> Error state, mic closed, no transcript");
        check(r.ctl.acknowledgeError(1000).ok &&
                  r.ctl.state() == VoiceState::Idle,
              "acknowledge error -> idle");
        r.stt.script.push_back({true, "forse qualcosa", 0.20, "it", ""});
        check(!r.say(2000).ok && r.transcripts.empty() &&
                  r.ctl.state() == VoiceState::Idle,
              "low-confidence transcript withheld (ask to repeat)");
    }
    // --- confirmation flagging (it/en, show-critical wording) ---
    {
        check(transcriptRequiresConfirmation("fai blackout totale") &&
                  transcriptRequiresConfirmation("metti lo strobo a 10 hz") &&
                  transcriptRequiresConfirmation("enable DMX output") &&
                  transcriptRequiresConfirmation("spegni tutto"),
              "critical wording flagged for confirmation");
        check(!transcriptRequiresConfirmation("accendi le luci blu") &&
                  !transcriptRequiresConfirmation("dimmer al cinquanta"),
              "ordinary wording not flagged");
        Rig r;
        r.ctl.setEnabled(true, 0);
        r.stt.defaultResult.text = "fai blackout";
        r.say(0);
        check(r.transcripts.size() == 1 &&
                  r.transcripts[0].requiresConfirmation,
              "flag carried on transcript event");
    }
    // --- wake word: off by default, consent-gated, threshold, endpointing ---
    {
        Rig r;  // wakeWordEnabled=false in config
        r.ctl.setEnabled(true, 0);
        check(!r.ctl.setWakeWordArmed(true, true, 0).ok,
              "wake refused when off in settings");
        Rig w(wakeCfg());
        w.ctl.setEnabled(true, 0);
        check(!w.ctl.setWakeWordArmed(true, false, 0).ok &&
                  !w.mic.capturing(),
              "wake refused without explicit consent, mic stays closed");
        check(w.ctl.setWakeWordArmed(true, true, 0).ok &&
                  w.ctl.state() == VoiceState::WakeListening &&
                  w.mic.capturing(),
              "consented wake arm -> wake-listening, mic open");
        w.wake.scriptedConfidences = {0.50, 0.95};  // below, then above 0.85
        w.ctl.feedAudio(mock::toneFrame(100), 100);
        check(w.ctl.state() == VoiceState::WakeListening,
              "low-confidence wake rejected");
        w.ctl.feedAudio(mock::toneFrame(100), 200);
        check(w.ctl.state() == VoiceState::Listening,
              "confident wake -> listening");
        w.ctl.feedAudio(mock::toneFrame(600), 800);       // speech
        check(w.ctl.tick(800 + 1300).ok, "silence endpoint tick");
        check(w.transcripts.size() == 1 &&
                  w.transcripts[0].source == UtteranceSource::WakeWord &&
                  w.ctl.state() == VoiceState::WakeListening &&
                  w.mic.capturing(),
              "wake utterance transcribed, re-armed");
        auto rep = w.ctl.privacyReport(3000);
        check(rep.wakeTriggers == 1 && rep.wakeRejected == 1 &&
                  rep.wakeWordArmed,
              "privacy report counts wake triggers/rejections");
        // No speech after wake -> timeout back to armed, nothing emitted.
        w.wake.scriptedConfidences = {0.99};
        w.ctl.feedAudio(mock::toneFrame(100), 4000);
        w.ctl.tick(4000 + 9000);
        check(w.ctl.state() == VoiceState::WakeListening &&
                  w.transcripts.size() == 1,
              "wake with no speech times out, no transcript");
        check(w.ctl.setWakeWordArmed(false, false, 14000).ok &&
                  w.ctl.state() == VoiceState::Idle && !w.mic.capturing(),
              "disarm -> idle, mic closed");
    }
    // --- TTS: speak, truncation, barge-in, wake feedback guard ---
    {
        Rig r;
        r.ctl.setEnabled(true, 0);
        std::size_t heard = 0;
        r.ctl.onSpeechAudio = [&](const AudioBuffer& a) {
            heard = a.samples.size();
        };
        check(r.ctl.speak("Pronto.", 0).ok &&
                  r.ctl.state() == VoiceState::Speaking && heard > 0,
              "speak synthesizes audio");
        check(!r.ctl.speak("ancora", 10).ok, "speak while speaking refused");
        check(r.ctl.pressPushToTalk(100).ok && r.tts.cancelCalls == 1 &&
                  r.ctl.state() == VoiceState::Listening,
              "PTT barges in over TTS");
        r.ctl.cancel(200);
        std::string longText(900, 'a');
        longText[500] = ' ';
        VoiceConfig c; c.maxTtsChars = 600;
        Rig r2(c);
        r2.ctl.setEnabled(true, 0);
        r2.ctl.speak(longText, 0);
        check(r2.tts.spoken.size() == 1 && r2.tts.spoken[0].size() <= 603,
              "long TTS text truncated");
        check(r2.ctl.speechFinished(1000).ok &&
                  r2.ctl.state() == VoiceState::Idle,
              "speechFinished -> idle");
        VoiceConfig noTts; noTts.ttsEnabled = false;
        Rig r3(noTts);
        r3.ctl.setEnabled(true, 0);
        check(!r3.ctl.speak("ciao", 0).ok, "TTS off in settings refused");
        // In wake mode the mic closes while speaking (no self-trigger).
        Rig w(wakeCfg());
        w.ctl.setEnabled(true, 0);
        w.ctl.setWakeWordArmed(true, true, 0);
        w.ctl.speak("Fatto.", 100);
        check(!w.mic.capturing(), "mic closed while speaking in wake mode");
        w.ctl.speechFinished(1000);
        check(w.ctl.state() == VoiceState::WakeListening && w.mic.capturing(),
              "mic reopens after speaking in wake mode");
    }
    // --- disable from anywhere: mic closed, wake disarmed, buffer wiped ---
    {
        Rig w(wakeCfg());
        w.ctl.setEnabled(true, 0);
        w.ctl.setWakeWordArmed(true, true, 0);
        w.ctl.pressPushToTalk(100);
        w.ctl.feedAudio(mock::toneFrame(500), 600);
        check(w.ctl.setEnabled(false, 700).ok &&
                  w.ctl.state() == VoiceState::Disabled &&
                  !w.mic.capturing() &&
                  !w.ctl.privacyReport(700).wakeWordArmed,
              "disable mid-utterance: mic closed, wake disarmed");
        check(!w.ctl.setEnabled(false, 800).ok, "double disable refused");
    }
    // --- opt-in retention actually retains (and only then) ---
    {
        VoiceConfig c; c.retainAudio = true; c.retainTranscript = true;
        Rig r(c);
        r.ctl.setEnabled(true, 0);
        r.say(0);
        check(!r.ctl.retainedAudio().empty() &&
                  r.ctl.retainedTranscript() == "accendi le luci" &&
                  r.ctl.privacyReport(1000).audioBytesRetained > 0,
              "explicit retain opt-in keeps audio+transcript");
    }
    // --- mic failure surfaces as Error, not silent listening ---
    {
        Rig r;
        r.ctl.setEnabled(true, 0);
        r.mic.startSucceeds = false;
        check(!r.ctl.pressPushToTalk(0).ok &&
                  r.ctl.state() == VoiceState::Error,
              "mic start failure -> Error");
    }
    // --- settings round-trip; persisted wake never auto-arms ---
    {
        VoiceConfig c = wakeCfg();
        c.enabled = true; c.language = "en"; c.wakePhrase = "ciao lumen";
        c.retainTranscript = true;
        std::string err;
        auto back = configFromSettings(configToSettings(c), &err);
        check(back && back->wakeWordEnabled && back->language == "en" &&
                  back->wakePhrase == "ciao lumen" && back->retainTranscript,
              "settings round-trip");
        Rig r(*back);  // enabled+wake in settings...
        check(r.ctl.state() == VoiceState::Disabled && !r.mic.capturing(),
              "loaded settings never auto-enable or arm the mic");
        check(!configFromSettings("wake_threshold=banana\n", &err) &&
                  !err.empty(),
              "bad settings value rejected with reason");
        check(!configFromSettings("wake_threshold=0.1\n", &err),
              "out-of-range settings rejected");
        auto fwd = configFromSettings("future_key=42\nenabled=1\n", &err);
        check(fwd && fwd->enabled, "unknown keys ignored (forward compat)");
    }
    // --- state names stable for UI/logging ---
    check(std::string(toString(VoiceState::WakeListening)) ==
                  "wake-listening" &&
              std::string(toString(UtteranceSource::PushToTalk)) ==
                  "push-to-talk",
          "toString values");

    std::printf("\n%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

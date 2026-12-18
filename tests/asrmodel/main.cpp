#include "lumen/asrmodel/asrmodel.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

using namespace lumen::asrmodel;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(condition)                                                     \
    do {                                                                     \
        ++checks;                                                            \
        if (!(condition)) {                                                  \
            ++failures;                                                     \
            std::cerr << "FAIL " << __FILE__ << ':' << __LINE__ << ": "     \
                      << #condition << '\n';                                 \
        }                                                                    \
    } while (false)

void test_config_codec() {
    PipelineConfig config;
    config.frame_samples = 320;
    config.vad_energy_threshold = 0.025F;
    config.confidence_threshold = 0.73F;
    config.wake_word = "hey lumen\n";

    std::string encoded;
    std::string error;
    CHECK(validate_config(config, &error));
    CHECK(encode_config(config, encoded, &error));
    const ConfigDecodeResult decoded = decode_config(encoded);
    CHECK(decoded.ok);
    CHECK(decoded.config.sample_rate_hz == config.sample_rate_hz);
    CHECK(decoded.config.channels == config.channels);
    CHECK(decoded.config.frame_samples == config.frame_samples);
    CHECK(decoded.config.vad_energy_threshold == config.vad_energy_threshold);
    CHECK(decoded.config.confidence_threshold == config.confidence_threshold);
    CHECK(decoded.config.wake_word_required == config.wake_word_required);
    CHECK(decoded.config.wake_word == config.wake_word);

    std::string corrupted = encoded;
    corrupted[0] = 'X';
    CHECK(!decode_config(corrupted).ok);

    PipelineConfig invalid = config;
    invalid.sample_rate_hz = 44100;
    CHECK(!validate_config(invalid));
    CHECK(!encode_config(invalid, encoded, &error));
    CHECK(encoded.empty());

    invalid = config;
    invalid.wake_word.clear();
    CHECK(!validate_config(invalid));
}

void test_audio_framing() {
    AudioChunkFramer framer(4);
    const std::array<float, 3> first_chunk{0.1F, 0.2F, 0.3F};
    const FrameBatch first = framer.push(first_chunk);
    CHECK(first.ok);
    CHECK(first.frames.empty());
    CHECK(framer.pending_samples() == 3);

    const std::array<float, 5> second_chunk{
        0.4F, 0.5F, 0.6F, 0.7F, 0.8F};
    const FrameBatch second = framer.push(second_chunk);
    CHECK(second.ok);
    CHECK(second.frames.size() == 2);
    CHECK(second.frames[0].sequence == 0);
    CHECK(second.frames[0].start_sample == 0);
    CHECK(second.frames[0].sample_rate_hz == kSampleRateHz);
    CHECK(second.frames[0].samples.size() == 4);
    CHECK(second.frames[1].sequence == 1);
    CHECK(second.frames[1].start_sample == 4);
    CHECK(framer.pending_samples() == 0);

    const std::array<float, 2> tail_samples{0.2F, 0.3F};
    const FrameBatch tail_push = framer.push(tail_samples);
    CHECK(tail_push.ok);
    const auto tail = framer.flush();
    CHECK(tail.has_value());
    CHECK(tail->sequence == 2);
    CHECK(tail->start_sample == 8);
    CHECK(tail->samples.size() == 2);
    CHECK(!framer.flush().has_value());

    AudioChunkFramer rejects_bad_samples(4);
    const std::array<float, 1> valid_sample{0.25F};
    CHECK(rejects_bad_samples.push(valid_sample).ok);
    const std::array<float, 2> invalid_samples{
        0.5F, std::numeric_limits<float>::infinity()};
    const FrameBatch rejected = rejects_bad_samples.push(invalid_samples);
    CHECK(!rejected.ok);
    CHECK(rejects_bad_samples.pending_samples() == 1);

    rejects_bad_samples.reset();
    CHECK(rejects_bad_samples.pending_samples() == 0);
    const FrameBatch after_reset = rejects_bad_samples.push(valid_sample);
    CHECK(after_reset.ok);
    CHECK(after_reset.frames.empty());
    CHECK(rejects_bad_samples.pending_samples() == 1);
}

void test_vad() {
    const std::array<float, 4> silence{0.0F, 0.0F, 0.0F, 0.0F};
    const VadResult quiet = evaluate_vad(silence, 0.01F);
    CHECK(quiet.ok);
    CHECK(!quiet.speech);
    CHECK(quiet.rms == 0.0F);

    const std::array<float, 4> synthetic_voice{
        0.1F, -0.1F, 0.1F, -0.1F};
    const VadResult voice = evaluate_vad(synthetic_voice, 0.05F);
    CHECK(voice.ok);
    CHECK(voice.speech);
    CHECK(std::abs(voice.rms - 0.1F) < 0.00001F);

    const VadResult empty = evaluate_vad({}, 0.01F);
    CHECK(!empty.ok);
    const VadResult bad_threshold = evaluate_vad(silence, 0.0F);
    CHECK(!bad_threshold.ok);
}

void test_transcript_merging() {
    TranscriptMerger merger(0.60F);

    const HypothesisResult partial = merger.submit(
        {"turn on blue", 0.75F, HypothesisKind::Partial});
    CHECK(partial.accepted());
    CHECK(partial.status == HypothesisStatus::AcceptedPartial);
    CHECK(partial.transcript.text == "turn on blue");
    CHECK(!partial.transcript.is_final);

    const HypothesisResult weak_final = merger.submit(
        {"turn on blue lights", 0.59F, HypothesisKind::Final});
    CHECK(!weak_final.accepted());
    CHECK(weak_final.status == HypothesisStatus::RejectedLowConfidence);
    CHECK(weak_final.transcript.text == "turn on blue");

    const HypothesisResult revised_partial = merger.submit(
        {"turn on blue lights", 0.82F, HypothesisKind::Partial});
    CHECK(revised_partial.accepted());
    CHECK(revised_partial.transcript.text == "turn on blue lights");

    const HypothesisResult final_result = merger.submit(
        {"turn on blue lights", 0.95F, HypothesisKind::Final});
    CHECK(final_result.accepted());
    CHECK(final_result.status == HypothesisStatus::AcceptedFinal);
    CHECK(final_result.transcript.is_final);

    const HypothesisResult late_partial = merger.submit(
        {"different text", 0.99F, HypothesisKind::Partial});
    CHECK(!late_partial.accepted());
    CHECK(late_partial.status == HypothesisStatus::RejectedAfterFinal);
    CHECK(late_partial.transcript.text == "turn on blue lights");

    const HypothesisResult invalid = merger.submit(
        {"   ", 0.9F, HypothesisKind::Partial});
    CHECK(invalid.status == HypothesisStatus::RejectedInvalid);
}

void test_wake_word_gate() {
    WakeWordGate gate("Lumen", true);
    CHECK(!gate.is_open());

    const WakeWordResult embedded = gate.inspect("illumination");
    CHECK(!embedded.allowed);
    CHECK(!embedded.matched);

    const WakeWordResult joined = gate.inspect("lumenkeeper");
    CHECK(!joined.allowed);

    const WakeWordResult activation = gate.inspect("Say, LUMEN!");
    CHECK(activation.allowed);
    CHECK(activation.matched);
    CHECK(activation.activated_now);
    CHECK(gate.is_open());

    const WakeWordResult continued = gate.inspect("turn on the lights");
    CHECK(continued.allowed);
    CHECK(!continued.activated_now);

    gate.reset();
    CHECK(!gate.is_open());
    CHECK(contains_wake_word("hello, lumen!", "lumen"));
    CHECK(!contains_wake_word("lumenkeeper", "lumen"));

    WakeWordGate optional_gate("", false);
    CHECK(optional_gate.inspect("anything").allowed);
}

void test_pipeline_model() {
    PipelineConfig config;
    config.frame_samples = 4;
    config.vad_energy_threshold = 0.05F;
    config.confidence_threshold = 0.60F;
    config.wake_word = "lumen";

    VoiceAsrPipelineModel pipeline(config);

    const std::array<float, 4> synthetic_audio{
        0.1F, 0.1F, -0.1F, -0.1F};
    const AudioBatchResult audio = pipeline.push_audio(synthetic_audio);
    CHECK(audio.ok);
    CHECK(audio.frames.size() == 1);
    CHECK(audio.vad.size() == 1);
    CHECK(audio.vad[0].speech);

    const HypothesisResult no_wake = pipeline.submit_hypothesis(
        {"turn on lights", 0.9F, HypothesisKind::Partial});
    CHECK(no_wake.status == HypothesisStatus::RejectedWakeWord);

    const HypothesisResult weak_wake = pipeline.submit_hypothesis(
        {"lumen turn on lights", 0.4F, HypothesisKind::Partial});
    CHECK(weak_wake.status == HypothesisStatus::RejectedLowConfidence);
    CHECK(!pipeline.wake_gate_open());

    const HypothesisResult still_closed = pipeline.submit_hypothesis(
        {"turn on lights", 0.9F, HypothesisKind::Partial});
    CHECK(still_closed.status == HypothesisStatus::RejectedWakeWord);

    const HypothesisResult wake = pipeline.submit_hypothesis(
        {"LUMEN, turn on", 0.8F, HypothesisKind::Partial});
    CHECK(wake.accepted());
    CHECK(pipeline.wake_gate_open());

    const HypothesisResult final_result = pipeline.submit_hypothesis(
        {"turn on the lights", 0.9F, HypothesisKind::Final});
    CHECK(final_result.accepted());
    CHECK(final_result.transcript.is_final);

    const HypothesisResult after_final = pipeline.submit_hypothesis(
        {"turn off the lights", 0.9F, HypothesisKind::Partial});
    CHECK(after_final.status == HypothesisStatus::RejectedAfterFinal);

    const std::array<float, 2> trailing_audio{0.0F, 0.0F};
    CHECK(pipeline.push_audio(trailing_audio).ok);
    const AudioBatchResult flushed = pipeline.flush_audio();
    CHECK(flushed.ok);
    CHECK(flushed.frames.size() == 1);
    CHECK(flushed.frames[0].samples.size() == 2);
    CHECK(flushed.vad.size() == 1);
    CHECK(!flushed.vad[0].speech);

    pipeline.reset();
    CHECK(!pipeline.transcript().has_hypothesis);
    CHECK(!pipeline.wake_gate_open());
    const HypothesisResult after_reset = pipeline.submit_hypothesis(
        {"turn on lights", 0.9F, HypothesisKind::Partial});
    CHECK(after_reset.status == HypothesisStatus::RejectedWakeWord);
}

}  // namespace

int main() {
    test_config_codec();
    test_audio_framing();
    test_vad();
    test_transcript_merging();
    test_wake_word_gate();
    test_pipeline_model();

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
        return 0;
    }

    std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks << '\n';
    return 1;
}

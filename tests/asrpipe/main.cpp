#include "lumen/asrpipe/asrpipe.hpp"

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                  \
  do {                                                                     \
    ++checks;                                                              \
    if (!(expression)) {                                                   \
      ++failures;                                                          \
      std::cerr << "FAIL line " << __LINE__ << ": " #expression << '\n';   \
    }                                                                      \
  } while (false)

lumen::asrpipe::AudioChunk make_chunk(std::uint64_t sequence,
                                     std::int16_t amplitude,
                                     std::size_t sample_count = 4) {
  lumen::asrpipe::AudioChunk chunk;
  chunk.sequence = sequence;
  chunk.captured_at_ms = sequence * 10;
  chunk.samples = std::vector<std::int16_t>(sample_count, amplitude);
  return chunk;
}

}  // namespace

int main() {
  using namespace lumen::asrpipe;

  PipelineConfig config;
  CHECK(validate_config(config).valid);

  const std::vector<std::int16_t> samples{0, 1, -1, 32767, -32768};
  const auto encoded = encode_pcm16(samples, config);
  CHECK(encoded.has_value());
  CHECK(encoded->bytes.size() == samples.size() * 2);

  const auto decoded = decode_pcm16(encoded.value(), config);
  CHECK(decoded.has_value());
  CHECK(decoded.value() == samples);

  EncodedAudio malformed = encoded.value();
  malformed.bytes.pop_back();
  CHECK(!decode_pcm16(malformed, config).has_value());

  PipelineConfig disabled_encode = config;
  disabled_encode.encode_enabled = false;
  CHECK(!encode_pcm16(samples, disabled_encode).has_value());

  AudioChunkQueue reject_queue(2);
  CHECK(reject_queue.push(make_chunk(1, 0)) == QueuePushResult::accepted);
  CHECK(reject_queue.push(make_chunk(2, 0)) == QueuePushResult::accepted);
  CHECK(reject_queue.push(make_chunk(3, 0)) == QueuePushResult::rejected_full);
  CHECK(reject_queue.rejected_count() == 1);
  CHECK(reject_queue.pop()->sequence == 1);

  AudioChunkQueue drop_queue(1, QueuePolicy::drop_oldest);
  CHECK(drop_queue.push(make_chunk(10, 0)) == QueuePushResult::accepted);
  CHECK(drop_queue.push(make_chunk(11, 0)) ==
        QueuePushResult::accepted_dropped_oldest);
  CHECK(drop_queue.dropped_count() == 1);
  CHECK(drop_queue.pop()->sequence == 11);

  VadSegmenter vad(0.02, 2, 2);
  const VadUpdate first_voice = vad.process(make_chunk(1, 12000));
  CHECK(!first_voice.speech_started);
  CHECK(!first_voice.active);

  const VadUpdate second_voice = vad.process(make_chunk(2, 12000));
  CHECK(second_voice.speech_started);
  CHECK(second_voice.active);

  const VadUpdate first_silence = vad.process(make_chunk(3, 0));
  CHECK(!first_silence.speech_ended);
  CHECK(first_silence.active);

  const VadUpdate second_silence = vad.process(make_chunk(4, 0));
  CHECK(second_silence.speech_ended);
  CHECK(!second_silence.active);
  CHECK(second_silence.completed_segment.has_value());
  CHECK(second_silence.completed_segment->chunks.size() == 4);
  CHECK(second_silence.completed_segment->start_sequence == 1);
  CHECK(second_silence.completed_segment->end_sequence == 4);

  vad.process(make_chunk(5, 12000));
  vad.process(make_chunk(6, 12000));
  const VadUpdate flushed = vad.flush();
  CHECK(flushed.speech_ended);
  CHECK(flushed.completed_segment.has_value());

  TranscriptMerger merger(0.7);
  TranscriptHypothesis low_confidence{1, 1, "uncertain", 0.6, false};
  CHECK(merger.apply(low_confidence) ==
        TranscriptApplyResult::rejected_confidence);

  TranscriptHypothesis partial{1, 1, "hel", 0.8, false};
  CHECK(merger.apply(partial) == TranscriptApplyResult::accepted);
  TranscriptHypothesis newer_partial{1, 2, "hello", 0.85, false};
  CHECK(merger.apply(newer_partial) == TranscriptApplyResult::accepted);
  CHECK(merger.merged_text() == "hello");

  TranscriptHypothesis stale_partial{1, 1, "older", 0.9, false};
  CHECK(merger.apply(stale_partial) == TranscriptApplyResult::stale);

  TranscriptHypothesis final_result{1, 3, "hello there", 0.9, true};
  CHECK(merger.apply(final_result) == TranscriptApplyResult::accepted);
  CHECK(merger.merged_text() == "hello there");
  CHECK(merger.final_text() == "hello there");

  TranscriptHypothesis late_partial{1, 4, "late", 0.95, false};
  CHECK(merger.apply(late_partial) == TranscriptApplyResult::already_final);

  TranscriptHypothesis second_utterance{2, 1, "next", 0.8, true};
  CHECK(merger.apply(second_utterance) == TranscriptApplyResult::accepted);
  CHECK(merger.merged_text() == "hello there\nnext");

  LatencyBudget latency(10);
  latency.record(LatencyStage::queue, 4);
  latency.record(LatencyStage::vad, 5);
  CHECK(latency.used_ms() == 9);
  CHECK(latency.remaining_ms() == 1);
  CHECK(latency.within_budget());
  latency.record(LatencyStage::encode, 3);
  CHECK(latency.used_ms() == 12);
  CHECK(!latency.within_budget());
  CHECK(latency.stage_ms(LatencyStage::encode) == 3);
  latency.reset();
  CHECK(latency.used_ms() == 0);
  CHECK(latency.within_budget());

  AsrPipelineModel model(config);
  CHECK(model.valid());
  CHECK(model.enqueue(make_chunk(20, 0)) == QueuePushResult::accepted);
  CHECK(model.queued_chunks() == 1);
  const auto modeled_update = model.process_next();
  CHECK(modeled_update.has_value());
  CHECK(!modeled_update->active);
  model.record_latency(LatencyStage::vad, 1);
  CHECK(model.latency_budget().used_ms() == 1);

  if (failures == 0) {
    std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
    return 0;
  }

  std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks << '\n';
  return 1;
}

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::asrpipe {

// Deterministic pipeline model only. It does not perform speech recognition.
struct AudioChunk {
  std::uint64_t sequence{0};
  std::uint64_t captured_at_ms{0};
  std::vector<std::int16_t> samples;
};

enum class QueuePolicy {
  reject_newest,
  drop_oldest,
};

enum class QueuePushResult {
  accepted,
  accepted_dropped_oldest,
  rejected_full,
  invalid_config,
};

class AudioChunkQueue {
 public:
  explicit AudioChunkQueue(std::size_t capacity,
                           QueuePolicy policy = QueuePolicy::reject_newest);

  QueuePushResult push(AudioChunk chunk);
  std::optional<AudioChunk> pop();

  std::size_t size() const;
  std::size_t capacity() const;
  bool empty() const;
  std::uint64_t accepted_count() const;
  std::uint64_t rejected_count() const;
  std::uint64_t dropped_count() const;

 private:
  std::size_t capacity_;
  QueuePolicy policy_;
  std::deque<AudioChunk> chunks_;
  std::uint64_t accepted_count_{0};
  std::uint64_t rejected_count_{0};
  std::uint64_t dropped_count_{0};
};

enum class PcmEncoding {
  pcm_s16le,
};

struct AudioFormat {
  std::uint32_t sample_rate_hz{48000};
  std::uint16_t channels{1};

  bool operator==(const AudioFormat&) const = default;
};

struct PipelineConfig {
  AudioFormat audio_format;
  std::size_t chunk_samples{480};
  std::size_t queue_capacity{32};
  QueuePolicy queue_policy{QueuePolicy::reject_newest};
  double vad_energy_threshold{0.02};
  std::size_t min_speech_chunks{2};
  std::size_t trailing_silence_chunks{3};
  double minimum_confidence{0.65};
  std::uint64_t latency_budget_ms{250};
  PcmEncoding encoding{PcmEncoding::pcm_s16le};
  bool encode_enabled{true};
  bool decode_enabled{true};
};

struct ConfigValidation {
  bool valid{false};
  std::string message;
};

ConfigValidation validate_config(const PipelineConfig& config);

struct EncodedAudio {
  AudioFormat format;
  PcmEncoding encoding{PcmEncoding::pcm_s16le};
  std::vector<std::uint8_t> bytes;
};

std::optional<EncodedAudio> encode_pcm16(
    const std::vector<std::int16_t>& samples, const PipelineConfig& config);
std::optional<std::vector<std::int16_t>> decode_pcm16(
    const EncodedAudio& encoded, const PipelineConfig& config);

struct VadSegment {
  std::uint64_t start_sequence{0};
  std::uint64_t end_sequence{0};
  std::uint64_t start_ms{0};
  std::uint64_t end_ms{0};
  std::vector<AudioChunk> chunks;
};

struct VadUpdate {
  bool speech_started{false};
  bool speech_ended{false};
  bool active{false};
  std::optional<VadSegment> completed_segment;
};

class VadSegmenter {
 public:
  VadSegmenter(double energy_threshold, std::size_t min_speech_chunks,
               std::size_t trailing_silence_chunks);

  VadUpdate process(AudioChunk chunk);
  VadUpdate flush();
  bool active() const;

 private:
  static double energy(const AudioChunk& chunk);
  VadSegment finish_segment();

  double energy_threshold_;
  std::size_t min_speech_chunks_;
  std::size_t trailing_silence_chunks_;
  std::size_t silence_chunks_{0};
  bool active_{false};
  std::vector<AudioChunk> candidate_chunks_;
  std::vector<AudioChunk> active_chunks_;
};

struct TranscriptHypothesis {
  std::uint64_t utterance_id{0};
  std::uint64_t sequence{0};
  std::string text;
  double confidence{0.0};
  bool is_final{false};
};

struct TranscriptItem {
  std::uint64_t utterance_id{0};
  std::uint64_t latest_sequence{0};
  bool has_sequence{false};
  std::optional<TranscriptHypothesis> partial;
  std::optional<TranscriptHypothesis> final;
};

enum class TranscriptApplyResult {
  accepted,
  rejected_confidence,
  invalid_confidence,
  stale,
  already_final,
  invalid_config,
};

class TranscriptMerger {
 public:
  explicit TranscriptMerger(double minimum_confidence);

  TranscriptApplyResult apply(const TranscriptHypothesis& hypothesis);
  std::string merged_text() const;
  std::string final_text() const;
  const std::map<std::uint64_t, TranscriptItem>& items() const;
  double minimum_confidence() const;

 private:
  double minimum_confidence_;
  std::map<std::uint64_t, TranscriptItem> items_;
};

enum class LatencyStage {
  queue,
  vad,
  encode,
  decode,
  transcript_merge,
  count,
};

class LatencyBudget {
 public:
  static constexpr std::size_t stage_count =
      static_cast<std::size_t>(LatencyStage::count);

  explicit LatencyBudget(std::uint64_t budget_ms);

  void record(LatencyStage stage, std::uint64_t duration_ms);
  void reset();

  std::uint64_t budget_ms() const;
  std::uint64_t used_ms() const;
  std::uint64_t remaining_ms() const;
  std::uint64_t stage_ms(LatencyStage stage) const;
  bool within_budget() const;

 private:
  std::uint64_t budget_ms_;
  std::uint64_t used_ms_{0};
  std::array<std::uint64_t, stage_count> stage_durations_{};
};

class AsrPipelineModel {
 public:
  explicit AsrPipelineModel(PipelineConfig config);

  bool valid() const;
  QueuePushResult enqueue(AudioChunk chunk);
  std::optional<VadUpdate> process_next();
  TranscriptApplyResult apply_transcript(
      const TranscriptHypothesis& hypothesis);
  void record_latency(LatencyStage stage, std::uint64_t duration_ms);

  std::size_t queued_chunks() const;
  const TranscriptMerger& transcript_merger() const;
  const LatencyBudget& latency_budget() const;

 private:
  PipelineConfig config_;
  bool valid_{false};
  AudioChunkQueue queue_;
  VadSegmenter vad_;
  TranscriptMerger transcripts_;
  LatencyBudget latency_;
};

}  // namespace lumen::asrpipe

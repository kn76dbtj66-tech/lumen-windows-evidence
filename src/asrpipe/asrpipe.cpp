#include "lumen/asrpipe/asrpipe.hpp"

#include <cmath>
#include <limits>
#include <utility>

namespace lumen::asrpipe {
namespace {

std::uint64_t saturating_add(std::uint64_t left, std::uint64_t right) {
  const auto maximum = std::numeric_limits<std::uint64_t>::max();
  if (right > maximum - left) {
    return maximum;
  }
  return left + right;
}

std::string join_transcript(
    const std::map<std::uint64_t, TranscriptItem>& items,
    bool finals_only) {
  std::string result;
  bool first = true;

  for (const auto& entry : items) {
    const TranscriptItem& item = entry.second;
    const TranscriptHypothesis* selected = nullptr;

    if (item.final.has_value()) {
      selected = &item.final.value();
    } else if (!finals_only && item.partial.has_value()) {
      selected = &item.partial.value();
    }

    if (selected == nullptr) {
      continue;
    }

    if (!first) {
      result.push_back('\n');
    }
    result += selected->text;
    first = false;
  }

  return result;
}

}  // namespace

AudioChunkQueue::AudioChunkQueue(std::size_t capacity, QueuePolicy policy)
    : capacity_(capacity), policy_(policy) {}

QueuePushResult AudioChunkQueue::push(AudioChunk chunk) {
  if (capacity_ == 0) {
    ++rejected_count_;
    return QueuePushResult::rejected_full;
  }

  if (chunks_.size() >= capacity_) {
    if (policy_ != QueuePolicy::drop_oldest) {
      ++rejected_count_;
      return QueuePushResult::rejected_full;
    }

    chunks_.pop_front();
    ++dropped_count_;
    chunks_.push_back(std::move(chunk));
    ++accepted_count_;
    return QueuePushResult::accepted_dropped_oldest;
  }

  chunks_.push_back(std::move(chunk));
  ++accepted_count_;
  return QueuePushResult::accepted;
}

std::optional<AudioChunk> AudioChunkQueue::pop() {
  if (chunks_.empty()) {
    return std::nullopt;
  }

  AudioChunk chunk = std::move(chunks_.front());
  chunks_.pop_front();
  return chunk;
}

std::size_t AudioChunkQueue::size() const { return chunks_.size(); }

std::size_t AudioChunkQueue::capacity() const { return capacity_; }

bool AudioChunkQueue::empty() const { return chunks_.empty(); }

std::uint64_t AudioChunkQueue::accepted_count() const {
  return accepted_count_;
}

std::uint64_t AudioChunkQueue::rejected_count() const {
  return rejected_count_;
}

std::uint64_t AudioChunkQueue::dropped_count() const { return dropped_count_; }

ConfigValidation validate_config(const PipelineConfig& config) {
  if (config.audio_format.sample_rate_hz == 0) {
    return {false, "sample rate must be greater than zero"};
  }
  if (config.audio_format.channels == 0) {
    return {false, "channel count must be greater than zero"};
  }
  if (config.chunk_samples == 0) {
    return {false, "chunk size must be greater than zero"};
  }
  if (config.chunk_samples % config.audio_format.channels != 0) {
    return {false, "chunk size must contain complete audio frames"};
  }
  if (config.queue_capacity == 0) {
    return {false, "queue capacity must be greater than zero"};
  }
  if (!std::isfinite(config.vad_energy_threshold) ||
      config.vad_energy_threshold < 0.0 ||
      config.vad_energy_threshold > 1.0) {
    return {false, "VAD energy threshold must be in the range [0, 1]"};
  }
  if (config.min_speech_chunks == 0) {
    return {false, "minimum speech chunk count must be greater than zero"};
  }
  if (config.trailing_silence_chunks == 0) {
    return {false, "trailing silence chunk count must be greater than zero"};
  }
  if (!std::isfinite(config.minimum_confidence) ||
      config.minimum_confidence < 0.0 || config.minimum_confidence > 1.0) {
    return {false, "minimum confidence must be in the range [0, 1]"};
  }
  if (config.encoding != PcmEncoding::pcm_s16le) {
    return {false, "unsupported PCM encoding"};
  }
  return {true, {}};
}

std::optional<EncodedAudio> encode_pcm16(
    const std::vector<std::int16_t>& samples, const PipelineConfig& config) {
  if (!validate_config(config).valid || !config.encode_enabled ||
      samples.size() % config.audio_format.channels != 0) {
    return std::nullopt;
  }

  EncodedAudio encoded;
  if (samples.size() > encoded.bytes.max_size() / 2) {
    return std::nullopt;
  }

  encoded.format = config.audio_format;
  encoded.encoding = config.encoding;
  encoded.bytes.reserve(samples.size() * 2);

  for (const std::int16_t sample : samples) {
    const auto bits = static_cast<std::uint16_t>(sample);
    encoded.bytes.push_back(static_cast<std::uint8_t>(bits & 0xffU));
    encoded.bytes.push_back(
        static_cast<std::uint8_t>((bits >> 8U) & 0xffU));
  }

  return encoded;
}

std::optional<std::vector<std::int16_t>> decode_pcm16(
    const EncodedAudio& encoded, const PipelineConfig& config) {
  if (!validate_config(config).valid || !config.decode_enabled ||
      encoded.format != config.audio_format ||
      encoded.encoding != config.encoding || encoded.bytes.size() % 2 != 0) {
    return std::nullopt;
  }

  const std::size_t sample_count = encoded.bytes.size() / 2;
  if (sample_count % config.audio_format.channels != 0) {
    return std::nullopt;
  }

  std::vector<std::int16_t> samples;
  samples.reserve(sample_count);

  for (std::size_t index = 0; index < encoded.bytes.size(); index += 2) {
    const auto low = static_cast<std::uint16_t>(encoded.bytes[index]);
    const auto high = static_cast<std::uint16_t>(encoded.bytes[index + 1]);
    const auto bits =
        static_cast<std::uint16_t>(low | static_cast<std::uint16_t>(high << 8U));

    const std::int32_t value =
        bits <= 0x7fffU ? static_cast<std::int32_t>(bits)
                        : static_cast<std::int32_t>(bits) - 65536;
    samples.push_back(static_cast<std::int16_t>(value));
  }

  return samples;
}

VadSegmenter::VadSegmenter(double energy_threshold,
                           std::size_t min_speech_chunks,
                           std::size_t trailing_silence_chunks)
    : energy_threshold_(energy_threshold),
      min_speech_chunks_(min_speech_chunks == 0 ? 1 : min_speech_chunks),
      trailing_silence_chunks_(trailing_silence_chunks == 0
                                   ? 1
                                   : trailing_silence_chunks) {}

double VadSegmenter::energy(const AudioChunk& chunk) {
  if (chunk.samples.empty()) {
    return 0.0;
  }

  double sum = 0.0;
  for (const std::int16_t sample : chunk.samples) {
    const double normalized = static_cast<double>(sample) / 32768.0;
    sum += normalized * normalized;
  }

  return std::sqrt(sum / static_cast<double>(chunk.samples.size()));
}

VadUpdate VadSegmenter::process(AudioChunk chunk) {
  VadUpdate update;
  const bool voice = energy(chunk) >= energy_threshold_;

  if (!active_) {
    if (voice) {
      candidate_chunks_.push_back(std::move(chunk));
      if (candidate_chunks_.size() >= min_speech_chunks_) {
        active_chunks_ = std::move(candidate_chunks_);
        candidate_chunks_.clear();
        silence_chunks_ = 0;
        active_ = true;
        update.speech_started = true;
      }
    } else {
      candidate_chunks_.clear();
    }

    update.active = active_;
    return update;
  }

  active_chunks_.push_back(std::move(chunk));
  if (voice) {
    silence_chunks_ = 0;
  } else if (silence_chunks_ < std::numeric_limits<std::size_t>::max()) {
    ++silence_chunks_;
  }

  if (silence_chunks_ >= trailing_silence_chunks_) {
    update.completed_segment = finish_segment();
    update.speech_ended = true;
    active_ = false;
    silence_chunks_ = 0;
  }

  update.active = active_;
  return update;
}

VadUpdate VadSegmenter::flush() {
  VadUpdate update;
  if (active_) {
    update.completed_segment = finish_segment();
    update.speech_ended = true;
    active_ = false;
  }

  candidate_chunks_.clear();
  silence_chunks_ = 0;
  update.active = active_;
  return update;
}

bool VadSegmenter::active() const { return active_; }

VadSegment VadSegmenter::finish_segment() {
  VadSegment segment;
  if (!active_chunks_.empty()) {
    segment.start_sequence = active_chunks_.front().sequence;
    segment.end_sequence = active_chunks_.back().sequence;
    segment.start_ms = active_chunks_.front().captured_at_ms;
    segment.end_ms = active_chunks_.back().captured_at_ms;
  }
  segment.chunks = std::move(active_chunks_);
  active_chunks_.clear();
  return segment;
}

TranscriptMerger::TranscriptMerger(double minimum_confidence)
    : minimum_confidence_(minimum_confidence) {}

TranscriptApplyResult TranscriptMerger::apply(
    const TranscriptHypothesis& hypothesis) {
  if (!std::isfinite(hypothesis.confidence) || hypothesis.confidence < 0.0 ||
      hypothesis.confidence > 1.0) {
    return TranscriptApplyResult::invalid_confidence;
  }
  if (hypothesis.confidence < minimum_confidence_) {
    return TranscriptApplyResult::rejected_confidence;
  }

  auto found = items_.find(hypothesis.utterance_id);
  if (found != items_.end()) {
    const TranscriptItem& existing = found->second;
    if (existing.final.has_value()) {
      return TranscriptApplyResult::already_final;
    }
    if (existing.has_sequence &&
        (hypothesis.is_final
             ? hypothesis.sequence < existing.latest_sequence
             : hypothesis.sequence <= existing.latest_sequence)) {
      return TranscriptApplyResult::stale;
    }
  }

  TranscriptItem& item = items_[hypothesis.utterance_id];
  item.utterance_id = hypothesis.utterance_id;
  item.latest_sequence = hypothesis.sequence;
  item.has_sequence = true;

  if (hypothesis.is_final) {
    item.final = hypothesis;
    item.partial.reset();
  } else {
    item.partial = hypothesis;
  }

  return TranscriptApplyResult::accepted;
}

std::string TranscriptMerger::merged_text() const {
  return join_transcript(items_, false);
}

std::string TranscriptMerger::final_text() const {
  return join_transcript(items_, true);
}

const std::map<std::uint64_t, TranscriptItem>& TranscriptMerger::items()
    const {
  return items_;
}

double TranscriptMerger::minimum_confidence() const {
  return minimum_confidence_;
}

LatencyBudget::LatencyBudget(std::uint64_t budget_ms)
    : budget_ms_(budget_ms) {}

void LatencyBudget::record(LatencyStage stage, std::uint64_t duration_ms) {
  const std::size_t index = static_cast<std::size_t>(stage);
  if (index >= stage_durations_.size()) {
    return;
  }

  stage_durations_[index] =
      saturating_add(stage_durations_[index], duration_ms);
  used_ms_ = saturating_add(used_ms_, duration_ms);
}

void LatencyBudget::reset() {
  used_ms_ = 0;
  stage_durations_.fill(0);
}

std::uint64_t LatencyBudget::budget_ms() const { return budget_ms_; }

std::uint64_t LatencyBudget::used_ms() const { return used_ms_; }

std::uint64_t LatencyBudget::remaining_ms() const {
  return used_ms_ < budget_ms_ ? budget_ms_ - used_ms_ : 0;
}

std::uint64_t LatencyBudget::stage_ms(LatencyStage stage) const {
  const std::size_t index = static_cast<std::size_t>(stage);
  if (index >= stage_durations_.size()) {
    return 0;
  }
  return stage_durations_[index];
}

bool LatencyBudget::within_budget() const { return used_ms_ <= budget_ms_; }

AsrPipelineModel::AsrPipelineModel(PipelineConfig config)
    : config_(std::move(config)),
      valid_(validate_config(config_).valid),
      queue_(config_.queue_capacity, config_.queue_policy),
      vad_(config_.vad_energy_threshold, config_.min_speech_chunks,
           config_.trailing_silence_chunks),
      transcripts_(config_.minimum_confidence),
      latency_(config_.latency_budget_ms) {}

bool AsrPipelineModel::valid() const { return valid_; }

QueuePushResult AsrPipelineModel::enqueue(AudioChunk chunk) {
  if (!valid_) {
    return QueuePushResult::invalid_config;
  }
  return queue_.push(std::move(chunk));
}

std::optional<VadUpdate> AsrPipelineModel::process_next() {
  if (!valid_) {
    return std::nullopt;
  }

  std::optional<AudioChunk> chunk = queue_.pop();
  if (!chunk.has_value()) {
    return std::nullopt;
  }
  return vad_.process(std::move(chunk.value()));
}

TranscriptApplyResult AsrPipelineModel::apply_transcript(
    const TranscriptHypothesis& hypothesis) {
  if (!valid_) {
    return TranscriptApplyResult::invalid_config;
  }
  return transcripts_.apply(hypothesis);
}

void AsrPipelineModel::record_latency(LatencyStage stage,
                                      std::uint64_t duration_ms) {
  latency_.record(stage, duration_ms);
}

std::size_t AsrPipelineModel::queued_chunks() const { return queue_.size(); }

const TranscriptMerger& AsrPipelineModel::transcript_merger() const {
  return transcripts_;
}

const LatencyBudget& AsrPipelineModel::latency_budget() const {
  return latency_;
}

}  // namespace lumen::asrpipe

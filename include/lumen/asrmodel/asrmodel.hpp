#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::asrmodel {

inline constexpr std::uint32_t kSampleRateHz = 16000;
inline constexpr std::uint32_t kChannels = 1;
inline constexpr std::uint32_t kMaxFrameSamples = kSampleRateHz;
inline constexpr std::size_t kMaxWakeWordBytes = 256;
inline constexpr std::size_t kMaxTranscriptBytes = 65536;

struct PipelineConfig {
    std::uint32_t sample_rate_hz{kSampleRateHz};
    std::uint32_t channels{kChannels};
    std::uint32_t frame_samples{160};
    float vad_energy_threshold{0.01F};
    float confidence_threshold{0.60F};
    bool wake_word_required{true};
    std::string wake_word{"lumen"};
};

bool validate_config(const PipelineConfig& config, std::string* error = nullptr);

bool encode_config(
    const PipelineConfig& config,
    std::string& encoded,
    std::string* error = nullptr);

struct ConfigDecodeResult {
    bool ok{false};
    PipelineConfig config{};
    std::string error{};
};

ConfigDecodeResult decode_config(std::string_view encoded);

struct AudioFrame {
    std::uint64_t sequence{0};
    std::uint64_t start_sample{0};
    std::uint32_t sample_rate_hz{kSampleRateHz};
    std::vector<float> samples{};
};

struct FrameBatch {
    bool ok{true};
    std::vector<AudioFrame> frames{};
    std::string error{};
};

class AudioChunkFramer {
public:
    explicit AudioChunkFramer(std::uint32_t frame_samples = 160);

    FrameBatch push(std::span<const float> mono_samples);
    std::optional<AudioFrame> flush();
    void reset() noexcept;

    std::uint32_t frame_samples() const noexcept;
    std::size_t pending_samples() const noexcept;

private:
    std::uint32_t frame_samples_;
    std::vector<float> pending_{};
    std::uint64_t next_sequence_{0};
    std::uint64_t total_samples_received_{0};
};

struct VadResult {
    bool ok{false};
    bool speech{false};
    float rms{0.0F};
    std::string error{};
};

VadResult evaluate_vad(std::span<const float> mono_samples, float energy_threshold);

enum class HypothesisKind {
    Partial,
    Final
};

struct TranscriptHypothesis {
    std::string text{};
    float confidence{0.0F};
    HypothesisKind kind{HypothesisKind::Partial};
};

struct TranscriptSnapshot {
    std::string text{};
    float confidence{0.0F};
    bool is_final{false};
    bool has_hypothesis{false};
};

enum class HypothesisStatus {
    AcceptedPartial,
    AcceptedFinal,
    RejectedInvalid,
    RejectedLowConfidence,
    RejectedAfterFinal,
    RejectedWakeWord
};

struct HypothesisResult {
    HypothesisStatus status{HypothesisStatus::RejectedInvalid};
    TranscriptSnapshot transcript{};

    bool accepted() const noexcept {
        return status == HypothesisStatus::AcceptedPartial ||
               status == HypothesisStatus::AcceptedFinal;
    }
};

class TranscriptMerger {
public:
    explicit TranscriptMerger(float confidence_threshold = 0.60F);

    // Each accepted hypothesis is a full-utterance snapshot. Partials replace
    // earlier partials; a final replaces the partial and closes the utterance.
    HypothesisResult submit(const TranscriptHypothesis& hypothesis);
    TranscriptSnapshot snapshot() const;
    void clear() noexcept;

private:
    float confidence_threshold_;
    std::string text_{};
    float confidence_{0.0F};
    bool is_final_{false};
    bool has_hypothesis_{false};
};

struct WakeWordResult {
    bool allowed{false};
    bool matched{false};
    bool activated_now{false};
};

bool contains_wake_word(std::string_view text, std::string_view wake_word);

class WakeWordGate {
public:
    explicit WakeWordGate(std::string wake_word, bool required = true);

    WakeWordResult inspect(std::string_view text);
    bool is_open() const noexcept;
    void reset() noexcept;

private:
    std::string wake_word_;
    bool required_;
    bool open_;
};

struct AudioBatchResult {
    bool ok{true};
    std::vector<AudioFrame> frames{};
    std::vector<VadResult> vad{};
    std::string error{};
};

class VoiceAsrPipelineModel {
public:
    explicit VoiceAsrPipelineModel(PipelineConfig config = {});

    AudioBatchResult push_audio(std::span<const float> mono_samples);
    AudioBatchResult flush_audio();

    // Hypotheses are supplied by the caller. This model performs no ASR.
    HypothesisResult submit_hypothesis(const TranscriptHypothesis& hypothesis);

    const PipelineConfig& config() const noexcept;
    TranscriptSnapshot transcript() const;
    bool wake_gate_open() const noexcept;
    void reset() noexcept;

private:
    AudioBatchResult process_frames(FrameBatch batch);

    PipelineConfig config_;
    AudioChunkFramer framer_;
    TranscriptMerger merger_;
    WakeWordGate wake_gate_;
};

}  // namespace lumen::asrmodel

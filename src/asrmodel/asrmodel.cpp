#include "lumen/asrmodel/asrmodel.hpp"

#include <bit>
#include <charconv>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace lumen::asrmodel {
namespace {

constexpr std::string_view kConfigHeader{"LUMEN_ASR_CONFIG/1\n"};

bool fail(std::string* error, std::string_view message) {
    if (error != nullptr) {
        error->assign(message);
    }
    return false;
}

bool is_ascii_whitespace(char value) noexcept {
    return value == ' ' || value == '\t' || value == '\n' ||
           value == '\r' || value == '\f' || value == '\v';
}

bool has_non_whitespace(std::string_view value) noexcept {
    for (const char character : value) {
        if (!is_ascii_whitespace(character)) {
            return true;
        }
    }
    return false;
}

char ascii_lower(char value) noexcept {
    if (value >= 'A' && value <= 'Z') {
        return static_cast<char>(value - 'A' + 'a');
    }
    return value;
}

bool is_ascii_word_character(char value) noexcept {
    return (value >= 'a' && value <= 'z') ||
           (value >= 'A' && value <= 'Z') ||
           (value >= '0' && value <= '9') || value == '_';
}

std::string trim_ascii_whitespace(std::string_view value) {
    std::size_t begin = 0;
    std::size_t end = value.size();

    while (begin < end && is_ascii_whitespace(value[begin])) {
        ++begin;
    }
    while (end > begin && is_ascii_whitespace(value[end - 1])) {
        --end;
    }
    return std::string(value.substr(begin, end - begin));
}

bool parse_u32(std::string_view value, std::uint32_t& output) {
    if (value.empty()) {
        return false;
    }
    const char* const begin = value.data();
    const char* const end = begin + value.size();
    const auto parsed = std::from_chars(begin, end, output);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

bool take_field(
    std::string_view& input,
    std::string_view expected_key,
    std::string_view& value) {
    const std::size_t newline = input.find('\n');
    if (newline == std::string_view::npos) {
        return false;
    }

    const std::string_view line = input.substr(0, newline);
    input.remove_prefix(newline + 1);

    if (line.size() <= expected_key.size() ||
        line.substr(0, expected_key.size()) != expected_key ||
        line[expected_key.size()] != '=') {
        return false;
    }

    value = line.substr(expected_key.size() + 1);
    return true;
}

std::string encode_hex(std::string_view value) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(value.size() * 2);

    for (const unsigned char byte : value) {
        result.push_back(digits[byte >> 4U]);
        result.push_back(digits[byte & 0x0FU]);
    }
    return result;
}

int hex_value(char value) noexcept {
    if (value >= '0' && value <= '9') {
        return value - '0';
    }
    if (value >= 'a' && value <= 'f') {
        return value - 'a' + 10;
    }
    if (value >= 'A' && value <= 'F') {
        return value - 'A' + 10;
    }
    return -1;
}

bool decode_hex(std::string_view value, std::string& output) {
    if (value.size() % 2 != 0 || value.size() / 2 > kMaxWakeWordBytes) {
        return false;
    }

    output.clear();
    output.reserve(value.size() / 2);
    for (std::size_t index = 0; index < value.size(); index += 2) {
        const int high = hex_value(value[index]);
        const int low = hex_value(value[index + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        const auto byte = static_cast<unsigned char>((high << 4) | low);
        output.push_back(static_cast<char>(byte));
    }
    return true;
}

bool valid_hypothesis_payload(const TranscriptHypothesis& hypothesis) {
    if (hypothesis.text.empty() ||
        hypothesis.text.size() > kMaxTranscriptBytes ||
        !has_non_whitespace(hypothesis.text) ||
        !std::isfinite(hypothesis.confidence) ||
        hypothesis.confidence < 0.0F ||
        hypothesis.confidence > 1.0F) {
        return false;
    }

    return hypothesis.kind == HypothesisKind::Partial ||
           hypothesis.kind == HypothesisKind::Final;
}

PipelineConfig checked_config(PipelineConfig config) {
    std::string error;
    if (!validate_config(config, &error)) {
        throw std::invalid_argument(error);
    }
    return config;
}

}  // namespace

bool validate_config(const PipelineConfig& config, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (config.sample_rate_hz != kSampleRateHz) {
        return fail(error, "sample_rate_hz must be 16000");
    }
    if (config.channels != kChannels) {
        return fail(error, "channels must be mono");
    }
    if (config.frame_samples == 0 ||
        config.frame_samples > kMaxFrameSamples) {
        return fail(error, "frame_samples must be between 1 and 16000");
    }
    if (!std::isfinite(config.vad_energy_threshold) ||
        config.vad_energy_threshold <= 0.0F ||
        config.vad_energy_threshold > 1.0F) {
        return fail(error, "vad_energy_threshold must be in (0, 1]");
    }
    if (!std::isfinite(config.confidence_threshold) ||
        config.confidence_threshold < 0.0F ||
        config.confidence_threshold > 1.0F) {
        return fail(error, "confidence_threshold must be in [0, 1]");
    }
    if (config.wake_word.size() > kMaxWakeWordBytes) {
        return fail(error, "wake_word is too long");
    }
    if (config.wake_word_required && !has_non_whitespace(config.wake_word)) {
        return fail(error, "wake_word is required but empty");
    }
    return true;
}

bool encode_config(
    const PipelineConfig& config,
    std::string& encoded,
    std::string* error) {
    encoded.clear();
    if (!validate_config(config, error)) {
        return false;
    }

    static_assert(sizeof(float) == sizeof(std::uint32_t));
    const std::uint32_t vad_bits = std::bit_cast<std::uint32_t>(
        config.vad_energy_threshold);
    const std::uint32_t confidence_bits = std::bit_cast<std::uint32_t>(
        config.confidence_threshold);

    encoded.reserve(160 + config.wake_word.size() * 2);
    encoded.append(kConfigHeader);
    encoded.append("sample_rate_hz=");
    encoded.append(std::to_string(config.sample_rate_hz));
    encoded.push_back('\n');
    encoded.append("channels=");
    encoded.append(std::to_string(config.channels));
    encoded.push_back('\n');
    encoded.append("frame_samples=");
    encoded.append(std::to_string(config.frame_samples));
    encoded.push_back('\n');
    encoded.append("vad_bits=");
    encoded.append(std::to_string(vad_bits));
    encoded.push_back('\n');
    encoded.append("confidence_bits=");
    encoded.append(std::to_string(confidence_bits));
    encoded.push_back('\n');
    encoded.append("wake_required=");
    encoded.push_back(config.wake_word_required ? '1' : '0');
    encoded.push_back('\n');
    encoded.append("wake_word_hex=");
    encoded.append(encode_hex(config.wake_word));
    encoded.push_back('\n');
    return true;
}

ConfigDecodeResult decode_config(std::string_view encoded) {
    ConfigDecodeResult result;
    if (!encoded.starts_with(kConfigHeader)) {
        result.error = "invalid config header";
        return result;
    }

    std::string_view fields = encoded.substr(kConfigHeader.size());
    std::string_view value;
    std::uint32_t sample_rate = 0;
    std::uint32_t channels = 0;
    std::uint32_t frame_samples = 0;
    std::uint32_t vad_bits = 0;
    std::uint32_t confidence_bits = 0;

    if (!take_field(fields, "sample_rate_hz", value) ||
        !parse_u32(value, sample_rate)) {
        result.error = "invalid sample_rate_hz field";
        return result;
    }
    if (!take_field(fields, "channels", value) ||
        !parse_u32(value, channels)) {
        result.error = "invalid channels field";
        return result;
    }
    if (!take_field(fields, "frame_samples", value) ||
        !parse_u32(value, frame_samples)) {
        result.error = "invalid frame_samples field";
        return result;
    }
    if (!take_field(fields, "vad_bits", value) ||
        !parse_u32(value, vad_bits)) {
        result.error = "invalid vad_bits field";
        return result;
    }
    if (!take_field(fields, "confidence_bits", value) ||
        !parse_u32(value, confidence_bits)) {
        result.error = "invalid confidence_bits field";
        return result;
    }

    if (!take_field(fields, "wake_required", value) ||
        (value != "0" && value != "1")) {
        result.error = "invalid wake_required field";
        return result;
    }
    const bool wake_required = value == "1";

    if (!take_field(fields, "wake_word_hex", value) || !fields.empty()) {
        result.error = "invalid wake_word_hex field";
        return result;
    }

    std::string wake_word;
    if (!decode_hex(value, wake_word)) {
        result.error = "invalid wake_word_hex value";
        return result;
    }

    result.config.sample_rate_hz = sample_rate;
    result.config.channels = channels;
    result.config.frame_samples = frame_samples;
    result.config.vad_energy_threshold = std::bit_cast<float>(vad_bits);
    result.config.confidence_threshold = std::bit_cast<float>(confidence_bits);
    result.config.wake_word_required = wake_required;
    result.config.wake_word = std::move(wake_word);

    if (!validate_config(result.config, &result.error)) {
        return result;
    }
    result.ok = true;
    return result;
}

AudioChunkFramer::AudioChunkFramer(std::uint32_t frame_samples)
    : frame_samples_(frame_samples) {
    if (frame_samples_ == 0 || frame_samples_ > kMaxFrameSamples) {
        throw std::invalid_argument(
            "frame_samples must be between 1 and 16000");
    }
    pending_.reserve(frame_samples_);
}

FrameBatch AudioChunkFramer::push(std::span<const float> mono_samples) {
    FrameBatch batch;

    for (const float sample : mono_samples) {
        if (!std::isfinite(sample) || sample < -1.0F || sample > 1.0F) {
            batch.ok = false;
            batch.error = "audio samples must be finite and in [-1, 1]";
            return batch;
        }
    }

    if (static_cast<std::uint64_t>(mono_samples.size()) >
        std::numeric_limits<std::uint64_t>::max() - total_samples_received_) {
        batch.ok = false;
        batch.error = "audio sample counter overflow";
        return batch;
    }

    for (const float sample : mono_samples) {
        pending_.push_back(sample);
        ++total_samples_received_;

        if (pending_.size() == frame_samples_) {
            AudioFrame frame;
            frame.sequence = next_sequence_++;
            frame.start_sample =
                total_samples_received_ - frame_samples_;
            frame.samples = pending_;
            batch.frames.push_back(std::move(frame));
            pending_.clear();
        }
    }
    return batch;
}

std::optional<AudioFrame> AudioChunkFramer::flush() {
    if (pending_.empty()) {
        return std::nullopt;
    }

    AudioFrame frame;
    frame.sequence = next_sequence_++;
    frame.start_sample =
        total_samples_received_ - static_cast<std::uint64_t>(pending_.size());
    frame.samples = pending_;
    pending_.clear();
    return frame;
}

void AudioChunkFramer::reset() noexcept {
    pending_.clear();
    next_sequence_ = 0;
    total_samples_received_ = 0;
}

std::uint32_t AudioChunkFramer::frame_samples() const noexcept {
    return frame_samples_;
}

std::size_t AudioChunkFramer::pending_samples() const noexcept {
    return pending_.size();
}

VadResult evaluate_vad(
    std::span<const float> mono_samples,
    float energy_threshold) {
    VadResult result;
    if (mono_samples.empty()) {
        result.error = "VAD requires at least one sample";
        return result;
    }
    if (!std::isfinite(energy_threshold) ||
        energy_threshold <= 0.0F ||
        energy_threshold > 1.0F) {
        result.error = "energy_threshold must be in (0, 1]";
        return result;
    }

    double squared_sum = 0.0;
    for (const float sample : mono_samples) {
        if (!std::isfinite(sample) || sample < -1.0F || sample > 1.0F) {
            result.error = "audio samples must be finite and in [-1, 1]";
            return result;
        }
        const double value = static_cast<double>(sample);
        squared_sum += value * value;
    }

    const double mean_square =
        squared_sum / static_cast<double>(mono_samples.size());
    result.rms = static_cast<float>(std::sqrt(mean_square));
    result.speech = result.rms >= energy_threshold;
    result.ok = true;
    return result;
}

TranscriptMerger::TranscriptMerger(float confidence_threshold)
    : confidence_threshold_(confidence_threshold) {
    if (!std::isfinite(confidence_threshold_) ||
        confidence_threshold_ < 0.0F ||
        confidence_threshold_ > 1.0F) {
        throw std::invalid_argument(
            "confidence_threshold must be in [0, 1]");
    }
}

HypothesisResult TranscriptMerger::submit(
    const TranscriptHypothesis& hypothesis) {
    if (!valid_hypothesis_payload(hypothesis)) {
        return {HypothesisStatus::RejectedInvalid, snapshot()};
    }
    if (hypothesis.confidence < confidence_threshold_) {
        return {HypothesisStatus::RejectedLowConfidence, snapshot()};
    }
    if (is_final_) {
        return {HypothesisStatus::RejectedAfterFinal, snapshot()};
    }

    text_ = hypothesis.text;
    confidence_ = hypothesis.confidence;
    has_hypothesis_ = true;
    is_final_ = hypothesis.kind == HypothesisKind::Final;

    const HypothesisStatus status = is_final_
        ? HypothesisStatus::AcceptedFinal
        : HypothesisStatus::AcceptedPartial;
    return {status, snapshot()};
}

TranscriptSnapshot TranscriptMerger::snapshot() const {
    return {text_, confidence_, is_final_, has_hypothesis_};
}

void TranscriptMerger::clear() noexcept {
    text_.clear();
    confidence_ = 0.0F;
    is_final_ = false;
    has_hypothesis_ = false;
}

bool contains_wake_word(std::string_view text, std::string_view wake_word) {
    if (wake_word.empty() || wake_word.size() > text.size()) {
        return false;
    }

    for (std::size_t start = 0;
         start + wake_word.size() <= text.size();
         ++start) {
        bool matches = true;
        for (std::size_t offset = 0; offset < wake_word.size(); ++offset) {
            if (ascii_lower(text[start + offset]) !=
                ascii_lower(wake_word[offset])) {
                matches = false;
                break;
            }
        }
        if (!matches) {
            continue;
        }

        const std::size_t end = start + wake_word.size();
        const bool left_ok =
            !is_ascii_word_character(wake_word.front()) ||
            start == 0 ||
            !is_ascii_word_character(text[start - 1]);
        const bool right_ok =
            !is_ascii_word_character(wake_word.back()) ||
            end == text.size() ||
            !is_ascii_word_character(text[end]);
        if (left_ok && right_ok) {
            return true;
        }
    }
    return false;
}

WakeWordGate::WakeWordGate(std::string wake_word, bool required)
    : wake_word_(trim_ascii_whitespace(wake_word)),
      required_(required),
      open_(!required) {
    if (wake_word_.size() > kMaxWakeWordBytes) {
        throw std::invalid_argument("wake_word is too long");
    }
    if (required_ && wake_word_.empty()) {
        throw std::invalid_argument("wake_word is required but empty");
    }
}

WakeWordResult WakeWordGate::inspect(std::string_view text) {
    if (!required_) {
        return {true, false, false};
    }

    const bool matched = contains_wake_word(text, wake_word_);
    if (open_) {
        return {true, matched, false};
    }
    if (matched) {
        open_ = true;
        return {true, true, true};
    }
    return {false, false, false};
}

bool WakeWordGate::is_open() const noexcept {
    return open_;
}

void WakeWordGate::reset() noexcept {
    open_ = !required_;
}

VoiceAsrPipelineModel::VoiceAsrPipelineModel(PipelineConfig config)
    : config_(checked_config(std::move(config))),
      framer_(config_.frame_samples),
      merger_(config_.confidence_threshold),
      wake_gate_(config_.wake_word, config_.wake_word_required) {}

AudioBatchResult VoiceAsrPipelineModel::push_audio(
    std::span<const float> mono_samples) {
    return process_frames(framer_.push(mono_samples));
}

AudioBatchResult VoiceAsrPipelineModel::flush_audio() {
    AudioBatchResult result;
    std::optional<AudioFrame> frame = framer_.flush();
    if (!frame.has_value()) {
        return result;
    }

    FrameBatch batch;
    batch.frames.push_back(std::move(*frame));
    return process_frames(std::move(batch));
}

HypothesisResult VoiceAsrPipelineModel::submit_hypothesis(
    const TranscriptHypothesis& hypothesis) {
    if (!valid_hypothesis_payload(hypothesis)) {
        return {HypothesisStatus::RejectedInvalid, merger_.snapshot()};
    }
    if (hypothesis.confidence < config_.confidence_threshold) {
        return {HypothesisStatus::RejectedLowConfidence, merger_.snapshot()};
    }

    const WakeWordResult wake = wake_gate_.inspect(hypothesis.text);
    if (!wake.allowed) {
        return {HypothesisStatus::RejectedWakeWord, merger_.snapshot()};
    }
    return merger_.submit(hypothesis);
}

const PipelineConfig& VoiceAsrPipelineModel::config() const noexcept {
    return config_;
}

TranscriptSnapshot VoiceAsrPipelineModel::transcript() const {
    return merger_.snapshot();
}

bool VoiceAsrPipelineModel::wake_gate_open() const noexcept {
    return wake_gate_.is_open();
}

void VoiceAsrPipelineModel::reset() noexcept {
    framer_.reset();
    merger_.clear();
    wake_gate_.reset();
}

AudioBatchResult VoiceAsrPipelineModel::process_frames(FrameBatch batch) {
    AudioBatchResult result;
    result.ok = batch.ok;
    result.error = std::move(batch.error);
    if (!result.ok) {
        return result;
    }

    result.frames = std::move(batch.frames);
    result.vad.reserve(result.frames.size());
    for (const AudioFrame& frame : result.frames) {
        VadResult decision = evaluate_vad(
            frame.samples, config_.vad_energy_threshold);
        if (!decision.ok) {
            result.ok = false;
            result.error = decision.error;
            result.vad.push_back(std::move(decision));
            return result;
        }
        result.vad.push_back(std::move(decision));
    }
    return result;
}

}  // namespace lumen::asrmodel

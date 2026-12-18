#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::voiceui {

enum class ActivationMode : std::uint8_t {
    PushToTalk = 0,
    WakeWord = 1
};

enum class CaptureState : std::uint8_t {
    Idle = 0,
    Armed = 1,
    Listening = 2,
    Processing = 3
};

struct TranscriptSegment {
    std::uint64_t id{};
    std::uint64_t start_ms{};
    std::uint64_t end_ms{};
    double confidence{};
    std::string text;
};

struct SpokenFeedback {
    std::uint64_t id{};
    std::uint8_t priority{};
    std::string text;
};

struct PrivacyStatus {
    bool local_only{true};
    bool recording_indicator_enabled{true};
    bool recording_active{false};
};

// Deterministic state and data model only. No ASR, TTS, or hardware output.
class VoiceInterface final {
public:
    explicit VoiceInterface(
        ActivationMode mode = ActivationMode::PushToTalk) noexcept;

    [[nodiscard]] ActivationMode activation_mode() const noexcept;
    [[nodiscard]] CaptureState state() const noexcept;
    [[nodiscard]] bool recording_active() const noexcept;
    [[nodiscard]] PrivacyStatus privacy_status() const noexcept;

    [[nodiscard]] bool set_activation_mode(ActivationMode mode) noexcept;
    [[nodiscard]] bool arm() noexcept;
    [[nodiscard]] bool disarm() noexcept;
    [[nodiscard]] bool press_to_talk() noexcept;
    [[nodiscard]] bool release_to_talk() noexcept;
    [[nodiscard]] bool wake_detected() noexcept;
    [[nodiscard]] bool begin_processing() noexcept;
    [[nodiscard]] bool finish_processing() noexcept;
    [[nodiscard]] bool barge_in() noexcept;

    [[nodiscard]] bool add_transcript_segment(TranscriptSegment segment);
    [[nodiscard]] const std::vector<TranscriptSegment>& transcript() const noexcept;

    [[nodiscard]] bool enqueue_feedback(SpokenFeedback feedback);
    [[nodiscard]] bool start_feedback();
    [[nodiscard]] bool finish_feedback() noexcept;
    [[nodiscard]] std::optional<SpokenFeedback> speaking_feedback() const;
    [[nodiscard]] const std::deque<SpokenFeedback>& pending_feedback() const noexcept;
    [[nodiscard]] std::size_t pending_feedback_count() const noexcept;

    [[nodiscard]] std::optional<std::string> encode_session() const;
    [[nodiscard]] static std::optional<VoiceInterface> decode_session(
        std::string_view bytes);

private:
    ActivationMode mode_;
    CaptureState state_;
    std::vector<TranscriptSegment> transcript_;
    std::deque<SpokenFeedback> pending_feedback_;
    std::optional<SpokenFeedback> speaking_feedback_;
};

}  // namespace lumen::voiceui

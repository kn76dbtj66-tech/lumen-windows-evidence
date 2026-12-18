#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::captureback {

// These descriptors and APIs describe a model only. They do not open or query
// an audio backend or device.
enum class BackendId : std::uint8_t {
    Wasapi,
    Asio,
    CoreAudio,
    Alsa
};

struct BackendDescriptor {
    BackendId id;
    std::string_view key;
    std::string_view label;
    std::string_view platform;
    bool model_only;
};

std::span<const BackendDescriptor> backend_descriptors() noexcept;
const BackendDescriptor* describe(BackendId id) noexcept;
std::optional<BackendId> parse_backend(std::string_view key) noexcept;

enum class SampleFormat : std::uint8_t {
    U8,
    S16,
    S24,
    S32,
    F32,
    F64
};

std::string_view sample_format_key(SampleFormat format) noexcept;
std::optional<SampleFormat> parse_sample_format(std::string_view key) noexcept;

struct AudioFormat {
    std::uint32_t sample_rate = 48000;
    std::uint16_t channels = 2;
    SampleFormat sample_format = SampleFormat::F32;

    friend bool operator==(const AudioFormat&, const AudioFormat&) = default;
};

struct CaptureCapabilities {
    std::vector<std::uint32_t> sample_rates;
    std::vector<std::uint16_t> channel_counts;
    std::vector<SampleFormat> sample_formats;
};

struct CaptureRequest {
    // Preference order is preserved during negotiation.
    std::vector<std::uint32_t> sample_rates;
    std::vector<std::uint16_t> channel_counts;
    std::vector<SampleFormat> sample_formats;
};

enum class NegotiationError : std::uint8_t {
    None,
    InvalidRequest,
    NoSupportedSampleRate,
    NoSupportedChannelCount,
    NoSupportedSampleFormat
};

struct NegotiationResult {
    std::optional<AudioFormat> selected;
    NegotiationError error = NegotiationError::InvalidRequest;

    explicit operator bool() const noexcept {
        return selected.has_value();
    }
};

NegotiationResult negotiate(
    const CaptureRequest& request,
    const CaptureCapabilities& capabilities) noexcept;

enum class StreamState : std::uint8_t {
    Closed,
    Ready,
    Starting,
    Running,
    Stopping,
    Faulted
};

enum class StreamEvent : std::uint8_t {
    Configure,
    Start,
    StartSucceeded,
    Stop,
    StopSucceeded,
    Failure,
    Recover,
    Close
};

enum class TransitionError : std::uint8_t {
    None,
    InvalidTransition
};

struct TransitionResult {
    bool accepted;
    StreamState from;
    StreamState to;
    TransitionError error;
};

class StreamMachine {
public:
    TransitionResult apply(StreamEvent event) noexcept;

    StreamState state() const noexcept {
        return state_;
    }

    bool configured() const noexcept {
        return configured_;
    }

private:
    StreamState state_ = StreamState::Closed;
    bool configured_ = false;
};

enum class CaptureError : std::uint8_t {
    Transient,
    DeviceUnavailable,
    UnsupportedFormat,
    PermissionDenied,
    Fatal
};

enum class RecoveryAction : std::uint8_t {
    Retry,
    WaitForDevice,
    Stop
};

struct RecoveryPolicy {
    std::uint32_t max_retries = 3;
    std::uint32_t initial_delay_ms = 100;
    std::uint32_t max_delay_ms = 2000;
};

struct RecoveryDecision {
    RecoveryAction action = RecoveryAction::Stop;
    std::uint32_t delay_ms = 0;
};

// retry_number is one-based for transient errors.
RecoveryDecision recovery_for(
    const RecoveryPolicy& policy,
    CaptureError error,
    std::uint32_t retry_number) noexcept;

struct BackendConfig {
    BackendId backend = BackendId::Wasapi;
    AudioFormat format{};
    bool exclusive = false;
    std::uint32_t buffer_frames = 256;

    friend bool operator==(const BackendConfig&, const BackendConfig&) = default;
};

enum class ConfigError : std::uint8_t {
    None,
    InvalidConfig,
    InvalidVersion,
    InvalidFieldCount,
    InvalidField,
    InvalidValue
};

struct ConfigEncodeResult {
    std::string text;
    ConfigError error = ConfigError::InvalidConfig;

    explicit operator bool() const noexcept {
        return error == ConfigError::None;
    }
};

struct ConfigDecodeResult {
    std::optional<BackendConfig> config;
    ConfigError error = ConfigError::InvalidConfig;

    explicit operator bool() const noexcept {
        return config.has_value();
    }
};

// Encodes a canonical, versioned key/value form; decoding accepts that form
// with fields in the same order.
ConfigEncodeResult encode_backend_config(const BackendConfig& config);
ConfigDecodeResult decode_backend_config(std::string_view text);

} // namespace lumen::captureback

#include "lumen/captureback/captureback.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <system_error>

namespace lumen::captureback {
namespace {

constexpr std::array<BackendDescriptor, 4> kBackends{{
    {BackendId::Wasapi, "wasapi", "WASAPI", "Windows", true},
    {BackendId::Asio, "asio", "ASIO", "Windows", true},
    {BackendId::CoreAudio, "coreaudio", "Core Audio", "Apple platforms", true},
    {BackendId::Alsa, "alsa", "ALSA", "Linux", true},
}};

constexpr std::string_view kConfigVersion = "lumen-capture-backend-v1";

template <typename T>
bool contains(const std::vector<T>& values, T value) noexcept {
    return std::find(values.begin(), values.end(), value) != values.end();
}

template <typename T>
std::optional<T> first_supported(
    const std::vector<T>& preferences,
    const std::vector<T>& supported) noexcept {
    for (const T value : preferences) {
        if (contains(supported, value)) {
            return value;
        }
    }
    return std::nullopt;
}

bool valid_sample_format(SampleFormat format) noexcept {
    return !sample_format_key(format).empty();
}

template <typename T>
bool parse_unsigned(std::string_view text, T& value) noexcept {
    if (text.empty()) {
        return false;
    }

    T parsed{};
    const char* const begin = text.data();
    const char* const end = begin + text.size();
    const auto result = std::from_chars(begin, end, parsed, 10);
    if (result.ec != std::errc{} || result.ptr != end) {
        return false;
    }

    value = parsed;
    return true;
}

bool field_value(
    std::string_view field,
    std::string_view prefix,
    std::string_view& value) noexcept {
    if (!field.starts_with(prefix)) {
        return false;
    }
    value = field.substr(prefix.size());
    return true;
}

} // namespace

std::span<const BackendDescriptor> backend_descriptors() noexcept {
    return {kBackends.data(), kBackends.size()};
}

const BackendDescriptor* describe(BackendId id) noexcept {
    for (const auto& backend : kBackends) {
        if (backend.id == id) {
            return &backend;
        }
    }
    return nullptr;
}

std::optional<BackendId> parse_backend(std::string_view key) noexcept {
    for (const auto& backend : kBackends) {
        if (backend.key == key) {
            return backend.id;
        }
    }
    return std::nullopt;
}

std::string_view sample_format_key(SampleFormat format) noexcept {
    switch (format) {
    case SampleFormat::U8:
        return "u8";
    case SampleFormat::S16:
        return "s16";
    case SampleFormat::S24:
        return "s24";
    case SampleFormat::S32:
        return "s32";
    case SampleFormat::F32:
        return "f32";
    case SampleFormat::F64:
        return "f64";
    }
    return {};
}

std::optional<SampleFormat> parse_sample_format(std::string_view key) noexcept {
    for (const auto format : {
             SampleFormat::U8,
             SampleFormat::S16,
             SampleFormat::S24,
             SampleFormat::S32,
             SampleFormat::F32,
             SampleFormat::F64}) {
        if (sample_format_key(format) == key) {
            return format;
        }
    }
    return std::nullopt;
}

NegotiationResult negotiate(
    const CaptureRequest& request,
    const CaptureCapabilities& capabilities) noexcept {
    if (request.sample_rates.empty() ||
        request.channel_counts.empty() ||
        request.sample_formats.empty()) {
        return {std::nullopt, NegotiationError::InvalidRequest};
    }

    const auto rate =
        first_supported(request.sample_rates, capabilities.sample_rates);
    if (!rate) {
        return {std::nullopt, NegotiationError::NoSupportedSampleRate};
    }

    const auto channels =
        first_supported(request.channel_counts, capabilities.channel_counts);
    if (!channels) {
        return {std::nullopt, NegotiationError::NoSupportedChannelCount};
    }

    const auto format =
        first_supported(request.sample_formats, capabilities.sample_formats);
    if (!format) {
        return {std::nullopt, NegotiationError::NoSupportedSampleFormat};
    }

    return {
        AudioFormat{*rate, *channels, *format},
        NegotiationError::None};
}

TransitionResult StreamMachine::apply(StreamEvent event) noexcept {
    const StreamState from = state_;
    bool accepted = false;

    switch (event) {
    case StreamEvent::Configure:
        if (state_ == StreamState::Closed || state_ == StreamState::Ready) {
            configured_ = true;
            state_ = StreamState::Ready;
            accepted = true;
        }
        break;

    case StreamEvent::Start:
        if (state_ == StreamState::Ready) {
            state_ = StreamState::Starting;
            accepted = true;
        }
        break;

    case StreamEvent::StartSucceeded:
        if (state_ == StreamState::Starting) {
            state_ = StreamState::Running;
            accepted = true;
        }
        break;

    case StreamEvent::Stop:
        if (state_ == StreamState::Starting || state_ == StreamState::Running) {
            state_ = StreamState::Stopping;
            accepted = true;
        }
        break;

    case StreamEvent::StopSucceeded:
        if (state_ == StreamState::Stopping) {
            state_ = StreamState::Ready;
            accepted = true;
        }
        break;

    case StreamEvent::Failure:
        if (state_ != StreamState::Closed) {
            state_ = StreamState::Faulted;
            accepted = true;
        }
        break;

    case StreamEvent::Recover:
        if (state_ == StreamState::Faulted) {
            state_ = configured_ ? StreamState::Ready : StreamState::Closed;
            accepted = true;
        }
        break;

    case StreamEvent::Close:
        state_ = StreamState::Closed;
        configured_ = false;
        accepted = true;
        break;
    }

    return {
        accepted,
        from,
        state_,
        accepted ? TransitionError::None : TransitionError::InvalidTransition};
}

RecoveryDecision recovery_for(
    const RecoveryPolicy& policy,
    CaptureError error,
    std::uint32_t retry_number) noexcept {
    switch (error) {
    case CaptureError::DeviceUnavailable:
        return {RecoveryAction::WaitForDevice, 0};

    case CaptureError::Transient:
        if (retry_number == 0 || retry_number > policy.max_retries) {
            return {RecoveryAction::Stop, 0};
        }
        break;

    case CaptureError::UnsupportedFormat:
    case CaptureError::PermissionDenied:
    case CaptureError::Fatal:
        return {RecoveryAction::Stop, 0};
    }

    const std::uint32_t limit = policy.max_delay_ms;
    std::uint32_t delay = std::min(policy.initial_delay_ms, limit);
    if (delay == 0) {
        return {RecoveryAction::Retry, 0};
    }

    for (std::uint32_t step = 1;
         step < retry_number && delay < limit;
         ++step) {
        if (delay > limit / 2U) {
            delay = limit;
        } else {
            delay *= 2U;
        }
    }

    return {RecoveryAction::Retry, delay};
}

ConfigEncodeResult encode_backend_config(const BackendConfig& config) {
    const auto* const backend = describe(config.backend);
    if (backend == nullptr ||
        config.format.sample_rate == 0 ||
        config.format.channels == 0 ||
        !valid_sample_format(config.format.sample_format) ||
        config.buffer_frames == 0) {
        return {{}, ConfigError::InvalidConfig};
    }

    std::string text{kConfigVersion};
    text += ";backend=";
    text += backend->key;
    text += ";sample_rate=";
    text += std::to_string(config.format.sample_rate);
    text += ";channels=";
    text += std::to_string(config.format.channels);
    text += ";sample_format=";
    text += sample_format_key(config.format.sample_format);
    text += ";exclusive=";
    text += config.exclusive ? "true" : "false";
    text += ";buffer_frames=";
    text += std::to_string(config.buffer_frames);

    return {std::move(text), ConfigError::None};
}

ConfigDecodeResult decode_backend_config(std::string_view text) {
    std::array<std::string_view, 7> fields{};
    std::size_t count = 0;
    std::size_t position = 0;

    while (true) {
        if (count == fields.size()) {
            return {std::nullopt, ConfigError::InvalidFieldCount};
        }

        const std::size_t separator = text.find(';', position);
        fields[count++] = text.substr(
            position,
            separator == std::string_view::npos
                ? std::string_view::npos
                : separator - position);

        if (separator == std::string_view::npos) {
            break;
        }
        position = separator + 1;
    }

    if (count != fields.size()) {
        return {std::nullopt, ConfigError::InvalidFieldCount};
    }
    if (fields[0] != kConfigVersion) {
        return {std::nullopt, ConfigError::InvalidVersion};
    }

    std::string_view backend_text;
    std::string_view rate_text;
    std::string_view channels_text;
    std::string_view format_text;
    std::string_view exclusive_text;
    std::string_view buffer_text;

    if (!field_value(fields[1], "backend=", backend_text) ||
        !field_value(fields[2], "sample_rate=", rate_text) ||
        !field_value(fields[3], "channels=", channels_text) ||
        !field_value(fields[4], "sample_format=", format_text) ||
        !field_value(fields[5], "exclusive=", exclusive_text) ||
        !field_value(fields[6], "buffer_frames=", buffer_text)) {
        return {std::nullopt, ConfigError::InvalidField};
    }

    const auto backend = parse_backend(backend_text);
    const auto format = parse_sample_format(format_text);
    if (!backend || !format) {
        return {std::nullopt, ConfigError::InvalidValue};
    }

    BackendConfig config;
    config.backend = *backend;
    config.format.sample_format = *format;

    if (!parse_unsigned(rate_text, config.format.sample_rate) ||
        !parse_unsigned(channels_text, config.format.channels) ||
        !parse_unsigned(buffer_text, config.buffer_frames)) {
        return {std::nullopt, ConfigError::InvalidValue};
    }

    if (exclusive_text == "true") {
        config.exclusive = true;
    } else if (exclusive_text == "false") {
        config.exclusive = false;
    } else {
        return {std::nullopt, ConfigError::InvalidValue};
    }

    if (config.format.sample_rate == 0 ||
        config.format.channels == 0 ||
        config.buffer_frames == 0) {
        return {std::nullopt, ConfigError::InvalidValue};
    }

    return {config, ConfigError::None};
}

} // namespace lumen::captureback

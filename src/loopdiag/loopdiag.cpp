#include "lumen/loopdiag/loopdiag.hpp"

#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace lumen::loopdiag {
namespace {

void validate_model(const CableModel& cable, const DiagnosticConfig& config) {
    if (!std::isfinite(cable.length_m) || cable.length_m < 0.0) {
        throw std::invalid_argument("cable length must be finite and non-negative");
    }
    if (!std::isfinite(cable.propagation_us_per_meter) ||
        cable.propagation_us_per_meter < 0.0) {
        throw std::invalid_argument(
            "propagation delay must be finite and non-negative");
    }
    if (!std::isfinite(cable.noise_rate) ||
        cable.noise_rate < 0.0 || cable.noise_rate > 1.0) {
        throw std::invalid_argument("noise rate must be between 0 and 1");
    }
    if (!std::isfinite(cable.reflection_rate) ||
        cable.reflection_rate < 0.0 || cable.reflection_rate > 1.0) {
        throw std::invalid_argument("reflection rate must be between 0 and 1");
    }
    if (!std::isfinite(config.max_channel_error_rate) ||
        config.max_channel_error_rate < 0.0 ||
        config.max_channel_error_rate > 1.0) {
        throw std::invalid_argument(
            "maximum channel error rate must be between 0 and 1");
    }
    if (!std::isfinite(config.max_total_error_rate) ||
        config.max_total_error_rate < 0.0 ||
        config.max_total_error_rate > 1.0) {
        throw std::invalid_argument(
            "maximum total error rate must be between 0 and 1");
    }
}

std::uint64_t mix64(std::uint64_t value) noexcept {
    value += 0x9e3779b97f4a7c15ULL;
    value = (value ^ (value >> 30U)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27U)) * 0x94d049bb133111ebULL;
    return value ^ (value >> 31U);
}

std::uint64_t sample_hash(
    std::uint64_t sequence,
    std::size_t channel,
    std::uint64_t salt) noexcept {
    return mix64(sequence ^ mix64(static_cast<std::uint64_t>(channel) + salt));
}

bool occurs(std::uint64_t hash, double rate) noexcept {
    if (rate <= 0.0) {
        return false;
    }
    if (rate >= 1.0) {
        return true;
    }

    const double unit =
        static_cast<double>(hash >> 11U) * (1.0 / 9007199254740992.0);
    return unit < rate;
}

std::uint8_t corruption_mask(std::uint64_t hash) noexcept {
    std::uint8_t mask = static_cast<std::uint8_t>((hash >> 32U) & 0xffU);
    if (mask == 0U) {
        mask = 0x01U;
    }
    return mask;
}

std::uint64_t propagation_delay_us(const CableModel& cable) {
    const long double delay =
        static_cast<long double>(cable.length_m) *
        static_cast<long double>(cable.propagation_us_per_meter);
    const long double rounded = std::ceil(delay);
    const long double maximum =
        static_cast<long double>(std::numeric_limits<std::uint64_t>::max());

    if (rounded > maximum) {
        throw std::overflow_error("simulated propagation delay is too large");
    }
    return static_cast<std::uint64_t>(rounded);
}

std::uint64_t add_checked(std::uint64_t left, std::uint64_t right) {
    if (right > std::numeric_limits<std::uint64_t>::max() - left) {
        throw std::overflow_error("virtual clock timestamp overflow");
    }
    return left + right;
}

} // namespace

VirtualClock::VirtualClock(std::uint64_t start_us) noexcept
    : now_us_(start_us) {}

std::uint64_t VirtualClock::now_us() const noexcept {
    return now_us_;
}

void VirtualClock::advance(std::uint64_t delta_us) {
    now_us_ = add_checked(now_us_, delta_us);
}

LoopbackDiagnostics::LoopbackDiagnostics(
    VirtualClock& clock,
    CableModel cable,
    DiagnosticConfig config)
    : clock_(clock),
      cable_(std::move(cable)),
      config_(config) {
    validate_model(cable_, config_);
}

Frame LoopbackDiagnostics::send_frame(const Frame& frame) {
    const std::uint64_t receive_us =
        add_checked(clock_.now_us(), propagation_delay_us(cable_));

    Frame received;
    received.sequence = frame.sequence;
    received.timestamp_us = receive_us;
    received.channels = frame.channels;

    if (cable_.electrical_fault == ElectricalFault::open) {
        for (std::uint8_t& value : received.channels) {
            value = 0U;
        }
    } else if (cable_.electrical_fault == ElectricalFault::short_circuit) {
        for (std::uint8_t& value : received.channels) {
            value = 0xffU;
        }
    } else {
        constexpr std::uint64_t reflection_salt = 0x243f6a8885a308d3ULL;
        constexpr std::uint64_t noise_salt = 0x13198a2e03707344ULL;

        for (std::size_t index = 0; index < received.channels.size(); ++index) {
            const std::uint64_t reflected =
                sample_hash(frame.sequence, index, reflection_salt);
            if (occurs(reflected, cable_.reflection_rate)) {
                received.channels[index] = static_cast<std::uint8_t>(
                    received.channels[index] ^ corruption_mask(reflected));
            }

            const std::uint64_t noise =
                sample_hash(frame.sequence, index, noise_salt);
            if (occurs(noise, cable_.noise_rate)) {
                received.channels[index] = static_cast<std::uint8_t>(
                    received.channels[index] ^ corruption_mask(noise));
            }
        }
    }

    ++frames_sent_;
    ++frames_received_;

    const std::size_t compared_channels =
        frame.channels.size() > received.channels.size()
            ? frame.channels.size()
            : received.channels.size();

    if (channel_stats_.size() < compared_channels) {
        channel_stats_.resize(compared_channels);
    }

    for (std::size_t index = 0; index < compared_channels; ++index) {
        ChannelAccumulator& stats = channel_stats_[index];
        ++stats.samples;
        ++total_channel_samples_;

        const bool has_expected = index < frame.channels.size();
        const bool has_received = index < received.channels.size();
        if (!has_expected || !has_received ||
            frame.channels[index] != received.channels[index]) {
            ++stats.errors;
            ++total_channel_errors_;
        }
    }

    if (has_previous_receive_) {
        const std::uint64_t interval_us = receive_us - previous_receive_us_;
        const std::uint64_t expected_us = config_.expected_frame_period_us;
        const std::uint64_t jitter =
            interval_us > expected_us
                ? interval_us - expected_us
                : expected_us - interval_us;

        ++jitter_samples_;
        jitter_sum_us_ += static_cast<long double>(jitter);
        if (jitter > max_abs_jitter_us_) {
            max_abs_jitter_us_ = jitter;
        }
    }

    has_previous_receive_ = true;
    previous_receive_us_ = receive_us;
    return received;
}

DiagnosticReport LoopbackDiagnostics::report() const {
    DiagnosticReport result;
    result.frames_sent = frames_sent_;
    result.frames_received = frames_received_;
    result.total_channel_errors = total_channel_errors_;
    result.total_channel_samples = total_channel_samples_;

    if (total_channel_samples_ != 0U) {
        result.total_error_rate =
            static_cast<double>(total_channel_errors_) /
            static_cast<double>(total_channel_samples_);
    }

    result.channels.reserve(channel_stats_.size());
    for (std::size_t index = 0; index < channel_stats_.size(); ++index) {
        const ChannelAccumulator& stats = channel_stats_[index];
        ChannelStats channel;
        channel.channel = index;
        channel.errors = stats.errors;
        channel.samples = stats.samples;
        if (stats.samples != 0U) {
            channel.error_rate =
                static_cast<double>(stats.errors) /
                static_cast<double>(stats.samples);
        }
        result.channels.push_back(channel);
    }

    result.timing.jitter_samples = jitter_samples_;
    result.timing.max_abs_jitter_us = max_abs_jitter_us_;
    if (jitter_samples_ != 0U) {
        result.timing.mean_abs_jitter_us =
            static_cast<double>(
                jitter_sum_us_ / static_cast<long double>(jitter_samples_));
    }

    if (cable_.electrical_fault == ElectricalFault::open) {
        result.detected_faults.push_back(FaultKind::open);
    } else if (cable_.electrical_fault == ElectricalFault::short_circuit) {
        result.detected_faults.push_back(FaultKind::short_circuit);
    }
    if (!cable_.terminated || cable_.reflection_rate > 0.0) {
        result.detected_faults.push_back(FaultKind::termination_missing);
    }
    if (cable_.noise_rate > 0.0) {
        result.detected_faults.push_back(FaultKind::noise);
    }

    if (result.frames_received < config_.minimum_frames) {
        result.failures.emplace_back("minimum frame count not reached");
    }
    if (result.total_error_rate > config_.max_total_error_rate) {
        result.failures.emplace_back("total channel error rate exceeds threshold");
    }
    for (const ChannelStats& channel : result.channels) {
        if (channel.error_rate > config_.max_channel_error_rate) {
            result.failures.emplace_back(
                "channel " + std::to_string(channel.channel) +
                " error rate exceeds threshold");
        }
    }
    if (result.timing.max_abs_jitter_us > config_.max_timing_jitter_us) {
        result.failures.emplace_back("frame timing jitter exceeds threshold");
    }
    if (config_.fail_on_classified_fault &&
        !result.detected_faults.empty()) {
        result.failures.emplace_back("classified cable fault detected");
    }

    result.passed = result.failures.empty();
    result.text = format_report(result);
    return result;
}

const char* to_string(FaultKind fault) noexcept {
    switch (fault) {
    case FaultKind::open:
        return "open";
    case FaultKind::short_circuit:
        return "short";
    case FaultKind::termination_missing:
        return "termination-missing";
    case FaultKind::noise:
        return "noise";
    }
    return "unknown";
}

std::string format_report(const DiagnosticReport& report) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "LUMEN simulated loopback diagnostics\n";
    out << "result: " << (report.passed ? "PASS" : "FAIL") << '\n';
    out << "frames: " << report.frames_received << '/'
        << report.frames_sent << '\n';
    out << "channel errors: " << report.total_channel_errors << '/'
        << report.total_channel_samples << " ("
        << std::fixed << std::setprecision(6) << report.total_error_rate
        << ")\n";
    out << "timing jitter: max "
        << report.timing.max_abs_jitter_us << " us, mean "
        << std::fixed << std::setprecision(3)
        << report.timing.mean_abs_jitter_us << " us\n";

    out << "faults:";
    if (report.detected_faults.empty()) {
        out << " none";
    } else {
        for (FaultKind fault : report.detected_faults) {
            out << ' ' << to_string(fault);
        }
    }
    out << '\n';

    for (const ChannelStats& channel : report.channels) {
        out << "channel " << channel.channel << ": " << channel.errors << '/'
            << channel.samples << " ("
            << std::fixed << std::setprecision(6) << channel.error_rate
            << ")\n";
    }
    for (const std::string& failure : report.failures) {
        out << "failure: " << failure << '\n';
    }
    return out.str();
}

} // namespace lumen::loopdiag

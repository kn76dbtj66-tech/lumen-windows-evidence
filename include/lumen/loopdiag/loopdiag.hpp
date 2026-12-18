#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::loopdiag {

// This module simulates loopback only. It has no physical output path.
enum class ElectricalFault {
    none,
    open,
    short_circuit
};

enum class FaultKind {
    open,
    short_circuit,
    termination_missing,
    noise
};

struct CableModel {
    double length_m{0.0};
    bool terminated{true};
    double noise_rate{0.0};
    double reflection_rate{0.0};
    double propagation_us_per_meter{0.005};
    ElectricalFault electrical_fault{ElectricalFault::none};
};

struct DiagnosticConfig {
    std::uint64_t expected_frame_period_us{0};
    std::uint64_t max_timing_jitter_us{0};
    double max_channel_error_rate{0.0};
    double max_total_error_rate{0.0};
    std::size_t minimum_frames{1};
    bool fail_on_classified_fault{true};
};

struct Frame {
    std::uint64_t sequence{0};
    std::uint64_t timestamp_us{0};
    std::vector<std::uint8_t> channels;
};

struct ChannelStats {
    std::size_t channel{0};
    std::uint64_t errors{0};
    std::uint64_t samples{0};
    double error_rate{0.0};
};

struct TimingStats {
    std::uint64_t jitter_samples{0};
    std::uint64_t max_abs_jitter_us{0};
    double mean_abs_jitter_us{0.0};
};

struct DiagnosticReport {
    std::uint64_t frames_sent{0};
    std::uint64_t frames_received{0};
    std::uint64_t total_channel_errors{0};
    std::uint64_t total_channel_samples{0};
    double total_error_rate{0.0};
    std::vector<ChannelStats> channels;
    TimingStats timing;
    std::vector<FaultKind> detected_faults;
    bool passed{false};
    std::vector<std::string> failures;
    std::string text;
};

class VirtualClock {
public:
    explicit VirtualClock(std::uint64_t start_us = 0) noexcept;

    std::uint64_t now_us() const noexcept;
    void advance(std::uint64_t delta_us);

private:
    std::uint64_t now_us_;
};

class LoopbackDiagnostics {
public:
    LoopbackDiagnostics(
        VirtualClock& clock,
        CableModel cable,
        DiagnosticConfig config = {});

    // Returns the simulated receive frame and records the comparison.
    Frame send_frame(const Frame& frame);
    DiagnosticReport report() const;

private:
    struct ChannelAccumulator {
        std::uint64_t errors{0};
        std::uint64_t samples{0};
    };

    VirtualClock& clock_;
    CableModel cable_;
    DiagnosticConfig config_;
    std::uint64_t frames_sent_{0};
    std::uint64_t frames_received_{0};
    std::uint64_t total_channel_errors_{0};
    std::uint64_t total_channel_samples_{0};
    std::vector<ChannelAccumulator> channel_stats_;
    bool has_previous_receive_{false};
    std::uint64_t previous_receive_us_{0};
    std::uint64_t jitter_samples_{0};
    std::uint64_t max_abs_jitter_us_{0};
    long double jitter_sum_us_{0.0L};
};

const char* to_string(FaultKind fault) noexcept;
std::string format_report(const DiagnosticReport& report);

} // namespace lumen::loopdiag

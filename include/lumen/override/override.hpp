#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::override {

using Milliseconds = std::int64_t;

enum class Mode {
    AUTO,
    ASSIST,
    MANUAL,
    LOCKED,
};

enum class ConfidenceBand {
    UNKNOWN,
    LOW,
    MEDIUM,
    HIGH,
};

enum class ErrorCode {
    NONE,
    INVALID_VALUE,
    INVALID_CONFIDENCE,
    INVALID_DURATION,
    CLOCK_REGRESSION,
    LOCKED,
    BLACKOUT_LATCHED,
    NOT_MANUAL,
    NOT_ASSIST,
    NO_ACTIVE_OVERRIDE,
    INVALID_MODE_TRANSITION,
};

enum class AuditKind {
    AUTOMATION_UPDATED,
    ASSIST_TARGET_UPDATED,
    GRAB,
    MANUAL_UPDATED,
    RELEASE,
    RAMP_COMPLETED,
    MODE_CHANGED,
    BLACKOUT_LATCHED,
    BLACKOUT_CLEARED,
};

std::string_view to_string(Mode mode) noexcept;
std::string_view to_string(ConfidenceBand band) noexcept;
std::string_view to_string(ErrorCode code) noexcept;
std::string_view to_string(AuditKind kind) noexcept;

ConfidenceBand confidence_band_for(double confidence) noexcept;

struct Error {
    ErrorCode code{ErrorCode::NONE};
    std::string message;
};

class Status {
public:
    static Status success() noexcept;
    static Status failure(ErrorCode code, std::string_view message = {});

    bool ok() const noexcept;
    explicit operator bool() const noexcept;
    const Error& error() const noexcept;

private:
    explicit Status(Error error);

    Error error_;
};

struct Snapshot {
    Milliseconds now_ms{0};
    Mode mode{Mode::AUTO};
    double effective_value{0.0};
    double automation_value{0.0};
    std::optional<double> assist_value;
    std::optional<double> manual_value;
    double confidence{0.0};
    ConfidenceBand confidence_band{ConfidenceBand::UNKNOWN};
    bool confidence_known{false};
    bool ramping{false};
    Milliseconds ramp_remaining_ms{0};
    bool blackout_latched{false};
};

struct AuditEvent {
    Milliseconds time_ms{0};
    AuditKind kind{AuditKind::MODE_CHANGED};
    Mode mode{Mode::AUTO};
    std::string actor;
    std::string detail;
    std::optional<double> command_value;
    double effective_value{0.0};
};

class Controller {
public:
    explicit Controller(Milliseconds initial_time_ms = 0) noexcept;

    // MANUAL is entered through grab(); use release() to return from it.
    Status set_mode(Mode mode, std::string_view actor = "operator");
    Status update_automation(
        double value,
        double confidence,
        std::string_view actor = "automation");
    Status set_assist_target(
        double value,
        std::string_view actor = "assistant");
    Status grab(double value, std::string_view actor = "operator");
    Status grab(std::string_view actor = "operator");
    Status set_manual_value(
        double value,
        std::string_view actor = "operator");
    Status release(
        Milliseconds ramp_duration_ms,
        std::string_view actor = "operator");

    Status advance_to(Milliseconds now_ms);
    Status latch_blackout(std::string_view actor = "operator");
    Status clear_blackout(std::string_view actor = "operator");

    Snapshot snapshot() const noexcept;
    const std::vector<AuditEvent>& audit_log() const noexcept;

private:
    static bool valid_unit_value(double value) noexcept;

    double target_for(Mode mode) const noexcept;
    double ramp_value() const noexcept;
    double unconstrained_value() const noexcept;
    double effective_value() const noexcept;

    void retarget_ramp(double current_value, double new_target) noexcept;
    void record(
        AuditKind kind,
        std::string_view actor,
        std::optional<double> command_value,
        std::string_view detail);

    Milliseconds now_ms_{0};
    Mode mode_{Mode::AUTO};
    Mode return_mode_{Mode::AUTO};
    double automation_value_{0.0};
    std::optional<double> assist_value_;
    std::optional<double> manual_value_;
    double confidence_{0.0};
    bool confidence_known_{false};
    double locked_value_{0.0};
    bool blackout_latched_{false};

    bool ramping_{false};
    Milliseconds ramp_start_ms_{0};
    Milliseconds ramp_end_ms_{0};
    double ramp_from_{0.0};
    double ramp_to_{0.0};

    std::vector<AuditEvent> audit_;
};

} // namespace lumen::override

#include "lumen/override/override.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace lumen::override {

std::string_view to_string(Mode mode) noexcept {
    switch (mode) {
    case Mode::AUTO:
        return "AUTO";
    case Mode::ASSIST:
        return "ASSIST";
    case Mode::MANUAL:
        return "MANUAL";
    case Mode::LOCKED:
        return "LOCKED";
    }
    return "UNKNOWN";
}

std::string_view to_string(ConfidenceBand band) noexcept {
    switch (band) {
    case ConfidenceBand::UNKNOWN:
        return "UNKNOWN";
    case ConfidenceBand::LOW:
        return "LOW";
    case ConfidenceBand::MEDIUM:
        return "MEDIUM";
    case ConfidenceBand::HIGH:
        return "HIGH";
    }
    return "UNKNOWN";
}

std::string_view to_string(ErrorCode code) noexcept {
    switch (code) {
    case ErrorCode::NONE:
        return "NONE";
    case ErrorCode::INVALID_VALUE:
        return "INVALID_VALUE";
    case ErrorCode::INVALID_CONFIDENCE:
        return "INVALID_CONFIDENCE";
    case ErrorCode::INVALID_DURATION:
        return "INVALID_DURATION";
    case ErrorCode::CLOCK_REGRESSION:
        return "CLOCK_REGRESSION";
    case ErrorCode::LOCKED:
        return "LOCKED";
    case ErrorCode::BLACKOUT_LATCHED:
        return "BLACKOUT_LATCHED";
    case ErrorCode::NOT_MANUAL:
        return "NOT_MANUAL";
    case ErrorCode::NOT_ASSIST:
        return "NOT_ASSIST";
    case ErrorCode::NO_ACTIVE_OVERRIDE:
        return "NO_ACTIVE_OVERRIDE";
    case ErrorCode::INVALID_MODE_TRANSITION:
        return "INVALID_MODE_TRANSITION";
    }
    return "UNKNOWN";
}

std::string_view to_string(AuditKind kind) noexcept {
    switch (kind) {
    case AuditKind::AUTOMATION_UPDATED:
        return "AUTOMATION_UPDATED";
    case AuditKind::ASSIST_TARGET_UPDATED:
        return "ASSIST_TARGET_UPDATED";
    case AuditKind::GRAB:
        return "GRAB";
    case AuditKind::MANUAL_UPDATED:
        return "MANUAL_UPDATED";
    case AuditKind::RELEASE:
        return "RELEASE";
    case AuditKind::RAMP_COMPLETED:
        return "RAMP_COMPLETED";
    case AuditKind::MODE_CHANGED:
        return "MODE_CHANGED";
    case AuditKind::BLACKOUT_LATCHED:
        return "BLACKOUT_LATCHED";
    case AuditKind::BLACKOUT_CLEARED:
        return "BLACKOUT_CLEARED";
    }
    return "UNKNOWN";
}

ConfidenceBand confidence_band_for(double confidence) noexcept {
    if (!std::isfinite(confidence) || confidence < 0.0 || confidence > 1.0) {
        return ConfidenceBand::UNKNOWN;
    }
    if (confidence < 0.4) {
        return ConfidenceBand::LOW;
    }
    if (confidence < 0.75) {
        return ConfidenceBand::MEDIUM;
    }
    return ConfidenceBand::HIGH;
}

Status::Status(Error error) : error_(std::move(error)) {}

Status Status::success() noexcept {
    return Status(Error{});
}

Status Status::failure(ErrorCode code, std::string_view message) {
    std::string text = message.empty() ? std::string(to_string(code))
                                       : std::string(message);
    return Status(Error{code, std::move(text)});
}

bool Status::ok() const noexcept {
    return error_.code == ErrorCode::NONE;
}

Status::operator bool() const noexcept {
    return ok();
}

const Error& Status::error() const noexcept {
    return error_;
}

Controller::Controller(Milliseconds initial_time_ms) noexcept
    : now_ms_(initial_time_ms) {}

bool Controller::valid_unit_value(double value) noexcept {
    return std::isfinite(value) && value >= 0.0 && value <= 1.0;
}

double Controller::target_for(Mode mode) const noexcept {
    switch (mode) {
    case Mode::AUTO:
        return automation_value_;
    case Mode::ASSIST:
        return assist_value_.value_or(automation_value_);
    case Mode::MANUAL:
        return manual_value_.value_or(automation_value_);
    case Mode::LOCKED:
        return locked_value_;
    }
    return automation_value_;
}

double Controller::ramp_value() const noexcept {
    if (!ramping_ || now_ms_ <= ramp_start_ms_) {
        return ramping_ ? ramp_from_ : target_for(mode_);
    }
    if (now_ms_ >= ramp_end_ms_) {
        return ramp_to_;
    }

    const long double elapsed =
        static_cast<long double>(now_ms_) -
        static_cast<long double>(ramp_start_ms_);
    const long double duration =
        static_cast<long double>(ramp_end_ms_) -
        static_cast<long double>(ramp_start_ms_);
    const double fraction = static_cast<double>(elapsed / duration);
    return std::lerp(ramp_from_, ramp_to_, fraction);
}

double Controller::unconstrained_value() const noexcept {
    return ramping_ ? ramp_value() : target_for(mode_);
}

double Controller::effective_value() const noexcept {
    return blackout_latched_ ? 0.0 : unconstrained_value();
}

void Controller::retarget_ramp(
    double current_value,
    double new_target) noexcept {
    if (!ramping_) {
        return;
    }
    if (now_ms_ >= ramp_end_ms_) {
        ramping_ = false;
        return;
    }
    ramp_from_ = current_value;
    ramp_to_ = new_target;
    ramp_start_ms_ = now_ms_;
}

void Controller::record(
    AuditKind kind,
    std::string_view actor,
    std::optional<double> command_value,
    std::string_view detail) {
    const std::string recorded_actor =
        actor.empty() ? std::string("unknown") : std::string(actor);
    audit_.push_back(AuditEvent{
        now_ms_,
        kind,
        mode_,
        recorded_actor,
        std::string(detail),
        command_value,
        effective_value(),
    });
}

Status Controller::set_mode(Mode mode, std::string_view actor) {
    switch (mode) {
    case Mode::AUTO:
    case Mode::ASSIST:
    case Mode::MANUAL:
    case Mode::LOCKED:
        break;
    default:
        return Status::failure(ErrorCode::INVALID_MODE_TRANSITION);
    }

    if (mode == mode_) {
        return Status::success();
    }
    if (mode == Mode::MANUAL) {
        return Status::failure(ErrorCode::INVALID_MODE_TRANSITION,
                                "Use grab() to enter MANUAL mode");
    }
    if (mode_ == Mode::MANUAL && mode != Mode::LOCKED) {
        return Status::failure(ErrorCode::INVALID_MODE_TRANSITION,
                                "Use release() to leave MANUAL mode");
    }

    const Mode previous_mode = mode_;
    ramping_ = false;
    if (mode == Mode::LOCKED) {
        locked_value_ = effective_value();
    }
    mode_ = mode;

    const std::string detail =
        std::string(to_string(previous_mode)) + " -> " +
        std::string(to_string(mode));
    record(AuditKind::MODE_CHANGED, actor, std::nullopt, detail);
    return Status::success();
}

Status Controller::update_automation(
    double value,
    double confidence,
    std::string_view actor) {
    if (!valid_unit_value(value)) {
        return Status::failure(ErrorCode::INVALID_VALUE);
    }
    if (!std::isfinite(confidence) ||
        confidence < 0.0 || confidence > 1.0) {
        return Status::failure(ErrorCode::INVALID_CONFIDENCE);
    }

    const double current_value = unconstrained_value();
    const double old_target = target_for(mode_);
    automation_value_ = value;
    confidence_ = confidence;
    confidence_known_ = true;
    const double new_target = target_for(mode_);
    if (ramping_ && old_target != new_target) {
        retarget_ramp(current_value, new_target);
    }

    record(AuditKind::AUTOMATION_UPDATED, actor, value, {});
    return Status::success();
}

Status Controller::set_assist_target(
    double value,
    std::string_view actor) {
    if (!valid_unit_value(value)) {
        return Status::failure(ErrorCode::INVALID_VALUE);
    }
    if (mode_ != Mode::ASSIST) {
        return Status::failure(ErrorCode::NOT_ASSIST);
    }

    const double current_value = unconstrained_value();
    assist_value_ = value;
    if (ramping_) {
        retarget_ramp(current_value, value);
    }
    record(AuditKind::ASSIST_TARGET_UPDATED, actor, value, {});
    return Status::success();
}

Status Controller::grab(double value, std::string_view actor) {
    if (!valid_unit_value(value)) {
        return Status::failure(ErrorCode::INVALID_VALUE);
    }
    if (blackout_latched_) {
        return Status::failure(ErrorCode::BLACKOUT_LATCHED);
    }
    if (mode_ == Mode::LOCKED) {
        return Status::failure(ErrorCode::LOCKED);
    }

    const bool was_manual = mode_ == Mode::MANUAL;
    const bool preempted_ramp = ramping_;
    if (!was_manual) {
        return_mode_ = mode_;
    }

    mode_ = Mode::MANUAL;
    ramping_ = false;
    manual_value_ = value;

    std::string detail;
    if (preempted_ramp) {
        detail = "Preempted release ramp";
    } else if (was_manual) {
        detail = "Manual control reaffirmed";
    } else {
        detail = "Automation preempted";
    }
    record(AuditKind::GRAB, actor, value, detail);
    return Status::success();
}

Status Controller::grab(std::string_view actor) {
    return grab(unconstrained_value(), actor);
}

Status Controller::set_manual_value(
    double value,
    std::string_view actor) {
    if (!valid_unit_value(value)) {
        return Status::failure(ErrorCode::INVALID_VALUE);
    }
    if (mode_ != Mode::MANUAL) {
        return Status::failure(ErrorCode::NOT_MANUAL);
    }
    if (blackout_latched_) {
        return Status::failure(ErrorCode::BLACKOUT_LATCHED);
    }

    manual_value_ = value;
    record(AuditKind::MANUAL_UPDATED, actor, value, {});
    return Status::success();
}

Status Controller::release(
    Milliseconds ramp_duration_ms,
    std::string_view actor) {
    if (ramp_duration_ms < 0) {
        return Status::failure(ErrorCode::INVALID_DURATION);
    }
    if (mode_ != Mode::MANUAL) {
        return Status::failure(ErrorCode::NO_ACTIVE_OVERRIDE);
    }
    if (ramp_duration_ms > 0 &&
        now_ms_ > std::numeric_limits<Milliseconds>::max() -
                      ramp_duration_ms) {
        return Status::failure(ErrorCode::INVALID_DURATION);
    }

    const double from = unconstrained_value();
    const Mode destination = return_mode_;
    mode_ = destination;

    if (ramp_duration_ms == 0) {
        ramping_ = false;
        record(AuditKind::RELEASE, actor, from, "Immediate return");
        return Status::success();
    }

    ramping_ = true;
    ramp_start_ms_ = now_ms_;
    ramp_end_ms_ = now_ms_ + ramp_duration_ms;
    ramp_from_ = from;
    ramp_to_ = target_for(destination);
    record(AuditKind::RELEASE, actor, from, "Ramped return");
    return Status::success();
}

Status Controller::advance_to(Milliseconds now_ms) {
    if (now_ms < now_ms_) {
        return Status::failure(ErrorCode::CLOCK_REGRESSION);
    }
    if (now_ms == now_ms_) {
        return Status::success();
    }

    now_ms_ = now_ms;
    if (ramping_ && now_ms_ >= ramp_end_ms_) {
        ramping_ = false;
        record(AuditKind::RAMP_COMPLETED, "clock", ramp_to_, {});
    }
    return Status::success();
}

Status Controller::latch_blackout(std::string_view actor) {
    if (blackout_latched_) {
        return Status::success();
    }
    blackout_latched_ = true;
    record(AuditKind::BLACKOUT_LATCHED, actor, 0.0, {});
    return Status::success();
}

Status Controller::clear_blackout(std::string_view actor) {
    if (!blackout_latched_) {
        return Status::success();
    }
    blackout_latched_ = false;
    record(AuditKind::BLACKOUT_CLEARED, actor, std::nullopt, {});
    return Status::success();
}

Snapshot Controller::snapshot() const noexcept {
    Milliseconds ramp_remaining = 0;
    if (ramping_ && now_ms_ < ramp_end_ms_) {
        ramp_remaining = ramp_end_ms_ - now_ms_;
    }

    return Snapshot{
        now_ms_,
        mode_,
        effective_value(),
        automation_value_,
        assist_value_,
        manual_value_,
        confidence_,
        confidence_known_ ? confidence_band_for(confidence_)
                         : ConfidenceBand::UNKNOWN,
        confidence_known_,
        ramping_,
        ramp_remaining,
        blackout_latched_,
    };
}

const std::vector<AuditEvent>& Controller::audit_log() const noexcept {
    return audit_;
}

} // namespace lumen::override

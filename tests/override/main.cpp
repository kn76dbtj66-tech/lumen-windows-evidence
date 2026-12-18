#include "lumen/override/override.hpp"

#include <cmath>
#include <iostream>

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            ++failures;                                                       \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n";   \
        }                                                                     \
    } while (false)

bool near(double left, double right) {
    return std::abs(left - right) < 1e-9;
}

bool has_audit_kind(
    const lumen::override::Controller& controller,
    lumen::override::AuditKind kind) {
    for (const auto& event : controller.audit_log()) {
        if (event.kind == kind) {
            return true;
        }
    }
    return false;
}

} // namespace

int main() {
    using lumen::override::AuditKind;
    using lumen::override::ConfidenceBand;
    using lumen::override::Controller;
    using lumen::override::ErrorCode;
    using lumen::override::Mode;

    Controller controller;
    auto state = controller.snapshot();
    CHECK(state.mode == Mode::AUTO);
    CHECK(near(state.effective_value, 0.0));
    CHECK(state.confidence_band == ConfidenceBand::UNKNOWN);

    CHECK(controller.update_automation(0.8, 0.8).ok());
    state = controller.snapshot();
    CHECK(near(state.effective_value, 0.8));
    CHECK(state.confidence_band == ConfidenceBand::HIGH);
    CHECK(controller.set_mode(Mode::ASSIST).ok());
    CHECK(controller.set_assist_target(0.4).ok());
    CHECK(near(controller.snapshot().effective_value, 0.4));

    CHECK(controller.grab(0.6).ok());
    CHECK(controller.snapshot().mode == Mode::MANUAL);
    CHECK(controller.update_automation(0.9, 0.6).ok());
    CHECK(near(controller.snapshot().effective_value, 0.6));
    CHECK(controller.set_manual_value(0.7).ok());
    CHECK(near(controller.snapshot().effective_value, 0.7));

    CHECK(controller.release(100).ok());
    state = controller.snapshot();
    CHECK(state.ramping);
    CHECK(state.mode == Mode::ASSIST);
    CHECK(near(state.effective_value, 0.7));
    CHECK(controller.advance_to(50).ok());
    CHECK(near(controller.snapshot().effective_value, 0.55));
    CHECK(controller.advance_to(100).ok());
    CHECK(!controller.snapshot().ramping);
    CHECK(near(controller.snapshot().effective_value, 0.4));

    CHECK(controller.grab(0.2).ok());
    CHECK(controller.release(100).ok());
    CHECK(controller.advance_to(150).ok());
    CHECK(near(controller.snapshot().effective_value, 0.3));
    CHECK(controller.grab(0.75).ok());
    state = controller.snapshot();
    CHECK(state.mode == Mode::MANUAL);
    CHECK(!state.ramping);
    CHECK(near(state.effective_value, 0.75));

    CHECK(controller.release(50).ok());
    CHECK(controller.advance_to(175).ok());
    CHECK(controller.set_mode(Mode::LOCKED).ok());
    const double locked_value = controller.snapshot().effective_value;
    CHECK(controller.update_automation(0.9, 0.9).ok());
    CHECK(near(controller.snapshot().effective_value, locked_value));
    CHECK(controller.set_mode(Mode::AUTO).ok());
    CHECK(near(controller.snapshot().effective_value, 0.9));

    CHECK(controller.latch_blackout().ok());
    CHECK(controller.snapshot().blackout_latched);
    CHECK(near(controller.snapshot().effective_value, 0.0));
    auto blocked_grab = controller.grab(0.5);
    CHECK(!blocked_grab.ok());
    CHECK(blocked_grab.error().code == ErrorCode::BLACKOUT_LATCHED);
    CHECK(controller.update_automation(0.2, 0.3).ok());
    CHECK(controller.clear_blackout().ok());
    CHECK(near(controller.snapshot().effective_value, 0.2));

    auto invalid_value = controller.update_automation(1.1, 0.5);
    CHECK(!invalid_value.ok());
    CHECK(invalid_value.error().code == ErrorCode::INVALID_VALUE);
    auto invalid_confidence = controller.update_automation(0.5, -0.1);
    CHECK(!invalid_confidence.ok());
    CHECK(invalid_confidence.error().code == ErrorCode::INVALID_CONFIDENCE);
    auto invalid_duration = controller.release(-1);
    CHECK(!invalid_duration.ok());
    CHECK(invalid_duration.error().code == ErrorCode::INVALID_DURATION);
    auto clock_regression = controller.advance_to(174);
    CHECK(!clock_regression.ok());
    CHECK(clock_regression.error().code == ErrorCode::CLOCK_REGRESSION);

    CHECK(controller.set_mode(Mode::MANUAL).error().code ==
          ErrorCode::INVALID_MODE_TRANSITION);
    CHECK(controller.set_manual_value(0.3).error().code == ErrorCode::NOT_MANUAL);
    CHECK(controller.release(10).error().code ==
          ErrorCode::NO_ACTIVE_OVERRIDE);
    CHECK(controller.set_assist_target(0.5).error().code == ErrorCode::NOT_ASSIST);

    CHECK(lumen::override::confidence_band_for(0.2) == ConfidenceBand::LOW);
    CHECK(lumen::override::confidence_band_for(0.4) == ConfidenceBand::MEDIUM);
    CHECK(lumen::override::confidence_band_for(0.75) == ConfidenceBand::HIGH);
    CHECK(lumen::override::confidence_band_for(1.1) == ConfidenceBand::UNKNOWN);

    CHECK(has_audit_kind(controller, AuditKind::GRAB));
    CHECK(has_audit_kind(controller, AuditKind::RELEASE));
    CHECK(has_audit_kind(controller, AuditKind::RAMP_COMPLETED));
    CHECK(has_audit_kind(controller, AuditKind::BLACKOUT_LATCHED));
    CHECK(has_audit_kind(controller, AuditKind::BLACKOUT_CLEARED));

    std::cout << (failures == 0 ? "CHECK PASS " : "CHECK FAIL ")
              << checks - failures << "/" << checks << '\n';
    return failures == 0 ? 0 : 1;
}

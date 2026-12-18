#include "lumen/camprivacy/camprivacy.hpp"

#include <cstdint>
#include <iostream>
#include <limits>
#include <string>

using lumen::camprivacy::ConsentState;
using lumen::camprivacy::ConsentTransitionResult;
using lumen::camprivacy::LiveIndicatorPolicy;
using lumen::camprivacy::LiveStartResult;
using lumen::camprivacy::PrivacyModel;
using lumen::camprivacy::RetentionDecision;
using lumen::camprivacy::RetentionPolicy;
using lumen::camprivacy::assess_retention;
using lumen::camprivacy::decode_consent_record;
using lumen::camprivacy::encode_consent_record;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(condition)                                      \
    do {                                                      \
        ++checks;                                             \
        if (!(condition)) {                                   \
            ++failures;                                       \
            std::cerr << "CHECK FAILED: " << #condition       \
                      << '\n';                                \
        }                                                     \
    } while (false)

}  // namespace

int main() {
    PrivacyModel model;
    CHECK(model.consent_state() == ConsentState::Unknown);
    CHECK(model.local_only_guaranteed());
    CHECK(!model.recording_enabled());
    CHECK(!model.live_active());
    CHECK(!model.should_show_live_indicator());
    CHECK(!model.set_recording_enabled(true));
    CHECK(model.start_live(true) == LiveStartResult::ConsentRequired);
    CHECK(model.transition_consent(ConsentState::Revoked) ==
          ConsentTransitionResult::Rejected);

    CHECK(model.transition_consent(ConsentState::Granted) ==
          ConsentTransitionResult::Applied);
    CHECK(model.transition_consent(ConsentState::Granted) ==
          ConsentTransitionResult::Unchanged);
    CHECK(model.start_live(false) == LiveStartResult::IndicatorUnavailable);
    CHECK(!model.live_active());
    CHECK(model.start_live(true) == LiveStartResult::Started);
    CHECK(model.should_show_live_indicator());
    CHECK(model.set_recording_enabled(true));
    CHECK(model.recording_enabled());
    CHECK(model.start_live(true) == LiveStartResult::AlreadyActive);

    CHECK(model.transition_consent(ConsentState::Revoked) ==
          ConsentTransitionResult::Applied);
    CHECK(!model.live_active());
    CHECK(!model.recording_enabled());
    CHECK(!model.should_show_live_indicator());
    CHECK(model.transition_consent(ConsentState::Denied) ==
          ConsentTransitionResult::Applied);
    CHECK(model.transition_consent(ConsentState::Revoked) ==
          ConsentTransitionResult::Rejected);
    CHECK(model.transition_consent(ConsentState::Granted) ==
          ConsentTransitionResult::Applied);

    const RetentionPolicy disabled{};
    CHECK(assess_retention(disabled, 10, 10, 0) ==
          RetentionDecision::Disabled);

    const RetentionPolicy malformed{true, 0, 2};
    CHECK(assess_retention(malformed, 10, 11, 0) ==
          RetentionDecision::InvalidPolicy);

    const RetentionPolicy retention{true, 60, 3};
    CHECK(assess_retention(retention, 100, 159, 2) ==
          RetentionDecision::Retain);
    CHECK(assess_retention(retention, 100, 160, 0) ==
          RetentionDecision::Expired);
    CHECK(assess_retention(retention, 100, 99, 0) ==
          RetentionDecision::InvalidTime);
    CHECK(assess_retention(retention, 100, 101, 3) ==
          RetentionDecision::CapacityReached);

    PrivacyModel source;
    CHECK(source.transition_consent(ConsentState::Granted) ==
          ConsentTransitionResult::Applied);
    CHECK(source.set_indicator_policy(
        LiveIndicatorPolicy::RequiredAlways));
    CHECK(source.set_retention_policy(retention));
    CHECK(source.start_live(true) == LiveStartResult::Started);
    CHECK(source.set_recording_enabled(true));

    const auto encoded = encode_consent_record(source.consent_record());
    CHECK(encoded.has_value());

    const auto decoded = decode_consent_record(*encoded);
    CHECK(decoded.has_value());
    CHECK(decoded->state == ConsentState::Granted);
    CHECK(decoded->local_only);
    CHECK(decoded->indicator_policy ==
          LiveIndicatorPolicy::RequiredAlways);
    CHECK(decoded->retention.enabled);
    CHECK(decoded->retention.max_age_seconds == 60);
    CHECK(decoded->retention.max_items == 3);
    CHECK(decoded->revision == source.consent_record().revision);

    PrivacyModel restored;
    CHECK(restored.restore_consent_record(*decoded));
    CHECK(restored.consent_state() == ConsentState::Granted);
    CHECK(!restored.live_active());
    CHECK(!restored.recording_enabled());
    CHECK(restored.should_show_live_indicator());

    auto forged_record = source.consent_record();
    forged_record.local_only = false;
    CHECK(!encode_consent_record(forged_record));
    CHECK(!restored.restore_consent_record(forged_record));

    std::string altered = *encoded;
    const auto local_only_position = altered.find("local_only=1");
    CHECK(local_only_position != std::string::npos);
    if (local_only_position != std::string::npos) {
        altered.replace(local_only_position, 11, "local_only=0");
    }
    CHECK(!decode_consent_record(altered));
    CHECK(!decode_consent_record(*encoded + "unexpected\n"));

    auto max_revision_record = source.consent_record();
    max_revision_record.revision =
        std::numeric_limits<std::uint64_t>::max();
    PrivacyModel exhausted;
    CHECK(exhausted.restore_consent_record(max_revision_record));
    CHECK(exhausted.transition_consent(ConsentState::Revoked) ==
          ConsentTransitionResult::Rejected);

    std::cout << (failures == 0 ? "CHECK PASS " : "CHECK FAIL ")
              << (checks - failures) << '/' << checks << '\n';
    return failures == 0 ? 0 : 1;
}

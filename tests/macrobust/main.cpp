#include "lumen/macrobust/macrobust.hpp"

#include <iostream>
#include <string>
#include <string_view>

using namespace lumen::macrobust;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                   \
    do {                                                                    \
        ++checks;                                                           \
        if (!(expression)) {                                                \
            ++failures;                                                     \
            std::cerr << "CHECK failed at line " << __LINE__ << ": "        \
                      << #expression << '\n';                               \
        }                                                                   \
    } while (false)

bool has_code(const std::vector<Issue>& issues, ErrorCode code) {
    for (const auto& value : issues) {
        if (value.code == code) {
            return true;
        }
    }
    return false;
}

Profile sample_profile() {
    Profile profile;
    profile.macros.push_back(
        {"macro1", "Scene | café\n", true, {"cue|1", "fade"}});
    profile.triggers.push_back(
        {"trigger1", "macro1", TriggerKind::event, "go|now", 0, true});
    profile.schedules.push_back(
        {"schedule1", "trigger1", 1, 60, 120, true});
    return profile;
}

} // namespace

int main() {
    const auto source = sample_profile();
    const auto encoded = encode(source);
    CHECK(encoded.ok);
    CHECK(encoded.issues.empty());

    const auto decoded = decode(encoded.text);
    CHECK(decoded.ok);
    CHECK(decoded.profile.macros.size() == 1);
    CHECK(decoded.profile.triggers.size() == 1);
    CHECK(decoded.profile.schedules.size() == 1);
    CHECK(decoded.profile.macros[0].name == source.macros[0].name);
    CHECK(decoded.profile.macros[0].steps == source.macros[0].steps);
    CHECK(decoded.profile.triggers[0].event == source.triggers[0].event);
    CHECK(decoded.profile.schedules[0].end_minute == 120);

    const auto encoded_again = encode(decoded.profile);
    CHECK(encoded_again.ok);
    CHECK(encoded_again.text == encoded.text);

    const auto empty_input = decode("");
    CHECK(!empty_input.ok);
    CHECK(has_code(empty_input.issues, ErrorCode::truncated_input));

    const auto unknown_version = decode("LUMEN-MACRO-PROFILE|9\n");
    CHECK(!unknown_version.ok);
    CHECK(has_code(unknown_version.issues, ErrorCode::unsupported_version));
    CHECK(recovery_policy(ErrorCode::unsupported_version) ==
          RecoveryAction::reject_profile);

    const auto corrupt =
        decode("LUMEN-MACRO-PROFILE|1\nM|macro1|bad%QZ|1|1|step\n");
    CHECK(!corrupt.ok);
    CHECK(has_code(corrupt.issues, ErrorCode::invalid_escape));
    CHECK(recovery_policy(ErrorCode::invalid_escape) ==
          RecoveryAction::skip_record);

    Profile invalid;
    invalid.macros.push_back({"macro1", "Empty", true, {}});
    invalid.triggers.push_back(
        {"trigger1", "missing", TriggerKind::manual, "", 0, true});
    invalid.schedules.push_back(
        {"schedule1", "missing", 0, 30, 30, true});
    const auto invalid_issues = validate(invalid);
    CHECK(has_code(invalid_issues, ErrorCode::invalid_macro));
    CHECK(has_code(invalid_issues, ErrorCode::missing_reference));
    CHECK(has_code(invalid_issues, ErrorCode::invalid_schedule));
    CHECK(recovery_policy(ErrorCode::missing_reference) ==
          RecoveryAction::disable_record);
    CHECK(!encode(invalid).ok);

    Profile overlap = sample_profile();
    overlap.schedules.push_back(
        {"schedule2", "trigger1", 1, 90, 150, true});
    CHECK(has_code(validate(overlap), ErrorCode::schedule_overlap));

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks
              << '\n';
    return 1;
}

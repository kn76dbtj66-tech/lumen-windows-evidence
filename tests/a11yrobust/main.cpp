#include "lumen/a11yrobust/a11yrobust.hpp"

#include <array>
#include <cstddef>
#include <iostream>
#include <string>
#include <string_view>

namespace {

using lumen::a11yrobust::AppState;
using lumen::a11yrobust::Error;
using lumen::a11yrobust::HelpCatalog;
using lumen::a11yrobust::HelpEntry;
using lumen::a11yrobust::OnboardingState;
using lumen::a11yrobust::Profile;

std::size_t check_count = 0;
std::size_t pass_count = 0;

void check(bool condition) {
    ++check_count;
    if (condition) {
        ++pass_count;
    }
}

} // namespace

int main() {
    using namespace lumen::a11yrobust;

    check(is_valid_locale("en"));
    check(is_valid_locale("it-IT"));
    check(is_valid_locale("zh-Hans-CN"));
    check(is_valid_locale("es-419"));

    constexpr std::array<std::string_view, 6> invalid_locales{
        "", "e", "EN-us", "en_US", "en-US-extra", "en--US"};
    bool invalid_locales_rejected = true;
    for (const auto locale : invalid_locales) {
        invalid_locales_rejected =
            invalid_locales_rejected && !is_valid_locale(locale);
    }
    check(invalid_locales_rejected);

    Profile profile;
    check(validate_profile(profile) == Error::None);
    profile.text_scale_percent = 110;
    check(validate_profile(profile) == Error::InvalidTextScale);
    profile.text_scale_percent = 150;
    profile.locale = "EN-us";
    check(validate_profile(profile) == Error::InvalidLocale);

    HelpCatalog catalog;
    catalog.entries.push_back(
        HelpEntry{"keyboard.shortcuts", "Keyboard shortcuts",
                  "Use Tab to move through controls.\nPress Enter to activate."});
    catalog.entries.push_back(
        HelpEntry{"display.contrast", "Display contrast",
                  "Choose a contrast setting that is comfortable to read."});
    check(validate_catalog(catalog) == Error::None);

    catalog.entries[1].id = catalog.entries[0].id;
    check(validate_catalog(catalog) == Error::DuplicateHelpId);
    catalog.entries[1].id = "display.contrast";
    catalog.entries[1].body = std::string("\xC0\xAF", 2);
    check(validate_catalog(catalog) == Error::InvalidHelpText);

    OnboardingState onboarding;
    onboarding.completed_steps = 0x05U;
    onboarding.dismissed_tips = 0x1001U;
    check(validate_onboarding(onboarding) == Error::None);
    onboarding.completed_steps = 1U << 8U;
    check(validate_onboarding(onboarding) == Error::OnboardingMaskOutOfRange);
    onboarding.completed_steps = 0;
    onboarding.step_count = 0;
    check(validate_onboarding(onboarding) == Error::InvalidOnboardingCount);

    AppState state;
    check(validate_state(state) == Error::None);
    state.profile.text_scale_percent = 101;
    check(validate_state(state) == Error::InvalidTextScale);

    Profile encoded_profile;
    encoded_profile.locale = "pt-BR";
    encoded_profile.screen_reader = true;
    encoded_profile.high_contrast = true;
    encoded_profile.reduce_motion = true;
    encoded_profile.captions = true;
    encoded_profile.text_scale_percent = 175;

    const auto encoded = encode_profile(encoded_profile);
    const auto decoded = decode_profile(encoded);
    check(!encoded.empty());
    check(decoded.ok);
    check(decoded.profile == encoded_profile);
    check(decode_profile(encode_profile(default_profile())).profile ==
          default_profile());

    Profile fallback;
    fallback.locale = "it-IT";
    fallback.screen_reader = true;
    const auto recovered = recover_profile("corrupt", fallback);
    check(!recovered.decoded);
    check(recovered.used_fallback);
    check(recovered.profile == fallback);
    check(recovered.storage_error != Error::None);

    Profile invalid_fallback;
    invalid_fallback.locale = "bad_locale";
    const auto safe_recovery = recover_profile("corrupt", invalid_fallback);
    check(safe_recovery.used_safe_default);
    check(safe_recovery.profile == default_profile());
    check(safe_recovery.fallback_error == Error::InvalidLocale);

    bool mutations_rejected = true;
    std::size_t mutation_count = 0;
    for (std::size_t index = 0; index < encoded.size(); ++index) {
        auto mutated = encoded;
        mutated[index] = '#';
        const auto mutation_result = decode_profile(mutated);
        const auto mutation_recovery = recover_profile(mutated, fallback);
        mutations_rejected =
            mutations_rejected && !mutation_result.ok &&
            !mutation_recovery.decoded && mutation_recovery.used_fallback &&
            mutation_recovery.profile == fallback;
        ++mutation_count;
    }

    for (std::size_t length = 0; length < encoded.size(); ++length) {
        const std::string_view truncated(encoded.data(), length);
        mutations_rejected =
            mutations_rejected && !decode_profile(truncated).ok;
    }
    auto extended = encoded;
    extended.push_back('x');
    mutations_rejected =
        mutations_rejected && !decode_profile(extended).ok;
    check(mutation_count == encoded.size() && mutations_rejected);

    bool valid_profile_matrix = true;
    constexpr std::array<std::string_view, 4> locales{
        "en-US", "it-IT", "zh-Hans-CN", "es-419"};
    constexpr std::array<std::uint8_t, 5> scales{
        100, 125, 150, 175, 200};
    for (const auto locale : locales) {
        for (const auto scale : scales) {
            Profile sample;
            sample.locale = std::string(locale);
            sample.text_scale_percent = scale;
            const auto sample_encoded = encode_profile(sample);
            const auto sample_decoded = decode_profile(sample_encoded);
            valid_profile_matrix =
                valid_profile_matrix && sample_decoded.ok &&
                sample_decoded.profile == sample &&
                validate_profile(sample_decoded.profile) == Error::None;
        }
    }
    check(valid_profile_matrix);

    if (pass_count == check_count) {
        std::cout << "CHECK PASS " << pass_count << '/' << check_count << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << pass_count << '/' << check_count << '\n';
    return 1;
}

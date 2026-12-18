#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::a11yrobust {

inline constexpr std::uint8_t kMaxOnboardingItems = 16;

struct Profile final {
    std::string locale{"en-US"};
    bool screen_reader{false};
    bool high_contrast{false};
    bool reduce_motion{false};
    bool captions{false};
    std::uint8_t text_scale_percent{100};

    bool operator==(const Profile&) const = default;
};

struct OnboardingState final {
    std::uint8_t step_count{8};
    std::uint8_t tip_count{16};
    std::uint32_t completed_steps{0};
    std::uint32_t dismissed_tips{0};

    bool operator==(const OnboardingState&) const = default;
};

struct AppState final {
    Profile profile{};
    OnboardingState onboarding{};

    bool operator==(const AppState&) const = default;
};

struct HelpEntry final {
    std::string id;
    std::string title;
    std::string body;
};

struct HelpCatalog final {
    std::string locale{"en-US"};
    std::vector<HelpEntry> entries;
};

enum class Error {
    None,
    InvalidLocale,
    InvalidTextScale,
    InvalidHelpId,
    DuplicateHelpId,
    InvalidHelpText,
    InvalidCatalogSize,
    InvalidOnboardingCount,
    OnboardingMaskOutOfRange,
    BadMagic,
    BadFieldCount,
    BadFlags,
    BadNumber,
    BadChecksum,
};

struct DecodedProfile final {
    bool ok{false};
    Profile profile{};
    Error error{Error::None};
};

struct RecoveryResult final {
    Profile profile{};
    bool decoded{false};
    bool used_fallback{false};
    bool used_safe_default{false};
    Error storage_error{Error::None};
    Error fallback_error{Error::None};
};

bool is_valid_locale(std::string_view locale) noexcept;
Error validate_profile(const Profile& profile) noexcept;
Error validate_onboarding(const OnboardingState& onboarding) noexcept;
Error validate_state(const AppState& state) noexcept;
Error validate_catalog(const HelpCatalog& catalog) noexcept;

Profile default_profile();
std::string encode_profile(const Profile& profile);
DecodedProfile decode_profile(std::string_view encoded);
RecoveryResult recover_profile(std::string_view encoded,
                               const Profile& fallback);

} // namespace lumen::a11yrobust

#include "lumen/a11yrobust/a11yrobust.hpp"

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <system_error>

namespace lumen::a11yrobust {
namespace {

bool is_lower_alpha(char value) noexcept {
    return value >= 'a' && value <= 'z';
}

bool is_upper_alpha(char value) noexcept {
    return value >= 'A' && value <= 'Z';
}

bool is_digit(char value) noexcept {
    return value >= '0' && value <= '9';
}

bool all_lower_alpha(std::string_view value) noexcept {
    for (const char character : value) {
        if (!is_lower_alpha(character)) {
            return false;
        }
    }
    return !value.empty();
}

bool all_upper_alpha(std::string_view value) noexcept {
    for (const char character : value) {
        if (!is_upper_alpha(character)) {
            return false;
        }
    }
    return !value.empty();
}

bool all_digits(std::string_view value) noexcept {
    for (const char character : value) {
        if (!is_digit(character)) {
            return false;
        }
    }
    return !value.empty();
}

bool is_script(std::string_view value) noexcept {
    if (value.size() != 4 || !is_upper_alpha(value.front())) {
        return false;
    }
    for (std::size_t index = 1; index < value.size(); ++index) {
        if (!is_lower_alpha(value[index])) {
            return false;
        }
    }
    return true;
}

bool is_region(std::string_view value) noexcept {
    return (value.size() == 2 && all_upper_alpha(value)) ||
           (value.size() == 3 && all_digits(value));
}

bool valid_utf8(std::string_view value) noexcept {
    std::size_t index = 0;
    while (index < value.size()) {
        const auto first = static_cast<unsigned char>(value[index]);
        std::uint32_t code_point = 0;
        std::uint32_t minimum = 0;
        std::size_t continuation_count = 0;

        if (first <= 0x7FU) {
            code_point = first;
        } else if (first >= 0xC2U && first <= 0xDFU) {
            code_point = first & 0x1FU;
            minimum = 0x80U;
            continuation_count = 1;
        } else if (first >= 0xE0U && first <= 0xEFU) {
            code_point = first & 0x0FU;
            minimum = 0x800U;
            continuation_count = 2;
        } else if (first >= 0xF0U && first <= 0xF4U) {
            code_point = first & 0x07U;
            minimum = 0x10000U;
            continuation_count = 3;
        } else {
            return false;
        }

        if (continuation_count > value.size() - index - 1) {
            return false;
        }
        for (std::size_t offset = 1; offset <= continuation_count; ++offset) {
            const auto next =
                static_cast<unsigned char>(value[index + offset]);
            if ((next & 0xC0U) != 0x80U) {
                return false;
            }
            code_point = (code_point << 6U) | (next & 0x3FU);
        }

        if (continuation_count != 0 &&
            (code_point < minimum || code_point > 0x10FFFFU ||
             (code_point >= 0xD800U && code_point <= 0xDFFFU))) {
            return false;
        }
        index += continuation_count + 1;
    }
    return true;
}

bool valid_help_id(std::string_view value) noexcept {
    if (value.empty() || value.size() > 64) {
        return false;
    }
    for (const char character : value) {
        const bool alpha =
            (character >= 'a' && character <= 'z') ||
            (character >= 'A' && character <= 'Z');
        if (!alpha && !is_digit(character) && character != '.' &&
            character != '_' && character != '-') {
            return false;
        }
    }
    return true;
}

bool valid_help_text(std::string_view value, std::size_t max_size,
                     bool allow_layout) noexcept {
    if (value.empty() || value.size() > max_size || !valid_utf8(value)) {
        return false;
    }

    bool has_content = false;
    for (const char raw_character : value) {
        const auto character =
            static_cast<unsigned char>(raw_character);
        if (character < 0x20U) {
            const bool allowed_layout =
                allow_layout &&
                (character == static_cast<unsigned char>('\n') ||
                 character == static_cast<unsigned char>('\t'));
            if (!allowed_layout) {
                return false;
            }
        } else if (character == 0x7FU) {
            return false;
        }

        if (character != static_cast<unsigned char>(' ') &&
            character != static_cast<unsigned char>('\n') &&
            character != static_cast<unsigned char>('\t')) {
            has_content = true;
        }
    }
    return has_content;
}

std::uint32_t checksum(std::string_view value) noexcept {
    std::uint32_t hash = 2166136261U;
    for (const char raw_character : value) {
        hash ^= static_cast<unsigned char>(raw_character);
        hash *= 16777619U;
    }
    return hash;
}

void append_checksum(std::string& output, std::uint32_t value) {
    constexpr char digits[] = "0123456789abcdef";
    for (unsigned shift = 28U;; shift -= 4U) {
        const auto index = static_cast<std::size_t>((value >> shift) & 0xFU);
        output.push_back(digits[index]);
        if (shift == 0U) {
            break;
        }
    }
}

bool parse_checksum(std::string_view value,
                    std::uint32_t& result) noexcept {
    if (value.size() != 8) {
        return false;
    }

    result = 0;
    for (const char character : value) {
        std::uint32_t digit = 0;
        if (character >= '0' && character <= '9') {
            digit = static_cast<std::uint32_t>(character - '0');
        } else if (character >= 'a' && character <= 'f') {
            digit = static_cast<std::uint32_t>(character - 'a') + 10U;
        } else {
            return false;
        }
        result = (result << 4U) | digit;
    }
    return true;
}

} // namespace

bool is_valid_locale(std::string_view locale) noexcept {
    if (locale.empty() || locale.size() > 35) {
        return false;
    }

    const auto first_separator = locale.find('-');
    const auto language = locale.substr(
        0, first_separator == std::string_view::npos
               ? locale.size()
               : first_separator);
    if ((language.size() != 2 && language.size() != 3) ||
        !all_lower_alpha(language)) {
        return false;
    }
    if (first_separator == std::string_view::npos) {
        return true;
    }

    bool saw_script = false;
    bool saw_region = false;
    std::size_t start = first_separator + 1;
    while (start < locale.size()) {
        const auto separator = locale.find('-', start);
        const auto segment = locale.substr(
            start, separator == std::string_view::npos
                       ? locale.size() - start
                       : separator - start);

        if (!saw_script && !saw_region && is_script(segment)) {
            saw_script = true;
        } else if (!saw_region && is_region(segment)) {
            saw_region = true;
        } else {
            return false;
        }

        if (separator == std::string_view::npos) {
            return true;
        }
        start = separator + 1;
    }
    return false;
}

Error validate_profile(const Profile& profile) noexcept {
    if (!is_valid_locale(profile.locale)) {
        return Error::InvalidLocale;
    }
    const auto scale = profile.text_scale_percent;
    if (scale != 100 && scale != 125 && scale != 150 &&
        scale != 175 && scale != 200) {
        return Error::InvalidTextScale;
    }
    return Error::None;
}

Error validate_onboarding(const OnboardingState& onboarding) noexcept {
    if (onboarding.step_count == 0 ||
        onboarding.step_count > kMaxOnboardingItems ||
        onboarding.tip_count == 0 ||
        onboarding.tip_count > kMaxOnboardingItems) {
        return Error::InvalidOnboardingCount;
    }

    const auto step_mask =
        (std::uint32_t{1} << onboarding.step_count) - 1U;
    const auto tip_mask =
        (std::uint32_t{1} << onboarding.tip_count) - 1U;
    if ((onboarding.completed_steps & ~step_mask) != 0U ||
        (onboarding.dismissed_tips & ~tip_mask) != 0U) {
        return Error::OnboardingMaskOutOfRange;
    }
    return Error::None;
}

Error validate_state(const AppState& state) noexcept {
    const auto profile_error = validate_profile(state.profile);
    if (profile_error != Error::None) {
        return profile_error;
    }
    return validate_onboarding(state.onboarding);
}

Error validate_catalog(const HelpCatalog& catalog) noexcept {
    if (!is_valid_locale(catalog.locale)) {
        return Error::InvalidLocale;
    }
    if (catalog.entries.size() > 256) {
        return Error::InvalidCatalogSize;
    }

    for (std::size_t index = 0; index < catalog.entries.size(); ++index) {
        const auto& entry = catalog.entries[index];
        if (!valid_help_id(entry.id)) {
            return Error::InvalidHelpId;
        }
        for (std::size_t prior = 0; prior < index; ++prior) {
            if (catalog.entries[prior].id == entry.id) {
                return Error::DuplicateHelpId;
            }
        }
        if (!valid_help_text(entry.title, 160, false) ||
            !valid_help_text(entry.body, 8192, true)) {
            return Error::InvalidHelpText;
        }
    }
    return Error::None;
}

Profile default_profile() {
    return Profile{};
}

std::string encode_profile(const Profile& profile) {
    if (validate_profile(profile) != Error::None) {
        return {};
    }

    std::string payload{"LAR1|"};
    payload += profile.locale;
    payload.push_back('|');
    payload.push_back(profile.screen_reader ? '1' : '0');
    payload.push_back(profile.high_contrast ? '1' : '0');
    payload.push_back(profile.reduce_motion ? '1' : '0');
    payload.push_back(profile.captions ? '1' : '0');
    payload.push_back('|');
    payload += std::to_string(
        static_cast<unsigned int>(profile.text_scale_percent));

    std::string encoded = payload;
    encoded.push_back('|');
    append_checksum(encoded, checksum(payload));
    return encoded;
}

DecodedProfile decode_profile(std::string_view encoded) {
    std::string_view fields[5]{};
    std::size_t field_start = 0;
    for (std::size_t index = 0; index < 5; ++index) {
        const auto separator = encoded.find('|', field_start);
        if (index < 4) {
            if (separator == std::string_view::npos) {
                return {false, {}, Error::BadFieldCount};
            }
            fields[index] =
                encoded.substr(field_start, separator - field_start);
            field_start = separator + 1;
        } else {
            if (separator != std::string_view::npos) {
                return {false, {}, Error::BadFieldCount};
            }
            fields[index] = encoded.substr(field_start);
        }
    }

    if (fields[0] != "LAR1") {
        return {false, {}, Error::BadMagic};
    }

    std::uint32_t stored_checksum = 0;
    if (!parse_checksum(fields[4], stored_checksum)) {
        return {false, {}, Error::BadChecksum};
    }
    const auto checksum_separator = encoded.rfind('|');
    if (checksum_separator == std::string_view::npos ||
        checksum(encoded.substr(0, checksum_separator)) != stored_checksum) {
        return {false, {}, Error::BadChecksum};
    }

    if (fields[2].size() != 4) {
        return {false, {}, Error::BadFlags};
    }
    for (const char flag : fields[2]) {
        if (flag != '0' && flag != '1') {
            return {false, {}, Error::BadFlags};
        }
    }

    unsigned int scale = 0;
    const auto number_result = std::from_chars(
        fields[3].data(), fields[3].data() + fields[3].size(), scale, 10);
    if (number_result.ec != std::errc{} ||
        number_result.ptr != fields[3].data() + fields[3].size() ||
        scale > 255U) {
        return {false, {}, Error::BadNumber};
    }

    Profile profile;
    profile.locale = std::string(fields[1]);
    profile.screen_reader = fields[2][0] == '1';
    profile.high_contrast = fields[2][1] == '1';
    profile.reduce_motion = fields[2][2] == '1';
    profile.captions = fields[2][3] == '1';
    profile.text_scale_percent = static_cast<std::uint8_t>(scale);

    const auto validation_error = validate_profile(profile);
    if (validation_error != Error::None) {
        return {false, {}, validation_error};
    }
    if (encode_profile(profile) != encoded) {
        return {false, {}, Error::BadNumber};
    }
    return {true, std::move(profile), Error::None};
}

RecoveryResult recover_profile(std::string_view encoded,
                               const Profile& fallback) {
    const auto decoded = decode_profile(encoded);
    if (decoded.ok) {
        return {decoded.profile, true, false, false, Error::None, Error::None};
    }

    const auto fallback_error = validate_profile(fallback);
    if (fallback_error == Error::None) {
        return {fallback, false, true, false, decoded.error, Error::None};
    }

    return {default_profile(), false, false, true, decoded.error,
            fallback_error};
}

} // namespace lumen::a11yrobust

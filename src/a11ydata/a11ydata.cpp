#include "lumen/a11ydata/a11ydata.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <string>
#include <string_view>
#include <utility>

namespace lumen::a11ydata {
namespace {

constexpr std::string_view kProfileMagic = "LUMEN-A11Y/1";
constexpr std::string_view kRegistryMagic = "LUMEN-A11Y-REGISTRY/1";

bool is_unreserved(unsigned char value) {
    return (value >= 'A' && value <= 'Z') ||
           (value >= 'a' && value <= 'z') ||
           (value >= '0' && value <= '9') ||
           value == '-' || value == '_' || value == '.' || value == '~';
}

std::string encode_component(std::string_view value) {
    constexpr char digits[] = "0123456789ABCDEF";
    std::string result;
    for (const unsigned char byte : value) {
        if (is_unreserved(byte)) {
            result.push_back(static_cast<char>(byte));
        } else {
            result.push_back('%');
            result.push_back(digits[byte >> 4U]);
            result.push_back(digits[byte & 0x0FU]);
        }
    }
    return result;
}

int hex_value(unsigned char value) {
    if (value >= '0' && value <= '9') {
        return static_cast<int>(value - '0');
    }
    if (value >= 'A' && value <= 'F') {
        return static_cast<int>(value - 'A') + 10;
    }
    if (value >= 'a' && value <= 'f') {
        return static_cast<int>(value - 'a') + 10;
    }
    return -1;
}

Outcome<std::string> decode_component(std::string_view value) {
    std::string result;
    for (std::size_t index = 0; index < value.size(); ++index) {
        const auto byte = static_cast<unsigned char>(value[index]);
        if (byte == '%') {
            if (index + 2 >= value.size()) {
                return Outcome<std::string>::failure("truncated percent escape");
            }
            const int high = hex_value(
                static_cast<unsigned char>(value[index + 1]));
            const int low = hex_value(
                static_cast<unsigned char>(value[index + 2]));
            if (high < 0 || low < 0) {
                return Outcome<std::string>::failure("invalid percent escape");
            }
            result.push_back(static_cast<char>((high << 4) | low));
            index += 2;
        } else if (is_unreserved(byte)) {
            result.push_back(static_cast<char>(byte));
        } else {
            return Outcome<std::string>::failure("unescaped data byte");
        }
    }
    return Outcome<std::string>::success(std::move(result));
}

std::string fold_ascii(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const unsigned char byte : value) {
        if (byte >= 'A' && byte <= 'Z') {
            result.push_back(static_cast<char>(byte - 'A' + 'a'));
        } else {
            result.push_back(static_cast<char>(byte));
        }
    }
    return result;
}

bool contains_ascii_case_insensitive(std::string_view value,
                                     std::string_view query) {
    return fold_ascii(value).find(fold_ascii(query)) != std::string::npos;
}

void add_default_help(Profile& profile) {
    profile.help["keyboard.navigation"]["en"] = {
        "Keyboard navigation",
        "Use Tab to move through controls and Enter to activate a selection."};
    profile.help["keyboard.navigation"]["it"] = {
        "Navigazione da tastiera",
        "Usa Tab per spostarti tra i controlli e Invio per selezionare."};
    profile.help["visual.contrast"]["en"] = {
        "Contrast",
        "High contrast strengthens the separation between interface colors."};
    profile.help["visual.contrast"]["it"] = {
        "Contrasto",
        "Il contrasto elevato distingue meglio i colori dell'interfaccia."};
}

bool parse_boolean(const std::map<std::string, std::string, std::less<>>& fields,
                   std::string_view key, bool& result) {
    const auto found = fields.find(key);
    if (found == fields.end()) {
        return false;
    }
    if (found->second == "0") {
        result = false;
        return true;
    }
    if (found->second == "1") {
        result = true;
        return true;
    }
    return false;
}

} // namespace

Status validate_profile(const Profile& profile) {
    if (profile.id.empty()) {
        return Status::failure("profile id is empty");
    }
    if (profile.name.empty()) {
        return Status::failure("profile name is empty");
    }
    if (profile.locale.empty()) {
        return Status::failure("profile locale is empty");
    }
    if (profile.text_scale < 50 || profile.text_scale > 300) {
        return Status::failure("text scale must be between 50 and 300");
    }
    for (const auto& [key, translations] : profile.help) {
        if (key.empty() || translations.empty()) {
            return Status::failure("help entries need a key and translations");
        }
        for (const auto& [locale, text] : translations) {
            (void)text;
            if (locale.empty()) {
                return Status::failure("help translation locale is empty");
            }
        }
    }
    return {};
}

Outcome<Profile> make_template(std::string id, std::string name,
                               std::string locale) {
    Profile profile;
    profile.id = std::move(id);
    profile.name = std::move(name);
    profile.locale = std::move(locale);
    add_default_help(profile);

    const Status status = validate_profile(profile);
    if (!status) {
        return Outcome<Profile>::failure(status.error);
    }
    return Outcome<Profile>::success(std::move(profile));
}

Outcome<Profile> make_preset(std::string_view preset,
                             std::string profile_id) {
    std::string name;
    if (preset == "standard") {
        name = "Standard";
    } else if (preset == "high-contrast") {
        name = "High Contrast";
    } else if (preset == "reduced-motion") {
        name = "Reduced Motion";
    } else if (preset == "screen-reader") {
        name = "Screen Reader";
    } else {
        return Outcome<Profile>::failure("unknown accessibility preset");
    }

    if (profile_id.empty()) {
        profile_id = std::string(preset);
    }
    auto created = make_template(std::move(profile_id), std::move(name));
    if (!created) {
        return created;
    }

    if (preset == "high-contrast") {
        created.value.high_contrast = true;
        created.value.text_scale = 115;
    } else if (preset == "reduced-motion") {
        created.value.reduced_motion = true;
    } else if (preset == "screen-reader") {
        created.value.screen_reader = true;
        created.value.text_scale = 125;
    }

    return created;
}

const HelpText* resolve_help(const Profile& profile, std::string_view key,
                             std::string_view requested_locale) {
    const auto entry = profile.help.find(key);
    if (entry == profile.help.end()) {
        return nullptr;
    }

    const auto requested = entry->second.find(requested_locale);
    if (requested != entry->second.end()) {
        return &requested->second;
    }
    const auto profile_locale = entry->second.find(profile.locale);
    if (profile_locale != entry->second.end()) {
        return &profile_locale->second;
    }
    const auto english = entry->second.find("en");
    if (english != entry->second.end()) {
        return &english->second;
    }
    return nullptr;
}

Status Registry::add(Profile profile) {
    const Status status = validate_profile(profile);
    if (!status) {
        return status;
    }
    if (profiles_.find(profile.id) != profiles_.end()) {
        return Status::failure("profile id already exists");
    }
    profiles_.emplace(profile.id, std::move(profile));
    return {};
}

Status Registry::upsert(Profile profile) {
    const Status status = validate_profile(profile);
    if (!status) {
        return status;
    }
    std::string key = profile.id;
    profiles_.insert_or_assign(std::move(key), std::move(profile));
    return {};
}

Status Registry::erase(std::string_view id) {
    const auto removed = profiles_.erase(std::string(id));
    if (removed == 0) {
        return Status::failure("profile id does not exist");
    }
    return {};
}

const Profile* Registry::find(std::string_view id) const {
    const auto found = profiles_.find(id);
    return found == profiles_.end() ? nullptr : &found->second;
}

std::vector<Profile> Registry::list() const {
    std::vector<Profile> result;
    result.reserve(profiles_.size());
    for (const auto& [id, profile] : profiles_) {
        (void)id;
        result.push_back(profile);
    }
    return result;
}

std::vector<Profile> Registry::search(const SearchFilter& filter) const {
    std::vector<Profile> result;
    const std::string query = fold_ascii(filter.query);

    for (const auto& [id, profile] : profiles_) {
        (void)id;
        if (filter.locale && profile.locale != *filter.locale) {
            continue;
        }
        if (filter.high_contrast &&
            profile.high_contrast != *filter.high_contrast) {
            continue;
        }

        bool matches = query.empty() ||
                       fold_ascii(profile.id).find(query) != std::string::npos ||
                       fold_ascii(profile.name).find(query) != std::string::npos ||
                       fold_ascii(profile.locale).find(query) !=
                           std::string::npos;
        if (!matches && filter.search_help) {
            for (const auto& [key, translations] : profile.help) {
                if (contains_ascii_case_insensitive(key, query)) {
                    matches = true;
                    break;
                }
                for (const auto& [locale, text] : translations) {
                    (void)locale;
                    if (contains_ascii_case_insensitive(text.title, query) ||
                        contains_ascii_case_insensitive(text.body, query)) {
                        matches = true;
                        break;
                    }
                }
                if (matches) {
                    break;
                }
            }
        }
        if (matches) {
            result.push_back(profile);
        }
    }

    const auto ascending = [&filter](const Profile& left,
                                     const Profile& right) {
        std::string left_key;
        std::string right_key;
        switch (filter.sort_by) {
        case SortKey::id:
            left_key = fold_ascii(left.id);
            right_key = fold_ascii(right.id);
            break;
        case SortKey::name:
            left_key = fold_ascii(left.name);
            right_key = fold_ascii(right.name);
            break;
        case SortKey::locale:
            left_key = fold_ascii(left.locale);
            right_key = fold_ascii(right.locale);
            break;
        }
        if (left_key != right_key) {
            return left_key < right_key;
        }
        return left.id < right.id;
    };

    if (filter.descending) {
        std::sort(result.begin(), result.end(),
                  [&ascending](const Profile& left, const Profile& right) {
                      return ascending(right, left);
                  });
    } else {
        std::sort(result.begin(), result.end(), ascending);
    }
    return result;
}

std::size_t Registry::size() const noexcept {
    return profiles_.size();
}

std::string encode_profile(const Profile& profile) {
    std::string output;
    output += kProfileMagic;
    output += "\nid=" + encode_component(profile.id);
    output += "\nname=" + encode_component(profile.name);
    output += "\nlocale=" + encode_component(profile.locale);
    output += "\ntext_scale=" + std::to_string(profile.text_scale);
    output += "\nhigh_contrast=";
    output += profile.high_contrast ? "1" : "0";
    output += "\nreduced_motion=";
    output += profile.reduced_motion ? "1" : "0";
    output += "\nkeyboard_navigation=";
    output += profile.keyboard_navigation ? "1" : "0";
    output += "\nscreen_reader=";
    output += profile.screen_reader ? "1" : "0";
    output += "\ncaptions=";
    output += profile.captions ? "1" : "0";

    for (const auto& [key, translations] : profile.help) {
        for (const auto& [locale, text] : translations) {
            output += "\nhelp=";
            output += encode_component(key);
            output += '|';
            output += encode_component(locale);
            output += '|';
            output += encode_component(text.title);
            output += '|';
            output += encode_component(text.body);
        }
    }
    output += '\n';
    return output;
}

Outcome<Profile> decode_profile(std::string_view encoded) {
    if (encoded.size() <= kProfileMagic.size() ||
        encoded.substr(0, kProfileMagic.size()) != kProfileMagic ||
        encoded[kProfileMagic.size()] != '\n' || encoded.back() != '\n') {
        return Outcome<Profile>::failure("invalid profile header or terminator");
    }

    std::map<std::string, std::string, std::less<>> fields;
    Profile profile;
    std::size_t position = kProfileMagic.size() + 1;
    while (position < encoded.size()) {
        const auto end = encoded.find('\n', position);
        if (end == std::string_view::npos) {
            return Outcome<Profile>::failure("unterminated profile line");
        }
        const std::string_view line = encoded.substr(position, end - position);
        position = end + 1;
        if (line.empty()) {
            return Outcome<Profile>::failure("empty profile line");
        }

        const auto equals = line.find('=');
        if (equals == std::string_view::npos) {
            return Outcome<Profile>::failure("profile line has no equals sign");
        }
        const std::string_view key = line.substr(0, equals);
        const std::string_view value = line.substr(equals + 1);

        if (key == "help") {
            std::array<std::string_view, 4> parts{};
            std::size_t start = 0;
            bool malformed = false;
            for (std::size_t index = 0; index < 3; ++index) {
                const auto separator = value.find('|', start);
                if (separator == std::string_view::npos) {
                    malformed = true;
                    break;
                }
                parts[index] = value.substr(start, separator - start);
                start = separator + 1;
            }
            if (malformed || value.find('|', start) != std::string_view::npos) {
                return Outcome<Profile>::failure("invalid help translation");
            }
            parts[3] = value.substr(start);

            auto decoded_key = decode_component(parts[0]);
            auto decoded_locale = decode_component(parts[1]);
            auto decoded_title = decode_component(parts[2]);
            auto decoded_body = decode_component(parts[3]);
            if (!decoded_key) {
                return Outcome<Profile>::failure(decoded_key.error);
            }
            if (!decoded_locale) {
                return Outcome<Profile>::failure(decoded_locale.error);
            }
            if (!decoded_title) {
                return Outcome<Profile>::failure(decoded_title.error);
            }
            if (!decoded_body) {
                return Outcome<Profile>::failure(decoded_body.error);
            }

            auto& translations = profile.help[decoded_key.value];
            if (translations.find(decoded_locale.value) != translations.end()) {
                return Outcome<Profile>::failure("duplicate help translation");
            }
            translations.emplace(
                std::move(decoded_locale.value),
                HelpText{std::move(decoded_title.value),
                         std::move(decoded_body.value)});
            continue;
        }

        auto decoded_value = decode_component(value);
        if (!decoded_value) {
            return Outcome<Profile>::failure(decoded_value.error);
        }
        if (fields.find(key) != fields.end()) {
            return Outcome<Profile>::failure("duplicate profile field");
        }
        fields.emplace(std::string(key), std::move(decoded_value.value));
    }

    if (fields.size() != 9) {
        return Outcome<Profile>::failure("profile has missing or unknown fields");
    }

    const auto id = fields.find("id");
    const auto name = fields.find("name");
    const auto locale = fields.find("locale");
    const auto scale = fields.find("text_scale");
    if (id == fields.end() || name == fields.end() ||
        locale == fields.end() || scale == fields.end()) {
        return Outcome<Profile>::failure("profile is missing required fields");
    }

    unsigned parsed_scale = 0;
    const char* scale_begin = scale->second.data();
    const char* scale_end = scale_begin + scale->second.size();
    const auto parsed =
        std::from_chars(scale_begin, scale_end, parsed_scale);
    if (parsed.ec != std::errc{} || parsed.ptr != scale_end) {
        return Outcome<Profile>::failure("invalid text scale");
    }

    profile.id = id->second;
    profile.name = name->second;
    profile.locale = locale->second;
    profile.text_scale = parsed_scale;
    if (!parse_boolean(fields, "high_contrast", profile.high_contrast) ||
        !parse_boolean(fields, "reduced_motion", profile.reduced_motion) ||
        !parse_boolean(fields, "keyboard_navigation",
                       profile.keyboard_navigation) ||
        !parse_boolean(fields, "screen_reader", profile.screen_reader) ||
        !parse_boolean(fields, "captions", profile.captions)) {
        return Outcome<Profile>::failure("invalid accessibility flag");
    }

    const Status status = validate_profile(profile);
    if (!status) {
        return Outcome<Profile>::failure(status.error);
    }
    return Outcome<Profile>::success(std::move(profile));
}

std::string export_profiles(const Registry& registry) {
    std::string output;
    output += kRegistryMagic;
    output += '\n';
    const auto profiles = registry.list();
    for (std::size_t index = 0; index < profiles.size(); ++index) {
        if (index != 0) {
            output += "%%\n";
        }
        output += encode_profile(profiles[index]);
    }
    return output;
}

Outcome<Registry> import_profiles(std::string_view encoded) {
    if (encoded.size() < kRegistryMagic.size() + 1 ||
        encoded.substr(0, kRegistryMagic.size()) != kRegistryMagic ||
        encoded[kRegistryMagic.size()] != '\n') {
        return Outcome<Registry>::failure("invalid registry header");
    }

    Registry registry;
    std::string_view remaining =
        encoded.substr(kRegistryMagic.size() + 1);
    while (!remaining.empty()) {
        const auto separator = remaining.find("\n%%\n");
        std::string_view block = remaining;
        if (separator != std::string_view::npos) {
            block = remaining.substr(0, separator);
        }
        if (block.empty()) {
            return Outcome<Registry>::failure("empty profile in registry");
        }

        std::string terminated(block);
        if (terminated.back() != '\n') {
            terminated.push_back('\n');
        }
        auto profile = decode_profile(terminated);
        if (!profile) {
            return Outcome<Registry>::failure(profile.error);
        }
        const Status added = registry.add(std::move(profile.value));
        if (!added) {
            return Outcome<Registry>::failure(added.error);
        }

        if (separator == std::string_view::npos) {
            break;
        }
        remaining.remove_prefix(separator + 4);
        if (remaining.empty()) {
            return Outcome<Registry>::failure("trailing registry separator");
        }
    }
    return Outcome<Registry>::success(std::move(registry));
}

} // namespace lumen::a11ydata

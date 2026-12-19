#include "lumen/userdata/userdata.hpp"

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::userdata {
namespace {

void set_error(std::string* error, std::string_view message) {
    if (error == nullptr) {
        return;
    }
    if (message.empty()) {
        error->clear();
    } else {
        error->assign(message.data(), message.size());
    }
}

bool sensitive_key(std::string_view key) {
    std::string lowered;
    lowered.reserve(key.size());
    for (const char character : key) {
        lowered.push_back(static_cast<char>(
            std::tolower(static_cast<unsigned char>(character))));
    }

    constexpr std::string_view forbidden[] = {
        "password", "passwd", "pwd", "credential", "secret", "token",
        "api_key", "apikey", "private_key", "access_key", "bearer",
        "cookie", "passphrase", "otp_code", "auth_token"
    };
    for (const auto part : forbidden) {
        if (lowered.find(part) != std::string::npos) {
            return true;
        }
    }
    return false;
}

bool valid_profile(const Profile& profile, std::string* error) {
    if (profile.id.empty() || profile.display_name.empty()) {
        set_error(error, "profile id and display name are required");
        return false;
    }
    if (profile.locale.empty() || profile.theme.empty()) {
        set_error(error, "profile locale and theme are required");
        return false;
    }

    std::vector<std::string> tags = profile.tags;
    if (std::any_of(tags.begin(), tags.end(),
                    [](const std::string& tag) { return tag.empty(); })) {
        set_error(error, "profile tags cannot be empty");
        return false;
    }
    std::sort(tags.begin(), tags.end());
    if (std::adjacent_find(tags.begin(), tags.end()) != tags.end()) {
        set_error(error, "profile tags must be unique");
        return false;
    }

    for (const auto& preference : profile.preferences) {
        if (preference.first.empty() || sensitive_key(preference.first)) {
            set_error(error, "preference key is empty or credential-like");
            return false;
        }
    }
    return true;
}

bool valid_template(const ProfileTemplate& value, std::string* error) {
    const Profile profile{value.id, value.name, value.locale, value.theme,
                          value.tags, value.preferences};
    return valid_profile(profile, error);
}

// Session timestamps are ISO-8601 UTC text
// "YYYY-MM-DDTHH:MM:SS" with an optional trailing 'Z';
// shape and field ranges are core-validated so sessions
// stay sortable/comparable as text.
bool valid_timestamp(std::string_view value) {
    if (value.size() == 20U && value.back() == 'Z') {
        value.remove_suffix(1U);
    }
    if (value.size() != 19U || value[4] != '-' || value[7] != '-' ||
        value[10] != 'T' || value[13] != ':' || value[16] != ':') {
        return false;
    }
    const auto number = [&value](std::size_t at, std::size_t len) {
        int result = 0;
        for (std::size_t i = at; i < at + len; ++i) {
            if (value[i] < '0' || value[i] > '9') return -1;
            result = result * 10 + (value[i] - '0');
        }
        return result;
    };
    const int month = number(5, 2);
    const int day = number(8, 2);
    const int hour = number(11, 2);
    const int minute = number(14, 2);
    const int second = number(17, 2);
    return number(0, 4) >= 0 && month >= 1 && month <= 12 &&
           day >= 1 && day <= 31 && hour >= 0 && hour <= 23 &&
           minute >= 0 && minute <= 59 && second >= 0 && second <= 60;
}

bool valid_session(const Session& session, std::string* error) {
    if (session.id.empty() || session.profile_id.empty() ||
        session.started_at.empty() || session.last_seen_at.empty()) {
        set_error(error, "session id, profile, and timestamps are required");
        return false;
    }
    if (!valid_timestamp(session.started_at) ||
        !valid_timestamp(session.last_seen_at)) {
        set_error(error,
                  "session timestamps must be YYYY-MM-DDTHH:MM:SS[Z]");
        return false;
    }
    const auto bare = [](std::string_view value) {
        if (!value.empty() && value.back() == 'Z') value.remove_suffix(1U);
        return value;
    };
    if (bare(session.last_seen_at) < bare(session.started_at)) {
        set_error(error, "session last_seen_at precedes started_at");
        return false;
    }
    return true;
}

std::string lowercase(std::string_view input) {
    std::string result;
    result.reserve(input.size());
    for (const char character : input) {
        result.push_back(static_cast<char>(
            std::tolower(static_cast<unsigned char>(character))));
    }
    return result;
}

bool contains_folded(std::string_view value, std::string_view needle) {
    return lowercase(value).find(needle) != std::string::npos;
}

void append_hex(std::string& output, std::string_view value) {
    constexpr char digits[] = "0123456789abcdef";
    for (const unsigned char character : value) {
        output.push_back(digits[character >> 4U]);
        output.push_back(digits[character & 0x0fU]);
    }
}

void append_record(std::string& output,
                   std::string_view type,
                   std::initializer_list<std::string_view> fields) {
    output.append(type.data(), type.size());
    for (const auto field : fields) {
        output.push_back('\t');
        append_hex(output, field);
    }
    output.push_back('\n');
}

std::optional<std::string> decode_hex(std::string_view value) {
    if (value.size() % 2U != 0U) {
        return std::nullopt;
    }

    const auto nibble = [](char character) -> int {
        if (character >= '0' && character <= '9') {
            return character - '0';
        }
        if (character >= 'a' && character <= 'f') {
            return character - 'a' + 10;
        }
        if (character >= 'A' && character <= 'F') {
            return character - 'A' + 10;
        }
        return -1;
    };

    std::string result;
    result.reserve(value.size() / 2U);
    for (std::size_t index = 0; index < value.size(); index += 2U) {
        const int high = nibble(value[index]);
        const int low = nibble(value[index + 1U]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        result.push_back(static_cast<char>((high << 4) | low));
    }
    return result;
}

std::vector<std::string_view> split_fields(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (true) {
        const std::size_t tab = line.find('\t', start);
        if (tab == std::string_view::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, tab - start));
        start = tab + 1U;
    }
    return fields;
}

} // namespace

bool Store::put_profile(Profile profile, std::string* error) {
    set_error(error, {});
    if (!valid_profile(profile, error)) {
        return false;
    }
    std::sort(profile.tags.begin(), profile.tags.end());
    const std::string key = profile.id;
    const auto existing = profiles_.find(key);
    if (existing != profiles_.end() && existing->second.locked) {
        Profile probe = profile; probe.locked = true;
        if (!(probe == existing->second)) {
            set_error(error, "profile is locked");
            return false;
        }
    }
    if (existing == profiles_.end()) order_.push_back(key);
    profiles_.insert_or_assign(key, std::move(profile));
    return true;
}

std::optional<Profile> Store::find_profile(std::string_view id) const {
    const auto found = profiles_.find(id);
    if (found == profiles_.end()) {
        return std::nullopt;
    }
    return found->second;
}

bool Store::erase_profile(std::string_view id, std::string* error) {
    set_error(error, {});
    const auto found = profiles_.find(id);
    if (found != profiles_.end() && found->second.locked) {
        set_error(error, "profile is locked");
        return false;
    }
    for (const auto& entry : sessions_) {
        if (entry.second.profile_id == id) {
            set_error(error, "profile is referenced by a session");
            return false;
        }
    }
    const bool erased = profiles_.erase(std::string(id)) != 0U;
    if (erased) order_.erase(std::remove(order_.begin(), order_.end(),
                                         std::string(id)), order_.end());
    return erased;
}

bool Store::put_template(ProfileTemplate value, std::string* error) {
    set_error(error, {});
    if (!valid_template(value, error)) {
        return false;
    }
    std::sort(value.tags.begin(), value.tags.end());
    const std::string key = value.id;
    templates_.insert_or_assign(key, std::move(value));
    return true;
}

std::optional<ProfileTemplate> Store::find_template(std::string_view id) const {
    const auto found = templates_.find(id);
    if (found == templates_.end()) {
        return std::nullopt;
    }
    return found->second;
}

bool Store::erase_template(std::string_view id, std::string* error) {
    set_error(error, {});
    return templates_.erase(std::string(id)) != 0U;
}

bool Store::apply_template(std::string_view profile_id,
                           std::string_view template_id,
                           std::string* error) {
    set_error(error, {});
    const auto profile = profiles_.find(profile_id);
    if (profile == profiles_.end()) {
        set_error(error, "profile not found");
        return false;
    }
    const auto value = templates_.find(template_id);
    if (value == templates_.end()) {
        set_error(error, "template not found");
        return false;
    }

    if (profile->second.locked) {
        set_error(error, "profile is locked");
        return false;
    }
    Profile updated = profile->second;
    updated.locale = value->second.locale;
    updated.theme = value->second.theme;
    updated.tags = value->second.tags;
    updated.preferences = value->second.preferences;
    return put_profile(std::move(updated), error);
}

bool Store::put_session(Session session, std::string* error) {
    set_error(error, {});
    if (!valid_session(session, error)) {
        return false;
    }
    if (profiles_.find(session.profile_id) == profiles_.end()) {
        set_error(error, "session profile does not exist");
        return false;
    }
    const std::string key = session.id;
    sessions_.insert_or_assign(key, std::move(session));
    return true;
}

std::optional<Session> Store::find_session(std::string_view id) const {
    const auto found = sessions_.find(id);
    if (found == sessions_.end()) {
        return std::nullopt;
    }
    return found->second;
}

bool Store::erase_session(std::string_view id) {
    return sessions_.erase(std::string(id)) != 0U;
}

std::vector<Profile> Store::search(const ProfileFilter& filter,
                                   ProfileSort sort,
                                   bool ascending) const {
    const std::string needle = lowercase(filter.text);
    std::unordered_set<std::string> with_sessions;
    if (filter.has_sessions_only)
        for (const auto& entry : sessions_)
            with_sessions.insert(entry.second.profile_id);
    std::vector<Profile> result;

    for (const auto& entry : profiles_) {
        const Profile& profile = entry.second;
        if (!filter.locale.empty() && profile.locale != filter.locale) {
            continue;
        }
        if (filter.favorites_only && !profile.favorite) continue;
        if (filter.locked_only && !profile.locked) continue;
        if (filter.has_sessions_only && !with_sessions.count(profile.id))
            continue;
        if (!filter.tag.empty() &&
            std::find(profile.tags.begin(), profile.tags.end(), filter.tag) ==
                profile.tags.end()) {
            continue;
        }

        bool matches = needle.empty() ||
                       contains_folded(profile.id, needle) ||
                       contains_folded(profile.display_name, needle) ||
                       contains_folded(profile.locale, needle) ||
                       contains_folded(profile.theme, needle);
        for (const auto& tag : profile.tags) {
            matches = matches || contains_folded(tag, needle);
        }
        for (const auto& preference : profile.preferences) {
            matches = matches || contains_folded(preference.first, needle) ||
                      contains_folded(preference.second, needle);
        }
        if (matches) {
            result.push_back(profile);
        }
    }

    std::unordered_map<std::string, std::size_t> ranks;
    if (sort == ProfileSort::registry) {
        ranks.reserve(order_.size());
        for (std::size_t i = 0; i < order_.size(); ++i) ranks[order_[i]] = i;
    }
    const auto rank = [&](const std::string& id) {
        const auto it = ranks.find(id);
        return it == ranks.end() ? order_.size() : it->second;
    };
    const auto less = [&](const Profile& left, const Profile& right) {
        if (sort == ProfileSort::registry)
            return rank(left.id) < rank(right.id);
        if (sort == ProfileSort::favorite && left.favorite != right.favorite)
            return left.favorite > right.favorite;
        if (sort == ProfileSort::display_name &&
            left.display_name != right.display_name)
            return left.display_name < right.display_name;
        if (sort == ProfileSort::locale && left.locale != right.locale)
            return left.locale < right.locale;
        if (sort == ProfileSort::theme && left.theme != right.theme)
            return left.theme < right.theme;
        return left.id < right.id;
    };
    std::stable_sort(result.begin(), result.end(),
                     [&less, ascending](const Profile& left,
                                        const Profile& right) {
                         return ascending ? less(left, right)
                                          : less(right, left);
                     });
    return result;
}

std::size_t Store::profile_count() const noexcept {
    return profiles_.size();
}

std::size_t Store::template_count() const noexcept {
    return templates_.size();
}

std::size_t Store::session_count() const noexcept {
    return sessions_.size();
}

std::vector<ProfileTemplate> Store::templates() const {
    std::vector<ProfileTemplate> result;
    result.reserve(templates_.size());
    for (const auto& entry : templates_) result.push_back(entry.second);
    return result;
}

std::vector<Profile> Store::profiles() const {
    std::vector<Profile> result;
    for (const auto& id : order_) {
        const auto it = profiles_.find(id);
        if (it != profiles_.end()) result.push_back(it->second);
    }
    const std::unordered_set<std::string> ordered(order_.begin(), order_.end());
    for (const auto& entry : profiles_)
        if (!ordered.count(entry.first)) result.push_back(entry.second);
    return result;
}
std::vector<Session> Store::sessions() const {
    std::vector<Session> result;
    result.reserve(sessions_.size());
    for (const auto& entry : sessions_) result.push_back(entry.second);
    return result;
}

std::string Store::encode_profile(const Profile& profile) {
    if (!valid_profile(profile, nullptr)) {
        return {};
    }

    std::string output = "LUMEN-PROFILE-2\n";
    append_record(output, "P",
                  {profile.id, profile.display_name, profile.locale,
                   profile.theme});
    std::vector<std::string> tags = profile.tags;
    std::sort(tags.begin(), tags.end());
    for (const auto& tag : tags) {
        append_record(output, "G", {tag});
    }
    for (const auto& preference : profile.preferences) {
        append_record(output, "V", {preference.first, preference.second});
    }
    append_record(output, "M", {profile.locked ? "1" : "0",
                                profile.favorite ? "1" : "0",
                                profile.note});
    return output;
}

std::optional<Profile> Store::decode_profile(std::string_view encoded,
                                             std::string* error) {
    set_error(error, {});
    const auto fail = [error](std::string_view message)
        -> std::optional<Profile> {
        set_error(error, message);
        return std::nullopt;
    };

    if (encoded.empty() || encoded.back() != '\n') {
        return fail("profile data must end with a newline");
    }
    const std::size_t header_end = encoded.find('\n');
    if (header_end == std::string_view::npos ||
        (encoded.substr(0, header_end) != "LUMEN-PROFILE-1" &&
         encoded.substr(0, header_end) != "LUMEN-PROFILE-2")) {
        return fail("unsupported profile data header");
    }

    Profile profile;
    bool has_profile = false;
    std::size_t position = header_end + 1U;
    while (position < encoded.size()) {
        const std::size_t end = encoded.find('\n', position);
        if (end == std::string_view::npos) {
            return fail("malformed profile record");
        }
        const auto fields = split_fields(encoded.substr(position, end - position));
        position = end + 1U;
        if (fields.empty()) {
            return fail("empty profile record");
        }

        const auto read = [&fields](std::size_t index, std::string& target) {
            if (index >= fields.size()) {
                return false;
            }
            auto decoded = decode_hex(fields[index]);
            if (!decoded) {
                return false;
            }
            target = std::move(*decoded);
            return true;
        };

        if (fields[0] == "P") {
            if (has_profile || fields.size() != 5U ||
                !read(1U, profile.id) ||
                !read(2U, profile.display_name) ||
                !read(3U, profile.locale) ||
                !read(4U, profile.theme)) {
                return fail("invalid profile record");
            }
            has_profile = true;
        } else if (fields[0] == "M") {
            std::string locked, favorite;
            if (!has_profile || fields.size() != 4U ||
                !read(1U, locked) || !read(2U, favorite) ||
                !read(3U, profile.note) ||
                (locked != "0" && locked != "1") ||
                (favorite != "0" && favorite != "1")) {
                return fail("invalid profile meta record");
            }
            profile.locked = locked == "1";
            profile.favorite = favorite == "1";
        } else if (fields[0] == "G") {
            std::string tag;
            if (!has_profile || fields.size() != 2U || !read(1U, tag)) {
                return fail("invalid profile tag record");
            }
            profile.tags.push_back(std::move(tag));
        } else if (fields[0] == "V") {
            std::string key;
            std::string value;
            if (!has_profile || fields.size() != 3U ||
                !read(1U, key) || !read(2U, value) ||
                !profile.preferences.emplace(std::move(key),
                                             std::move(value)).second) {
                return fail("invalid profile preference record");
            }
        } else {
            return fail("unknown profile record");
        }
    }

    if (!has_profile) {
        return fail("profile record is missing");
    }
    std::sort(profile.tags.begin(), profile.tags.end());
    if (!valid_profile(profile, error)) {
        return std::nullopt;
    }
    return profile;
}

std::string Store::export_data() const {
    std::string output = "LUMEN-USERDATA-2\n";

    for (const auto& entry : templates_) {
        const auto& value = entry.second;
        append_record(output, "T",
                      {value.id, value.name, value.locale, value.theme});
        for (const auto& tag : value.tags) {
            append_record(output, "TG", {value.id, tag});
        }
        for (const auto& preference : value.preferences) {
            append_record(output, "TV",
                          {value.id, preference.first, preference.second});
        }
    }

    for (const Profile& profile : profiles()) {
        append_record(output, "P",
                      {profile.id, profile.display_name, profile.locale,
                       profile.theme});
        for (const auto& tag : profile.tags) {
            append_record(output, "G", {profile.id, tag});
        }
        for (const auto& preference : profile.preferences) {
            append_record(output, "V",
                          {profile.id, preference.first, preference.second});
        }
        append_record(output, "M",
                      {profile.id, profile.locked ? "1" : "0",
                       profile.favorite ? "1" : "0", profile.note});
    }

    for (const auto& entry : sessions_) {
        const auto& session = entry.second;
        append_record(output, "S",
                      {session.id, session.profile_id, session.started_at,
                       session.last_seen_at});
    }
    return output;
}

bool Store::import_data(std::string_view encoded, std::string* error) {
    set_error(error, {});
    const auto fail = [error](std::string_view message) {
        set_error(error, message);
        return false;
    };

    if (encoded.empty() || encoded.back() != '\n') {
        return fail("data must end with a newline");
    }
    const std::size_t header_end = encoded.find('\n');
    if (header_end == std::string_view::npos ||
        (encoded.substr(0, header_end) != "LUMEN-USERDATA-1" &&
         encoded.substr(0, header_end) != "LUMEN-USERDATA-2")) {
        return fail("unsupported userdata data header");
    }

    ProfileRegistry profiles;
    TemplateRegistry templates;
    SessionRegistry sessions;
    std::vector<std::string> order;
    std::size_t position = header_end + 1U;

    while (position < encoded.size()) {
        const std::size_t end = encoded.find('\n', position);
        if (end == std::string_view::npos) {
            return fail("malformed data record");
        }
        const auto fields = split_fields(encoded.substr(position, end - position));
        position = end + 1U;
        if (fields.empty()) {
            return fail("empty data record");
        }

        const auto read = [&fields](std::size_t index, std::string& target) {
            if (index >= fields.size()) {
                return false;
            }
            auto decoded = decode_hex(fields[index]);
            if (!decoded) {
                return false;
            }
            target = std::move(*decoded);
            return true;
        };

        if (fields[0] == "P") {
            Profile profile;
            if (fields.size() != 5U || !read(1U, profile.id) ||
                !read(2U, profile.display_name) ||
                !read(3U, profile.locale) ||
                !read(4U, profile.theme)) {
                return fail("invalid profile record");
            }
            const std::string key = profile.id;
            if (!profiles.emplace(key, std::move(profile)).second) {
                return fail("duplicate profile record");
            }
            order.push_back(key);
        } else if (fields[0] == "M") {
            std::string id, locked, favorite, note;
            if (fields.size() != 5U || !read(1U, id) ||
                !read(2U, locked) || !read(3U, favorite) ||
                !read(4U, note) ||
                (locked != "0" && locked != "1") ||
                (favorite != "0" && favorite != "1")) {
                return fail("invalid profile meta record");
            }
            const auto profile = profiles.find(id);
            if (profile == profiles.end()) {
                return fail("profile meta has no profile record");
            }
            profile->second.locked = locked == "1";
            profile->second.favorite = favorite == "1";
            profile->second.note = std::move(note);
        } else if (fields[0] == "G") {
            std::string id;
            std::string tag;
            if (fields.size() != 3U || !read(1U, id) || !read(2U, tag)) {
                return fail("invalid profile tag record");
            }
            const auto profile = profiles.find(id);
            if (profile == profiles.end()) {
                return fail("profile tag has no profile record");
            }
            profile->second.tags.push_back(std::move(tag));
        } else if (fields[0] == "V") {
            std::string id;
            std::string key;
            std::string value;
            if (fields.size() != 4U || !read(1U, id) || !read(2U, key) ||
                !read(3U, value)) {
                return fail("invalid profile preference record");
            }
            const auto profile = profiles.find(id);
            if (profile == profiles.end() ||
                !profile->second.preferences
                     .emplace(std::move(key), std::move(value))
                     .second) {
                return fail("invalid or duplicate profile preference");
            }
        } else if (fields[0] == "T") {
            ProfileTemplate value;
            if (fields.size() != 5U || !read(1U, value.id) ||
                !read(2U, value.name) || !read(3U, value.locale) ||
                !read(4U, value.theme)) {
                return fail("invalid template record");
            }
            const std::string key = value.id;
            if (!templates.emplace(key, std::move(value)).second) {
                return fail("duplicate template record");
            }
        } else if (fields[0] == "TG") {
            std::string id;
            std::string tag;
            if (fields.size() != 3U || !read(1U, id) || !read(2U, tag)) {
                return fail("invalid template tag record");
            }
            const auto value = templates.find(id);
            if (value == templates.end()) {
                return fail("template tag has no template record");
            }
            value->second.tags.push_back(std::move(tag));
        } else if (fields[0] == "TV") {
            std::string id;
            std::string key;
            std::string value;
            if (fields.size() != 4U || !read(1U, id) || !read(2U, key) ||
                !read(3U, value)) {
                return fail("invalid template preference record");
            }
            const auto item = templates.find(id);
            if (item == templates.end() ||
                !item->second.preferences
                     .emplace(std::move(key), std::move(value))
                     .second) {
                return fail("invalid or duplicate template preference");
            }
        } else if (fields[0] == "S") {
            Session session;
            if (fields.size() != 5U || !read(1U, session.id) ||
                !read(2U, session.profile_id) ||
                !read(3U, session.started_at) ||
                !read(4U, session.last_seen_at)) {
                return fail("invalid session record");
            }
            const std::string key = session.id;
            if (!sessions.emplace(key, std::move(session)).second) {
                return fail("duplicate session record");
            }
        } else {
            return fail("unknown userdata record");
        }
    }

    for (auto& entry : profiles) {
        std::sort(entry.second.tags.begin(), entry.second.tags.end());
        if (!valid_profile(entry.second, error)) {
            return false;
        }
    }
    for (auto& entry : templates) {
        std::sort(entry.second.tags.begin(), entry.second.tags.end());
        if (!valid_template(entry.second, error)) {
            return false;
        }
    }
    for (const auto& entry : sessions) {
        if (!valid_session(entry.second, error)) {
            return false;
        }
        if (profiles.find(entry.second.profile_id) == profiles.end()) {
            return fail("session references a missing profile");
        }
    }

    profiles_.swap(profiles);
    templates_.swap(templates);
    sessions_.swap(sessions);
    order_.swap(order);
    return true;
}


// ---- Depth operations ----
bool Store::add_template_from_profile(std::string template_id, std::string name,
                                      std::string_view profile_id,
                                      std::string* error) {
    set_error(error, {});
    const auto profile = profiles_.find(profile_id);
    if (profile == profiles_.end()) { set_error(error, "profile not found"); return false; }
    if (templates_.count(template_id)) { set_error(error, "template already exists"); return false; }
    ProfileTemplate value; value.id = std::move(template_id);
    value.name = std::move(name); value.locale = profile->second.locale;
    value.theme = profile->second.theme; value.tags = profile->second.tags;
    value.preferences = profile->second.preferences;
    return put_template(std::move(value), error);
}
bool Store::rename_template(std::string_view template_id, std::string new_name,
                            std::string* error) {
    set_error(error, {});
    auto it = templates_.find(template_id);
    if (it == templates_.end()) { set_error(error, "template not found"); return false; }
    if (new_name.empty()) { set_error(error, "template name is required"); return false; }
    it->second.name = std::move(new_name); return true;
}
bool Store::instantiate_template(std::string_view template_id,
                                 std::string profile_id,
                                 std::string display_name,
                                 Profile* created, std::string* error) {
    set_error(error, {});
    const auto value = templates_.find(template_id);
    if (value == templates_.end()) { set_error(error, "template not found"); return false; }
    if (profiles_.count(profile_id)) { set_error(error, "profile already exists"); return false; }
    Profile profile; profile.id = std::move(profile_id);
    profile.display_name = std::move(display_name);
    profile.locale = value->second.locale; profile.theme = value->second.theme;
    profile.tags = value->second.tags; profile.preferences = value->second.preferences;
    if (!put_profile(profile, error)) return false;
    if (created) *created = profile;
    return true;
}
bool Store::set_locked(std::string_view id, bool value, std::string* error) {
    set_error(error, {});
    auto it = profiles_.find(id);
    if (it == profiles_.end()) { set_error(error, "profile not found"); return false; }
    it->second.locked = value; return true;
}
bool Store::set_favorite(std::string_view id, bool value, std::string* error) {
    set_error(error, {});
    auto it = profiles_.find(id);
    if (it == profiles_.end()) { set_error(error, "profile not found"); return false; }
    if (it->second.locked) { set_error(error, "profile is locked"); return false; }
    it->second.favorite = value; return true;
}
bool Store::set_note(std::string_view id, std::string note, std::string* error) {
    set_error(error, {});
    auto it = profiles_.find(id);
    if (it == profiles_.end()) { set_error(error, "profile not found"); return false; }
    if (it->second.locked) { set_error(error, "profile is locked"); return false; }
    it->second.note = std::move(note); return true;
}
bool Store::move(std::string_view id, std::size_t new_index, std::string* error) {
    set_error(error, {});
    const auto found = profiles_.find(id);
    if (found == profiles_.end()) { set_error(error, "profile not found"); return false; }
    if (found->second.locked) { set_error(error, "profile is locked"); return false; }
    const auto it = std::find(order_.begin(), order_.end(), std::string(id));
    if (it == order_.end()) { set_error(error, "profile not in registry order"); return false; }
    const std::string key = *it;
    order_.erase(it);
    new_index = std::min(new_index, order_.size());
    order_.insert(order_.begin() + static_cast<std::ptrdiff_t>(new_index), key);
    return true;
}
bool Store::rename_id(std::string_view id, std::string new_id, std::string* error) {
    set_error(error, {});
    auto it = profiles_.find(id);
    if (it == profiles_.end()) { set_error(error, "profile not found"); return false; }
    if (it->second.locked) { set_error(error, "profile is locked"); return false; }
    if (new_id.empty() || profiles_.count(new_id)) {
        set_error(error, "new profile id is empty or already exists"); return false;
    }
    Profile profile = it->second; profile.id = new_id;
    profiles_.erase(it); profiles_.emplace(new_id, profile);
    std::replace(order_.begin(), order_.end(), std::string(id), new_id);
    for (auto& entry : sessions_)
        if (entry.second.profile_id == id) entry.second.profile_id = new_id;
    return true;
}
std::optional<Profile> Store::duplicate(std::string_view id, std::string new_id,
                                        std::string* error) {
    set_error(error, {});
    const auto found = profiles_.find(id);
    if (found == profiles_.end()) { set_error(error, "profile not found"); return std::nullopt; }
    if (new_id.empty() || profiles_.count(new_id)) {
        set_error(error, "new profile id is empty or already exists"); return std::nullopt;
    }
    Profile copy = found->second; copy.id = new_id; copy.locked = false;
    // Sessions are records of the original profile: never copied.
    if (!put_profile(copy, error)) return std::nullopt;
    return copy;
}
BatchResult Store::batch(const std::vector<std::string>& ids, std::string_view op,
                         std::string_view value_text, int value_int,
                         std::string* error) {
    set_error(error, {});
    BatchResult result;
    const bool known = op == "delete" || op == "add-tag" || op == "remove-tag" ||
        op == "prefix-name" || op == "favorite" || op == "lock" ||
        op == "set-locale" || op == "set-theme";
    if (!known) { set_error(error, "unknown batch operation"); return result; }
    if ((op == "add-tag" || op == "remove-tag" || op == "prefix-name" ||
         op == "set-locale" || op == "set-theme") && value_text.empty()) {
        set_error(error, "batch value is required"); return result;
    }
    result.valid = true;
    std::vector<std::string> seen;
    for (const std::string& id : ids) {
        if (std::find(seen.begin(), seen.end(), id) != seen.end()) {
            ++result.skipped; continue;
        }
        seen.push_back(id);
        auto it = profiles_.find(id);
        if (it == profiles_.end()) { ++result.missing; continue; }
        if (op == "lock") {  // explicit lock/unlock reaches locked
            it->second.locked = value_int != 0; ++result.changed; continue;
        }
        if (it->second.locked) { ++result.locked; continue; }
        if (op == "delete") {
            const bool referenced = std::any_of(sessions_.begin(), sessions_.end(),
                [&](const auto& e){ return e.second.profile_id == id; });
            if (referenced) { ++result.skipped; continue; }
            profiles_.erase(it);
            order_.erase(std::remove(order_.begin(), order_.end(), id), order_.end());
        } else if (op == "add-tag") {
            if (std::find(it->second.tags.begin(), it->second.tags.end(),
                          std::string(value_text)) != it->second.tags.end()) {
                ++result.skipped; continue;
            }
            it->second.tags.emplace_back(value_text);
            std::sort(it->second.tags.begin(), it->second.tags.end());
        } else if (op == "remove-tag") {
            auto& tags = it->second.tags;
            const auto tag = std::find(tags.begin(), tags.end(), std::string(value_text));
            if (tag == tags.end()) { ++result.skipped; continue; }
            tags.erase(tag);
        } else if (op == "prefix-name") {
            it->second.display_name = std::string(value_text) + it->second.display_name;
        } else if (op == "favorite") {
            it->second.favorite = value_int != 0;
        } else if (op == "set-locale") {
            it->second.locale = std::string(value_text);
        } else if (op == "set-theme") {
            it->second.theme = std::string(value_text);
        }
        ++result.changed;
    }
    return result;
}
UserStats Store::stats() const {
    UserStats out; out.profiles = profiles_.size();
    out.templates = templates_.size(); out.sessions = sessions_.size();
    std::map<std::string, std::size_t> names;
    std::unordered_set<std::string> with_sessions;
    for (const auto& entry : sessions_)
        with_sessions.insert(entry.second.profile_id);
    for (const auto& entry : profiles_) {
        const Profile& p = entry.second;
        if (p.locked) ++out.locked;
        if (p.favorite) ++out.favorites;
        ++names[p.display_name];
        if (p.tags.empty()) out.diagnostics.push_back("untagged:" + p.id);
        if (p.preferences.empty()) out.diagnostics.push_back("no-preferences:" + p.id);
        if (!with_sessions.count(p.id)) out.diagnostics.push_back("no-sessions:" + p.id);
    }
    for (const auto& entry : names)
        if (entry.second > 1)
            out.diagnostics.push_back("duplicate-name:" + entry.first);
    out.issue_count = out.diagnostics.size();
    return out;
}
std::size_t Store::favorite_tag_hits(const std::vector<std::string>& tags) const {
    std::size_t hits = 0;
    for (const auto& entry : profiles_) {
        if (!entry.second.favorite) continue;
        for (const std::string& tag : tags)
            if (std::find(entry.second.tags.begin(), entry.second.tags.end(), tag)
                != entry.second.tags.end()) ++hits;
    }
    return hits;
}
std::optional<std::string> Store::report(int format, std::string* error) const {
    set_error(error, {});
    if (format < 0 || format > 2) { set_error(error, "report format out of range"); return std::nullopt; }
    const UserStats st = stats();
    std::string out;
    const auto csv = [](std::string value) {
        if (value.find_first_of(",\"\n") == std::string::npos) return value;
        std::string quoted = "\"";
        for (char c : value) { if (c == '"') quoted += "\"\""; else quoted += c; }
        return quoted + "\"";
    };
    if (format == 0) {
        out = "LUMEN userdata report (sessions are records only, "
              "no credentials stored, TX OFF)\n";
        out += "profiles " + std::to_string(st.profiles) + " templates "
             + std::to_string(st.templates) + " sessions "
             + std::to_string(st.sessions) + " locked "
             + std::to_string(st.locked) + " favorites "
             + std::to_string(st.favorites) + "\n";
        for (const Profile& p : profiles())
            out += p.id + " | " + p.display_name + " | " + p.locale + " | "
                 + p.theme + (p.locked ? " | locked" : "")
                 + (p.favorite ? " | favorite" : "") + "\n";
    } else if (format == 1) {
        out = "id,display_name,locale,theme,locked,favorite,tags,sessions\n";
        std::unordered_map<std::string, std::size_t> session_counts;
        for (const auto& e : sessions_) ++session_counts[e.second.profile_id];
        for (const Profile& p : profiles()) {
            const std::size_t count = session_counts[p.id];
            std::string tags;
            for (const std::string& t : p.tags) { if (!tags.empty()) tags += ";"; tags += t; }
            out += csv(p.id) + "," + csv(p.display_name) + "," + csv(p.locale)
                 + "," + csv(p.theme) + "," + (p.locked ? "1" : "0") + ","
                 + (p.favorite ? "1" : "0") + "," + csv(tags) + ","
                 + std::to_string(count) + "\n";
        }
    } else {
        out = "# LUMEN userdata report\n\nSessions are records only; "
              "no credentials stored; TX OFF.\n\n"
              "| id | name | locale | theme | locked | favorite |\n"
              "|---|---|---|---|---|---|\n";
        for (const Profile& p : profiles())
            out += "| " + p.id + " | " + p.display_name + " | " + p.locale
                 + " | " + p.theme + " | " + (p.locked ? "yes" : "no")
                 + " | " + (p.favorite ? "yes" : "no") + " |\n";
    }
    return out;
}
bool Store::import_policy(std::string_view encoded, ImportPolicy policy,
                          ImportResult* result, std::string* error) {
    set_error(error, {});
    ImportResult out;
    Store incoming;
    if (!incoming.import_data(encoded, error)) {
        if (result) *result = out;
        return false;
    }
    // Work on copies: any failure leaves the store untouched.
    ProfileRegistry profiles = profiles_; TemplateRegistry templates = templates_;
    SessionRegistry sessions = sessions_; std::vector<std::string> order = order_;
    std::map<std::string, std::string> profile_map;
    const auto unique_id = [](const auto& registry, std::string base) {
        std::string candidate = base + "-import";
        int n = 2;
        while (registry.count(candidate))
            candidate = base + "-import" + std::to_string(n++);
        return candidate;
    };
    for (const ProfileTemplate& value : incoming.templates()) {
        const bool exists = templates.count(value.id) != 0;
        if (!exists) { templates.emplace(value.id, value); ++out.added; }
        else if (policy == ImportPolicy::Reject) {
            set_error(error, "import rejected: duplicate template " + value.id);
            if (result) *result = out;
            return false;
        } else if (policy == ImportPolicy::SkipExisting) ++out.skipped;
        else if (policy == ImportPolicy::ReplaceUnlocked) {
            templates[value.id] = value; ++out.replaced;
        } else {
            ProfileTemplate renamed = value;
            renamed.id = unique_id(templates, value.id);
            templates.emplace(renamed.id, renamed); ++out.renamed;
        }
    }
    for (const Profile& value : incoming.profiles()) {
        const auto existing = profiles.find(value.id);
        if (existing == profiles.end()) {
            profiles.emplace(value.id, value); order.push_back(value.id);
            profile_map[value.id] = value.id; ++out.added;
        } else if (policy == ImportPolicy::Reject) {
            set_error(error, "import rejected: duplicate profile " + value.id);
            if (result) *result = out;
            return false;
        } else if (policy == ImportPolicy::SkipExisting) {
            profile_map[value.id] = value.id; ++out.skipped;
        } else if (policy == ImportPolicy::ReplaceUnlocked) {
            if (existing->second.locked) {
                profile_map[value.id] = value.id; ++out.skipped;
            } else {
                profiles[value.id] = value;
                profile_map[value.id] = value.id; ++out.replaced;
            }
        } else {
            Profile renamed = value; renamed.id = unique_id(profiles, value.id);
            renamed.locked = false;
            profiles.emplace(renamed.id, renamed); order.push_back(renamed.id);
            profile_map[value.id] = renamed.id; ++out.renamed;
        }
    }
    for (const Session& value : incoming.sessions()) {
        Session session = value;
        const auto mapped = profile_map.find(value.profile_id);
        if (mapped != profile_map.end()) session.profile_id = mapped->second;
        if (!profiles.count(session.profile_id)) { ++out.skipped; continue; }
        const bool exists = sessions.count(session.id) != 0;
        if (!exists) { sessions.emplace(session.id, session); ++out.added; }
        else if (policy == ImportPolicy::Reject) {
            set_error(error, "import rejected: duplicate session " + session.id);
            if (result) *result = out;
            return false;
        } else if (policy == ImportPolicy::SkipExisting) ++out.skipped;
        else if (policy == ImportPolicy::ReplaceUnlocked) {
            sessions[session.id] = session; ++out.replaced;
        } else {
            session.id = unique_id(sessions, session.id);
            sessions.emplace(session.id, session); ++out.renamed;
        }
    }
    profiles_.swap(profiles); templates_.swap(templates);
    sessions_.swap(sessions); order_.swap(order);
    out.valid = true;
    if (result) *result = out;
    return true;
}
// ---- AI hooks (deterministic, local, output blocked) ----
std::string profile_signature(const Profile& profile) {
    std::string out = profile.locale + "|" + profile.theme;
    for (const std::string& tag : profile.tags) out += "|" + tag;
    for (const auto& pref : profile.preferences) out += "|" + pref.first + "=" + pref.second;
    return out;
}
ProfileProposal propose_profile(const Store& store, const ProfileRequest& request,
                                const TeachFeedback& teach) {
    ProfileProposal proposal;
    const std::string purpose = lowercase(request.purpose);
    struct Recipe { const char* key; const char* name; const char* theme;
                    std::vector<std::string> tags; StringMap prefs; };
    const std::vector<Recipe> recipes = {
        {"operator", "Operatore", "photon-dark", {"operator", "show"},
         {{"accent", "cyan"}, {"density", "compact"}}},
        {"guest", "Ospite", "dark", {"guest"}, {{"accent", "indigo"}}},
        {"artist", "Artista", "photon-dark", {"artist", "stage"},
         {{"accent", "violet"}, {"density", "comfortable"}}},
        {"technician", "Tecnico", "dark", {"technician", "rig"},
         {{"accent", "amber"}, {"density", "compact"}}},
        {"designer", "Designer", "photon-dark", {"designer", "show"},
         {{"accent", "cyan"}, {"density", "comfortable"}}},
    };
    const Recipe* recipe = nullptr;
    for (const Recipe& r : recipes)
        if (purpose.find(r.key) != std::string::npos) { recipe = &r; break; }
    const bool known = recipe != nullptr;
    if (!known) recipe = &recipes.front();
    const std::string locale = request.locale.empty() ? "it" : request.locale;
    int variant = 0;
    for (int attempt = 0; attempt < 8; ++attempt) {
        Profile profile;
        profile.id = "ai-" + std::string(recipe->key)
                   + (variant ? "-" + std::to_string(variant + 1) : "");
        profile.display_name = std::string(recipe->name) + " (AI demo)";
        profile.locale = locale; profile.theme = recipe->theme;
        profile.tags = recipe->tags;
        for (const std::string& tag : request.tags)
            if (!tag.empty() && std::find(profile.tags.begin(), profile.tags.end(), tag)
                == profile.tags.end()) profile.tags.push_back(tag);
        std::sort(profile.tags.begin(), profile.tags.end());
        profile.preferences = recipe->prefs;
        profile.favorite = request.favorite;
        profile.note = "AI proposal: no login, no credential, TX OFF";
        if (variant > 0)
            profile.preferences["accent"] =
                variant % 2 ? "amber" : "violet";
        const std::string signature = profile_signature(profile);
        const bool rejected = std::find(teach.rejected_signatures.begin(),
            teach.rejected_signatures.end(), signature)
            != teach.rejected_signatures.end();
        if (!rejected && !store.find_profile(profile.id)) {
            proposal.valid = true; proposal.profile = profile;
            const std::size_t fav_hits = store.favorite_tag_hits(profile.tags);
            proposal.score = (known ? 60 : 30)
                + static_cast<int>(std::min<std::size_t>(fav_hits, 5)) * 5
                + (locale == "it" || locale == "en" ? 10 : 0)
                + static_cast<int>(profile.tags.size()) * 2 - variant * 3;
            proposal.rationale = "purpose=" + std::string(recipe->key)
                + " locale=" + locale + " favorite-tag-hits="
                + std::to_string(fav_hits);
            proposal.explain = "inputs purpose/tags/locale/favorite; score "
                + std::to_string(proposal.score)
                + "; apply is a validated undoable intent; no login, "
                  "no credential stored, no session created, output "
                  "blocked, TX OFF";
            return proposal;
        }
        ++variant;
    }
    proposal.rationale = "no variant available (ids taken or teach-rejected)";
    proposal.explain = "proposal refused; output blocked, TX OFF";
    return proposal;
}
std::string preview_profile(const Store& store, const Profile& profile) {
    std::string error;
    if (!valid_profile(profile, &error))
        return "invalid: " + error + "; output blocked, TX OFF";
    const auto existing = store.find_profile(profile.id);
    if (existing && existing->locked)
        return "duplicate locked profile " + profile.id
             + "; apply would be refused; TX OFF";
    if (existing)
        return "duplicate profile " + profile.id
             + "; apply would be refused; TX OFF";
    return "valid new profile " + profile.id + " (" + profile.display_name
         + ", " + profile.locale + "/" + profile.theme
         + "); no login, no credential, no session; TX OFF";
}
} // namespace lumen::userdata

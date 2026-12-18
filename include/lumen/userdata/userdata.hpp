#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::userdata {

using StringMap = std::map<std::string, std::string, std::less<>>;

struct Profile {
    std::string id;
    std::string display_name;
    std::string locale{"en"};
    std::string theme{"dark"};
    std::vector<std::string> tags;
    StringMap preferences;

    bool operator==(const Profile&) const = default;
};

struct ProfileTemplate {
    std::string id;
    std::string name;
    std::string locale{"en"};
    std::string theme{"dark"};
    std::vector<std::string> tags;
    StringMap preferences;

    bool operator==(const ProfileTemplate&) const = default;
};

struct Session {
    std::string id;
    std::string profile_id;
    std::string started_at;
    std::string last_seen_at;

    bool operator==(const Session&) const = default;
};

enum class ProfileSort {
    id,
    display_name,
    locale
};

struct ProfileFilter {
    std::string text;
    std::string locale;
    std::string tag;
};

class Store {
public:
    bool put_profile(Profile profile, std::string* error = nullptr);
    std::optional<Profile> find_profile(std::string_view id) const;
    bool erase_profile(std::string_view id, std::string* error = nullptr);

    bool put_template(ProfileTemplate value, std::string* error = nullptr);
    std::optional<ProfileTemplate> find_template(std::string_view id) const;
    bool erase_template(std::string_view id, std::string* error = nullptr);
    bool apply_template(std::string_view profile_id,
                        std::string_view template_id,
                        std::string* error = nullptr);

    bool put_session(Session session, std::string* error = nullptr);
    std::optional<Session> find_session(std::string_view id) const;
    bool erase_session(std::string_view id);

    std::vector<Profile> search(const ProfileFilter& filter,
                                ProfileSort sort = ProfileSort::id,
                                bool ascending = true) const;

    std::size_t profile_count() const noexcept;
    std::size_t session_count() const noexcept;

    std::string export_data() const;
    bool import_data(std::string_view encoded, std::string* error = nullptr);

    static std::string encode_profile(const Profile& profile);
    static std::optional<Profile> decode_profile(std::string_view encoded,
                                                  std::string* error = nullptr);

private:
    using ProfileRegistry = std::map<std::string, Profile, std::less<>>;
    using TemplateRegistry = std::map<std::string, ProfileTemplate, std::less<>>;
    using SessionRegistry = std::map<std::string, Session, std::less<>>;

    ProfileRegistry profiles_;
    TemplateRegistry templates_;
    SessionRegistry sessions_;
};

} // namespace lumen::userdata

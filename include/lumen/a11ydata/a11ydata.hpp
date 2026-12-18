#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::a11ydata {

struct Status {
    bool ok = true;
    std::string error;

    explicit operator bool() const noexcept { return ok; }

    static Status failure(std::string message) {
        return {false, std::move(message)};
    }
};

template <class T>
struct Outcome {
    bool ok = false;
    T value{};
    std::string error;

    explicit operator bool() const noexcept { return ok; }

    static Outcome success(T result) {
        Outcome out;
        out.ok = true;
        out.value = std::move(result);
        return out;
    }

    static Outcome failure(std::string message) {
        Outcome out;
        out.error = std::move(message);
        return out;
    }
};

struct HelpText {
    std::string title;
    std::string body;
};

using HelpTranslations =
    std::map<std::string, HelpText, std::less<>>;
using HelpTable =
    std::map<std::string, HelpTranslations, std::less<>>;

struct Profile {
    std::string id;
    std::string name;
    std::string locale = "en";
    unsigned text_scale = 100;
    bool high_contrast = false;
    bool reduced_motion = false;
    bool keyboard_navigation = true;
    bool screen_reader = false;
    bool captions = true;
    HelpTable help;
};

enum class SortKey {
    id,
    name,
    locale
};

struct SearchFilter {
    std::string query;
    std::optional<std::string> locale;
    std::optional<bool> high_contrast;
    SortKey sort_by = SortKey::id;
    bool descending = false;
    bool search_help = true;
};

Status validate_profile(const Profile& profile);
Outcome<Profile> make_template(std::string id, std::string name,
                               std::string locale = "en");
Outcome<Profile> make_preset(std::string_view preset,
                             std::string profile_id = {});
const HelpText* resolve_help(const Profile& profile, std::string_view key,
                             std::string_view requested_locale);

class Registry {
public:
    Status add(Profile profile);
    Status upsert(Profile profile);
    Status erase(std::string_view id);

    const Profile* find(std::string_view id) const;
    std::vector<Profile> list() const;
    std::vector<Profile> search(const SearchFilter& filter = {}) const;
    std::size_t size() const noexcept;

private:
    std::map<std::string, Profile, std::less<>> profiles_;
};

std::string encode_profile(const Profile& profile);
Outcome<Profile> decode_profile(std::string_view encoded);
std::string export_profiles(const Registry& registry);
Outcome<Registry> import_profiles(std::string_view encoded);

} // namespace lumen::a11ydata

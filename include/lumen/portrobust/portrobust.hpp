#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::portrobust {

enum class Platform { macos, linux_os, raspberry_pi };
enum class State { empty, loading, ready, cancelled, error };
enum class ImportMode { insert_only, replace, merge };
enum class SortBy { id, name, platform };
enum class Preset { demo_safe, recovery_ready };

std::string_view to_string(Platform platform) noexcept;
std::optional<Platform> parse_platform(std::string_view value) noexcept;

struct Profile {
    std::string id;
    std::string name;
    Platform platform{Platform::linux_os};
    std::string description;
    bool enabled{true};
    std::vector<std::string> tags;
    std::map<std::string, std::string, std::less<>> settings;

    bool operator==(const Profile&) const = default;
};

struct ValidationIssue {
    std::string field;
    std::string message;
};

std::vector<ValidationIssue> validate(const Profile& profile);
std::string encode_profile(const Profile& profile);
std::optional<Profile> decode_profile(std::string_view encoded,
                                      std::string* error = nullptr);

std::optional<Profile> instantiate_template(
    std::string_view template_id, Platform platform,
    std::string id = {}, std::string* error = nullptr);
std::vector<Profile> templates_for(Platform platform);
bool apply_preset(Profile& profile, Preset preset,
                  std::string* error = nullptr);

struct SearchQuery {
    std::string text;
    std::optional<Platform> platform;
    std::optional<bool> enabled;
    std::optional<std::string> required_tag;
    bool include_id{false};
    bool include_name{true};
    bool include_description{true};
    bool include_tags{true};
    bool include_settings{false};
    SortBy sort_by{SortBy::id};
    bool ascending{true};
};

struct RecoveryIssue {
    std::string profile_id;
    std::string field;
    std::string message;
};

struct RecoveryReport {
    bool clean{true};
    bool recoverable{true};
    std::vector<RecoveryIssue> issues;
};

class Registry {
public:
    State state() const noexcept;
    const std::string& last_error() const noexcept;
    const Profile* find(std::string_view id) const;

    bool begin_load();
    bool finish_load(std::vector<Profile> profiles);
    bool cancel_load();
    bool fail_load(std::string message);

    bool add(Profile profile, std::string* error = nullptr);
    bool upsert(Profile profile, std::string* error = nullptr);
    bool erase(std::string_view id);
    void clear();

    std::vector<Profile> profiles() const;
    std::vector<Profile> search(const SearchQuery& query = {}) const;

    bool import_encoded(std::string_view encoded, ImportMode mode,
                        std::string* error = nullptr);
    std::optional<std::string> export_profile(
        std::string_view id) const;

    RecoveryReport recovery_check() const;
    bool recover();

private:
    std::map<std::string, Profile, std::less<>> profiles_;
    State state_{State::empty};
    std::string last_error_;
};

} // namespace lumen::portrobust

#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::testdata {

using Profile = std::map<std::string, std::string, std::less<>>;

bool set_value(Profile& profile, std::string_view key, std::string value);
bool erase_value(Profile& profile, std::string_view key);
std::optional<std::string> get_value(const Profile& profile,
                                     std::string_view key);

std::optional<std::string> encode_profile(const Profile& profile,
                                          std::string* error = nullptr);
std::optional<Profile> decode_profile(std::string_view encoded,
                                      std::string* error = nullptr);

// Import and export use the same canonical format as decode/encode.
std::optional<Profile> import_profile(std::string_view encoded,
                                      std::string* error = nullptr);
std::optional<std::string> export_profile(const Profile& profile,
                                          std::string* error = nullptr);

enum class TemplateKind {
    preset,
    profile_template
};

enum class SortOrder {
    id,
    name
};

enum class ApplyMode {
    merge,
    keep_existing,
    replace
};

struct ProfileTemplate {
    std::string id;
    std::string name;
    std::string description;
    TemplateKind kind{TemplateKind::profile_template};
    Profile values;
};

struct TemplateQuery {
    // Searches id, name, description, profile keys, and profile values.
    std::string text;
    std::optional<TemplateKind> kind;
    SortOrder sort{SortOrder::id};
    bool ascending{true};
};

class TemplateRegistry {
public:
    bool add(ProfileTemplate entry, std::string* error = nullptr);
    bool erase(std::string_view id);
    const ProfileTemplate* find(std::string_view id) const;

    std::vector<ProfileTemplate> search(
        const TemplateQuery& query = {}) const;
    std::size_t size() const noexcept;

    // merge overwrites matching keys; keep_existing only fills missing keys.
    // replace removes all existing profile values before applying the entry.
    bool apply(std::string_view id, Profile& profile, ApplyMode mode,
               std::string* error = nullptr) const;

private:
    std::map<std::string, ProfileTemplate, std::less<>> entries_;
};

struct TestCase {
    std::string id;
    std::string name;
    std::string category;
    std::vector<std::string> tags;
    bool enabled{true};
};

struct TestSuite {
    std::string id;
    std::string name;
    std::string description;
    std::vector<TestCase> cases;
};

struct SuiteQuery {
    // Searches suite id/name/description and matching case fields. Case fields
    // include case id/name/category/tags. Search is ASCII case-insensitive.
    std::string text;
    std::vector<std::string> required_tags;
    bool enabled_only{false};
    SortOrder sort{SortOrder::id};
    bool ascending{true};
};

class SuiteRegistry {
public:
    bool add(TestSuite suite, std::string* error = nullptr);
    bool erase(std::string_view id);
    const TestSuite* find(std::string_view id) const;

    // Every required tag must occur on a case. With enabled_only, only enabled
    // cases contribute to text and tag matching, and suites need an enabled
    // case.
    std::vector<TestSuite> search(const SuiteQuery& query = {}) const;
    std::size_t size() const noexcept;

private:
    std::map<std::string, TestSuite, std::less<>> entries_;
};

} // namespace lumen::testdata

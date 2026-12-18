#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::piboot {

enum class Step {
    profile,
    display,
    audio,
    adapter,
    done
};

struct Profile {
    std::string id;
    std::string name;
    std::string description;
    std::string display{"auto"};
    std::string resolution{"auto"};
    int brightness{100};
    std::string audio{"auto"};
    int volume{70};
    std::string adapter{"virtual"};
    bool output_enabled{false};
    bool completed{false};
    std::vector<std::string> tags;
};

struct ValidationIssue {
    Step step{Step::profile};
    std::string field;
    std::string message;
};

std::vector<ValidationIssue> validate(const Profile& profile);
std::vector<ValidationIssue> validate(const Profile& profile, Step step);

class ProfileCodec {
public:
    static std::string encode(const Profile& profile);
    static std::optional<Profile> decode(std::string_view data,
                                         std::string* error = nullptr);
};

class Wizard {
public:
    explicit Wizard(Profile profile = {});

    Profile& profile() noexcept;
    const Profile& profile() const noexcept;
    Step current_step() const noexcept;
    bool completed() const noexcept;

    bool advance();
    bool back();
    bool finish();

private:
    Profile profile_;
    Step current_{Step::display};
};

struct SearchOptions {
    bool id{true};
    bool name{true};
    bool description{true};
    bool tags{true};
    bool display{false};
    bool audio{false};
    bool adapter{false};
};

enum class SortBy {
    id,
    name,
    adapter
};

struct Filter {
    std::optional<bool> completed;
    std::optional<std::string> adapter;
    std::optional<std::string> tag;
    std::string query;
    SearchOptions search;
    SortBy sort{SortBy::name};
    bool ascending{true};
};

struct ProfileTemplate {
    std::string key;
    std::string label;
    Profile profile;
};

const std::vector<ProfileTemplate>& templates();

struct ImportReport {
    std::size_t imported{};
    std::size_t skipped{};
    std::vector<std::string> errors;
};

class ProfileRegistry {
public:
    bool add(Profile profile);
    bool remove(std::string_view id);
    const Profile* find(std::string_view id) const noexcept;
    std::vector<Profile> list(const Filter& filter = {}) const;

    std::optional<Profile> from_template(std::string_view key,
                                         std::string new_id) const;

    std::string export_all() const;
    ImportReport import_data(std::string_view data, bool overwrite = false);

    std::size_t size() const noexcept;

private:
    std::map<std::string, Profile, std::less<>> profiles_;
};

}  // namespace lumen::piboot

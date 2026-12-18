#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::windata {

enum class CheckState { pending, passed, failed };

struct ChecklistItem {
    std::string id;
    std::string title;
    bool required = true;
    CheckState state = CheckState::pending;
    std::string evidence;

    friend bool operator==(const ChecklistItem&, const ChecklistItem&) = default;
};

struct Artifact {
    std::string path;
    std::uint64_t bytes = 0;
    std::string checksum;
    bool required = true;

    friend bool operator==(const Artifact&, const Artifact&) = default;
};

struct Profile {
    std::string id;
    std::string name;
    std::string version;
    std::string target;
    std::string configuration;
    std::map<std::string, std::string, std::less<>> metadata;
    std::vector<Artifact> artifacts;
    std::vector<ChecklistItem> checklist;

    friend bool operator==(const Profile&, const Profile&) = default;
};

struct QASummary {
    std::size_t required_checks = 0;
    std::size_t passed_required = 0;
    std::size_t missing_required = 0;
    std::size_t failed_required = 0;
    bool ready = true;
};

bool valid_profile(const Profile& profile, std::string* error = nullptr);
QASummary summarize(const std::vector<ChecklistItem>& checklist) noexcept;
std::optional<std::string> encode_profile(
    const Profile& profile, std::string* error = nullptr);
std::optional<Profile> decode_profile(
    std::string_view encoded, std::string* error = nullptr);

class ChecklistRegistry {
public:
    bool upsert(ChecklistItem item);
    bool erase(std::string_view id);
    const ChecklistItem* find(std::string_view id) const;
    std::vector<ChecklistItem> items() const;
    std::vector<ChecklistItem> search(std::string_view query = {}) const;
    QASummary summary() const noexcept;

private:
    std::map<std::string, ChecklistItem, std::less<>> items_;
};

enum class SortBy { id, name, target };

struct SearchQuery {
    std::string text;
    std::optional<std::string> target;
    std::optional<std::string> configuration;
    // Text search defaults to profile identity fields only.
    bool include_metadata = false;
    bool include_artifacts = false;
    bool include_checklist = false;
    SortBy sort_by = SortBy::id;
    bool descending = false;
};

class PackagingRegistry {
public:
    bool upsert(Profile profile);
    bool erase(std::string_view id);
    const Profile* find(std::string_view id) const;
    std::vector<Profile> search(const SearchQuery& query = {}) const;

    bool add_template(std::string name, Profile profile);
    bool instantiate_template(std::string_view name, std::string new_id);
    std::vector<std::string> template_names() const;

    std::optional<std::string> export_profile(
        std::string_view id, std::string* error = nullptr) const;
    bool import_profile(std::string_view encoded, std::string* error = nullptr);

private:
    std::map<std::string, Profile, std::less<>> profiles_;
    std::map<std::string, Profile, std::less<>> templates_;
};

}  // namespace lumen::windata

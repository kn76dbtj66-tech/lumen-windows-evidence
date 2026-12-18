#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::chgdata {

enum class ChangeKind { Added, Changed, Fixed, Security, Removed, Note };
enum class SortField { Id, Date, Version, Title };
enum class ImportMode { Merge, Replace };

struct ChangelogEntry {
    std::string id;
    std::string version;
    std::string date;
    ChangeKind kind{ChangeKind::Note};
    std::string title;
    std::string body;
    bool breaking{false};
    std::vector<std::string> tags;
    std::vector<std::string> links;

    friend bool operator==(const ChangelogEntry&, const ChangelogEntry&) = default;
};

struct SearchOptions {
    std::string query;
    bool search_id{false};
    bool search_title{true};
    bool search_body{true};
    bool search_tags{true};
    std::vector<std::string> versions;
    std::vector<ChangeKind> kinds;
    std::vector<std::string> required_tags;
    std::string date_from;
    std::string date_to;
    bool breaking_only{false};
    SortField sort{SortField::Date};
    bool descending{false};
};

struct Profile {
    std::string name;
    SearchOptions search;
};

bool valid_entry(const ChangelogEntry& entry, std::string* error = nullptr);
std::string kind_name(ChangeKind kind);

class Registry {
public:
    bool upsert(ChangelogEntry entry, std::string* error = nullptr);
    bool erase(std::string_view id);
    const ChangelogEntry* find(std::string_view id) const;
    std::vector<ChangelogEntry> all() const;
    std::vector<ChangelogEntry> search(const SearchOptions& options = {}) const;

    std::string export_data() const;
    // Merge upserts matching IDs and keeps unmatched local entries.
    bool import_data(std::string_view data, ImportMode mode = ImportMode::Merge,
                     std::string* error = nullptr);

private:
    std::map<std::string, ChangelogEntry, std::less<>> entries_;
};

class PresetLibrary {
public:
    bool put(Profile profile);
    bool erase(std::string_view name);
    const Profile* find(std::string_view name) const;
    std::vector<std::string> names() const;

private:
    std::map<std::string, Profile, std::less<>> profiles_;
};

class TemplateLibrary {
public:
    bool put(std::string name, ChangelogEntry prototype);
    bool erase(std::string_view name);
    std::optional<ChangelogEntry> instantiate(
        std::string_view name, std::string_view id,
        std::string_view version = {}, std::string_view date = {}) const;
    std::vector<std::string> names() const;

private:
    std::map<std::string, ChangelogEntry, std::less<>> templates_;
};

std::string encode_profile(const Profile& profile);
bool decode_profile(std::string_view data, Profile& profile,
                    std::string* error = nullptr);

std::string render_release_notes(const std::vector<ChangelogEntry>& entries,
                                std::string_view version = {});

} // namespace lumen::chgdata

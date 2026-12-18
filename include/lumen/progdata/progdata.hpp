#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::progdata {

using FixtureId = std::uint32_t;

struct Status {
    bool ok{};
    std::string error{};
};

struct Group {
    std::string id{};
    std::string name{};
    std::vector<FixtureId> fixtures{};
};

struct Selection {
    std::string id{};
    std::string name{};
    std::vector<FixtureId> fixtures{};
};

struct SearchFilter {
    std::string text{};
    std::optional<FixtureId> fixture{};
    std::optional<std::size_t> min_fixtures{};
    std::optional<std::size_t> max_fixtures{};
};

enum class SortField { id, name, fixture_count };
enum class SortDirection { ascending, descending };

class Registry {
public:
    using GroupMap = std::map<std::string, Group, std::less<>>;
    using SelectionMap = std::map<std::string, Selection, std::less<>>;

    Status register_group(Group group);
    Status register_selection(Selection selection);
    bool erase_group(std::string_view id);
    bool erase_selection(std::string_view id);

    const Group* find_group(std::string_view id) const;
    const Selection* find_selection(std::string_view id) const;

    const GroupMap& groups() const noexcept;
    const SelectionMap& selections() const noexcept;

    std::vector<Group> search_groups(
        const SearchFilter& filter = {},
        SortField sort = SortField::name,
        SortDirection direction = SortDirection::ascending) const;

    std::vector<Selection> search_selections(
        const SearchFilter& filter = {},
        SortField sort = SortField::name,
        SortDirection direction = SortDirection::ascending) const;

private:
    GroupMap groups_;
    SelectionMap selections_;
};

struct Preset {
    std::string id{};
    std::string name{};
    std::map<std::string, std::int32_t, std::less<>> values;
};

using ValueTemplate = Preset;
using Template = Preset;

struct Profile {
    std::string name{"Default"};
    Registry registry;
    std::map<std::string, Preset, std::less<>> templates;
    std::map<std::pair<FixtureId, std::string>, std::int32_t> programmer;
};

Status register_template(Profile& profile, Preset item);
bool erase_template(Profile& profile, std::string_view id);
const Preset* find_template(const Profile& profile, std::string_view id);
Status set_programmer_value(
    Profile& profile, FixtureId fixture, std::string attribute, std::int32_t value);
Status apply_template(
    Profile& profile, std::string_view template_id, const std::vector<FixtureId>& fixtures);
void clear_programmer(Profile& profile);

inline Status register_preset(Profile& profile, Preset item) {
    return register_template(profile, std::move(item));
}

inline bool erase_preset(Profile& profile, std::string_view id) {
    return erase_template(profile, id);
}

inline const Preset* find_preset(const Profile& profile, std::string_view id) {
    return find_template(profile, id);
}

inline Status apply_preset(
    Profile& profile, std::string_view preset_id, const std::vector<FixtureId>& fixtures) {
    return apply_template(profile, preset_id, fixtures);
}

struct EncodedProfile {
    bool ok{};
    std::string data{};
    std::string error{};
};

struct DecodeResult {
    bool ok{};
    Profile profile;
    std::string error{};
};

EncodedProfile encode_profile(const Profile& profile);
DecodeResult decode_profile(std::string_view data);

inline EncodedProfile export_profile(const Profile& profile) {
    return encode_profile(profile);
}

inline DecodeResult import_profile(std::string_view data) {
    return decode_profile(data);
}

} // namespace lumen::progdata

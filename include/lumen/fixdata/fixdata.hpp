#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::fixdata {

struct Channel {
    std::uint16_t offset{};
    std::string name;
    std::string function;

    bool operator==(const Channel&) const = default;
};

struct Profile {
    std::string id;
    std::string mode;
    std::vector<Channel> channels;

    bool operator==(const Profile&) const = default;
};

struct Fixture {
    std::string id;
    std::string manufacturer;
    std::string model;
    std::vector<std::string> tags;
    std::vector<Profile> profiles;

    bool operator==(const Fixture&) const = default;
};

struct FixtureTemplate {
    std::string id;
    std::string name;
    std::string manufacturer;
    std::string model;
    std::vector<std::string> tags;
    Profile profile;

    bool operator==(const FixtureTemplate&) const = default;
};

struct Filter {
    std::string query;
    std::string manufacturer;
    std::string tag;

    bool operator==(const Filter&) const = default;
};

struct Preset {
    std::string id;
    std::string name;
    Filter filter;

    bool operator==(const Preset&) const = default;
};

enum class SortField {
    Id,
    Manufacturer,
    Model
};

std::string encode_profile(const Profile& profile);
std::optional<Profile> decode_profile(std::string_view data,
                                      std::string* error = nullptr);

class Catalog {
public:
    bool add_fixture(Fixture fixture);
    bool add_template(FixtureTemplate value);
    bool add_preset(Preset value);

    const Fixture* find_fixture(std::string_view id) const noexcept;
    const FixtureTemplate* find_template(std::string_view id) const noexcept;
    const Preset* find_preset(std::string_view id) const noexcept;

    std::optional<Fixture> instantiate(std::string_view template_id,
                                       std::string fixture_id) const;

    std::vector<const Fixture*> search(
        const Filter& filter = {},
        SortField sort = SortField::Id,
        bool ascending = true) const;

    std::vector<const Fixture*> search_preset(
        std::string_view preset_id,
        SortField sort = SortField::Id,
        bool ascending = true) const;

    std::size_t fixture_count() const noexcept;
    std::size_t template_count() const noexcept;
    std::size_t preset_count() const noexcept;

    std::string export_data() const;
    bool import_data(std::string_view data, std::string* error = nullptr);

private:
    std::map<std::string, Fixture, std::less<>> fixtures_;
    std::map<std::string, FixtureTemplate, std::less<>> templates_;
    std::map<std::string, Preset, std::less<>> presets_;
};

} // namespace lumen::fixdata

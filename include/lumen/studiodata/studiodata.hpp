#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::studiodata {

struct Channel {
    std::string name;
    std::uint8_t default_value{};
};

struct FixtureDefinition {
    std::string id;
    std::string manufacturer;
    std::string model;
    std::string mode;
    std::vector<Channel> channels;
};

struct Fixture {
    std::string id;
    std::string definition_id;
    std::string name;
    std::uint16_t universe{1};
    std::uint16_t address{1};
    std::vector<std::uint8_t> values;
};

struct ValueSet {
    std::string id;
    std::string name;
    std::string definition_id;
    std::vector<std::uint8_t> values;
};

using DefinitionRegistry =
    std::map<std::string, FixtureDefinition, std::less<>>;
using FixtureRegistry = std::map<std::string, Fixture, std::less<>>;
using ValueSetRegistry = std::map<std::string, ValueSet, std::less<>>;

enum class SortField {
    Id,
    Name,
    Manufacturer,
    Model,
    Universe,
    Address
};

struct FixtureFilter {
    std::string query;
    std::string manufacturer;
    std::string definition_id;
    std::string mode;
    std::optional<std::uint16_t> universe;
    SortField sort{SortField::Name};
    bool ascending{true};
};

class StudioData {
public:
    bool add_definition(FixtureDefinition definition,
                        std::string* error = nullptr);
    bool add_fixture(Fixture fixture, std::string* error = nullptr);
    bool add_preset(ValueSet preset, std::string* error = nullptr);
    bool add_template(ValueSet fixture_template,
                      std::string* error = nullptr);

    bool instantiate_template(std::string_view template_id,
                              std::string fixture_id,
                              std::string fixture_name,
                              std::uint16_t universe,
                              std::uint16_t address,
                              std::string* error = nullptr);
    bool apply_preset(std::string_view fixture_id,
                      std::string_view preset_id,
                      std::string* error = nullptr);

    const DefinitionRegistry& definitions() const noexcept;
    const FixtureRegistry& fixtures() const noexcept;
    const ValueSetRegistry& presets() const noexcept;
    const ValueSetRegistry& templates() const noexcept;

    const FixtureDefinition* find_definition(std::string_view id) const;
    const Fixture* find_fixture(std::string_view id) const;
    const ValueSet* find_preset(std::string_view id) const;
    const ValueSet* find_template(std::string_view id) const;

    std::vector<Fixture> search_fixtures(
        const FixtureFilter& filter = {}) const;

private:
    DefinitionRegistry definitions_;
    FixtureRegistry fixtures_;
    ValueSetRegistry presets_;
    ValueSetRegistry templates_;
};

std::string export_fixtures(const StudioData& data);
bool import_fixtures(std::string_view text,
                     StudioData& data,
                     std::string* error = nullptr);

std::string encode_profile(const StudioData& data);
bool decode_profile(std::string_view text,
                    StudioData& data,
                    std::string* error = nullptr);

}  // namespace lumen::studiodata

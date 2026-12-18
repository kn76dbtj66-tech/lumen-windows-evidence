#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::progview {

enum class AttributeFamily : std::uint8_t {
    Intensity,
    Position,
    Color,
    Beam,
    Control,
    Other
};

enum class ValueUnit : std::uint8_t {
    Raw,
    Percent,
    Dmx,
    Degrees
};

enum class DiffState : std::uint8_t {
    NoReference,
    Same,
    Changed
};

enum class SortMode : std::uint8_t {
    FixtureId,
    FixtureName,
    AttributeFamily,
    AttributeName,
    AttributeValue
};

struct AttributeState {
    std::string name;
    AttributeFamily family{AttributeFamily::Other};
    ValueUnit unit{ValueUnit::Raw};
    double value{0.0};
    bool touched{false};
    bool active{false};
    std::optional<double> preset_value;
};

struct FixtureState {
    std::uint32_t id{0};
    std::string name;
    std::vector<AttributeState> attributes;
};

struct ProgrammerState {
    std::vector<FixtureState> fixtures;
};

struct ViewConfig {
    std::string fixture_filter;
    std::string attribute_filter;
    std::optional<AttributeFamily> family_filter;
    bool group_by_family{true};
    SortMode sort_mode{SortMode::FixtureId};
    bool ascending{true};
    std::string sort_attribute;
    unsigned precision{1};
};

struct AttributeColumn {
    std::string name;
    AttributeFamily family{AttributeFamily::Other};
    ValueUnit unit{ValueUnit::Raw};
};

struct Cell {
    bool present{false};
    bool touched{false};
    bool active{false};
    double value{0.0};
    std::optional<double> preset_value;
    std::string formatted;
    DiffState diff{DiffState::NoReference};
};

struct FixtureRow {
    std::uint32_t id{0};
    std::string name;
    std::vector<Cell> cells;
};

struct ColumnGroup {
    std::optional<AttributeFamily> family;
    std::string label;
    std::vector<std::size_t> column_indices;
};

struct ViewModel {
    std::vector<AttributeColumn> columns;
    std::vector<FixtureRow> rows;
    std::vector<ColumnGroup> groups;
};

[[nodiscard]] std::string_view family_name(AttributeFamily family) noexcept;
[[nodiscard]] std::string format_value(
    double value,
    ValueUnit unit,
    unsigned precision = 1);

[[nodiscard]] std::string encode_config(const ViewConfig& config);

// Returns nullopt for invalid or unsupported encodings. When supplied, error
// receives a short, deterministic explanation.
[[nodiscard]] std::optional<ViewConfig> decode_config(
    std::string_view encoded,
    std::string* error = nullptr);

[[nodiscard]] ViewModel build_view(
    const ProgrammerState& state,
    const ViewConfig& config = {});

} // namespace lumen::progview

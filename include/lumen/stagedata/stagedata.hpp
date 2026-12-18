#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::stagedata {

template <typename T>
struct Result {
    std::optional<T> value;
    std::string error;

    explicit operator bool() const noexcept { return value.has_value(); }
};

struct FixtureTemplate {
    std::string id;
    std::string name;
    std::string type;
    std::uint16_t channels{1};
    double width_mm{100.0};
    double height_mm{100.0};

    bool operator==(const FixtureTemplate&) const = default;
};

struct Fixture {
    std::string id;
    std::string name;
    std::string template_id;
    std::string type;
    std::uint16_t universe{1};
    std::uint16_t address{1};
    double x_mm{0.0};
    double y_mm{0.0};
    double rotation_deg{0.0};
    std::string notes;

    bool operator==(const Fixture&) const = default;
};

struct StagePlot {
    std::string id;
    std::string name;
    double width_mm{10000.0};
    double height_mm{6000.0};
    std::vector<Fixture> fixtures;

    bool operator==(const StagePlot&) const = default;
};

struct Preset {
    std::string id;
    std::string name;
    std::vector<Fixture> fixtures;

    bool operator==(const Preset&) const = default;
};

struct Profile {
    std::vector<FixtureTemplate> templates;
    std::vector<Preset> presets;

    bool operator==(const Profile&) const = default;
};

enum class SortField {
    Id,
    Name,
    Type,
    Universe,
    Address,
    X,
    Y
};

struct FixtureFilter {
    std::string text;
    std::string type;
    std::optional<std::uint16_t> universe;
    std::optional<std::uint16_t> min_address;
    std::optional<std::uint16_t> max_address;
    SortField sort{SortField::Name};
    bool descending{false};
};

bool valid(const FixtureTemplate& value);
bool valid(const Fixture& value);
bool valid(const StagePlot& value);
bool valid(const Preset& value);

Result<std::string> export_plot(const StagePlot& plot);
Result<StagePlot> import_plot(std::string_view data);

Result<std::string> encode_profile(const Profile& profile);
Result<Profile> decode_profile(std::string_view data);

std::vector<Fixture> search(const StagePlot& plot,
                            const FixtureFilter& filter = {});

class StagePlotRegistry {
public:
    bool set_template(FixtureTemplate value);
    bool set_preset(Preset value);
    bool set_plot(StagePlot value);
    bool erase_plot(std::string_view id);

    const FixtureTemplate* find_template(std::string_view id) const;
    const Preset* find_preset(std::string_view id) const;
    const StagePlot* find_plot(std::string_view id) const;

    const std::vector<FixtureTemplate>& templates() const noexcept;
    const std::vector<Preset>& presets() const noexcept;
    const std::vector<StagePlot>& plots() const noexcept;

    bool apply_preset(std::string_view plot_id, std::string_view preset_id);
    Profile profile() const;

private:
    std::vector<FixtureTemplate> templates_;
    std::vector<Preset> presets_;
    std::vector<StagePlot> plots_;
};

}  // namespace lumen::stagedata

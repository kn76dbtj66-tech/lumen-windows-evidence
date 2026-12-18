#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::paldata {

enum class Interpolation : std::uint8_t { Linear = 0, Step = 1 };
enum class ColorSpace : std::uint8_t { SRgb = 0, Linear = 1 };

struct Profile {
    Interpolation interpolation{Interpolation::Linear};
    ColorSpace color_space{ColorSpace::SRgb};
    bool cyclic{false};

    bool operator==(const Profile&) const = default;
};

struct Stop {
    std::uint16_t position{0}; // 0..10000 inclusive
    std::uint32_t rgba{0};      // 0xRRGGBBAA

    bool operator==(const Stop&) const = default;
};

struct Palette {
    std::string id;
    std::string name;
    std::vector<std::string> tags;
    std::vector<Stop> stops;
    Profile profile;

    bool operator==(const Palette&) const = default;
};

struct Preset {
    std::string key;
    std::string title;
    Palette palette;
};

enum class SortBy : std::uint8_t { Id, Name, StopCount };

struct Filter {
    std::string text;
    std::vector<std::string> tags; // All requested tags must match.
    SortBy sort_by{SortBy::Name};
    bool descending{false};
};

bool validate(const Palette& palette, std::string* error = nullptr);
std::optional<std::string> encode_profile(Profile profile);
std::optional<Profile> decode_profile(std::string_view encoded);

std::vector<Preset> built_in_presets();
std::optional<Palette> instantiate_preset(std::string_view key,
                                          std::string id);

std::optional<std::string> export_palette(const Palette& palette,
                                          std::string* error = nullptr);
std::optional<Palette> import_palette(std::string_view data,
                                      std::string* error = nullptr);
std::optional<std::string> export_palettes(
    const std::vector<Palette>& palettes, std::string* error = nullptr);
std::optional<std::vector<Palette>> import_palettes(
    std::string_view data, std::string* error = nullptr);

class Registry {
public:
    bool insert(Palette palette, std::string* error = nullptr);
    bool replace(Palette palette, std::string* error = nullptr);
    bool erase(std::string_view id, std::string* error = nullptr);
    std::optional<Palette> get(std::string_view id) const;

    std::vector<Palette> all() const;
    std::vector<Palette> search(const Filter& filter = {}) const;

    bool import_data(std::string_view data, std::string* error = nullptr);
    std::optional<std::string> export_data(std::string* error = nullptr) const;

private:
    std::map<std::string, Palette> items_;
};

} // namespace lumen::paldata

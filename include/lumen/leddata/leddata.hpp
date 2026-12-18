#ifndef LUMEN_LEDDATA_LEDDATA_HPP
#define LUMEN_LEDDATA_LEDDATA_HPP

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::leddata {

inline constexpr std::uint32_t kProfileVersion = 1U;

struct Wall {
    std::string id;
    std::string name;
    std::uint32_t pixel_width{0U};
    std::uint32_t pixel_height{0U};
    double width_mm{0.0};
    double height_mm{0.0};
    std::string processor;

    bool operator==(const Wall&) const = default;
};

struct Profile {
    std::string id;
    std::string name;
    std::uint32_t refresh_hz{60U};
    std::uint8_t bit_depth{8U};
    double brightness{1.0};
    std::string color_space{"sRGB"};
    std::vector<Wall> walls;

    bool operator==(const Profile&) const = default;
};

enum class WallSort : std::uint8_t {
    id,
    name,
    pixel_width,
    pixel_height,
    processor
};

struct WallFilter {
    std::string text;
    std::optional<std::uint32_t> min_pixel_width;
    std::optional<std::uint32_t> max_pixel_width;
    std::optional<std::uint32_t> min_pixel_height;
    std::optional<std::uint32_t> max_pixel_height;
};

bool validate(const Wall& wall, std::string* error = nullptr);
bool validate(const Profile& profile, std::string* error = nullptr);

std::optional<std::string> encode_profile(
    const Profile& profile, std::string* error = nullptr);
std::optional<Profile> decode_profile(
    std::string_view encoded, std::string* error = nullptr);
std::optional<std::string> export_profile(
    const Profile& profile, std::string* error = nullptr);
std::optional<Profile> import_profile(
    std::string_view encoded, std::string* error = nullptr);

class WallRegistry {
public:
    bool upsert(const Wall& wall, std::string* error = nullptr);
    bool erase(std::string_view id);
    const Wall* find(std::string_view id) const;
    std::vector<Wall> list() const;
    std::vector<Wall> search(
        const WallFilter& filter,
        WallSort sort = WallSort::id,
        bool descending = false) const;

private:
    std::map<std::string, Wall, std::less<>> walls_;
};

struct ProfileTemplate {
    std::string id;
    std::string name;
    Profile defaults;
};

class TemplateRegistry {
public:
    TemplateRegistry();

    bool upsert(ProfileTemplate item, std::string* error = nullptr);
    bool erase(std::string_view id);
    std::optional<ProfileTemplate> find(std::string_view id) const;
    std::vector<ProfileTemplate> list() const;
    std::optional<Profile> instantiate(
        std::string_view template_id,
        std::string_view profile_id,
        std::string_view profile_name,
        std::string* error = nullptr) const;

private:
    std::map<std::string, ProfileTemplate, std::less<>> templates_;
};

} // namespace lumen::leddata

#endif

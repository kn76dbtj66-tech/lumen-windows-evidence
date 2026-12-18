#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace lumen::attrdata {

enum class Kind : std::uint8_t { Scalar, Color, Beam, Depth };
enum class SortKey : std::uint8_t { Id, Label, Kind };

struct Color {
    std::uint8_t r{};
    std::uint8_t g{};
    std::uint8_t b{};
    std::uint8_t w{};
    bool operator==(const Color&) const = default;
};

struct Beam {
    double pan{};
    double tilt{};
    double zoom{};
    double focus{};
    double iris{};
    double shutter{};
    bool operator==(const Beam&) const = default;
};

struct Depth {
    double near_mm{};
    double far_mm{};
    double focus_mm{};
    bool operator==(const Depth&) const = default;
};

using Value = std::variant<double, Color, Beam, Depth>;

struct Attribute {
    std::string id;
    std::string label;
    std::string unit;
    Value value;
    bool operator==(const Attribute&) const = default;
};

struct Profile {
    std::string name;
    std::vector<Attribute> attributes;
    bool operator==(const Profile&) const = default;
};

struct SearchQuery {
    std::string text;
    std::optional<Kind> kind;
    SortKey sort{SortKey::Id};
    bool descending{};
};

Kind kind_of(const Value& value) noexcept;
std::string_view kind_name(Kind kind) noexcept;
std::optional<Kind> parse_kind(std::string_view text) noexcept;
bool valid(const Attribute& attribute, std::string* error = nullptr);

class Registry {
public:
    bool set(Attribute attribute, std::string* error = nullptr);
    bool erase(std::string_view id);
    const Attribute* find(std::string_view id) const;
    std::size_t size() const noexcept;
    std::vector<Attribute> all() const;
    std::vector<Attribute> search(const SearchQuery& query) const;
    bool replace(const std::vector<Attribute>& attributes,
                 std::string* error = nullptr);

private:
    std::map<std::string, Attribute, std::less<>> entries_;
};

struct NamedColor {
    std::string name;
    Color value;
    bool operator==(const NamedColor&) const = default;
};

class ColorRegistry {
public:
    bool add(std::string name, Color color, std::string* error = nullptr);
    bool erase(std::string_view name);
    const Color* find(std::string_view name) const;
    std::vector<NamedColor> search(std::string_view text = {},
                                   bool descending = false) const;

private:
    std::map<std::string, Color, std::less<>> entries_;
};

struct Preset {
    std::string id;
    std::string name;
    std::vector<Attribute> attributes;
    bool operator==(const Preset&) const = default;
};

class Catalog {
public:
    bool save(Preset preset, std::string* error = nullptr);
    bool erase(std::string_view id);
    const Preset* find(std::string_view id) const;
    std::vector<Preset> all() const;
    std::vector<Preset> search(std::string_view text = {},
                               bool descending = false) const;
    bool apply(std::string_view id, Registry& registry,
               std::string* error = nullptr) const;

private:
    std::map<std::string, Preset, std::less<>> entries_;
};

using PresetCatalog = Catalog;
using AttributeTemplate = Preset;
using TemplateCatalog = Catalog;

bool encode_profile(const Profile& profile, std::string& output,
                    std::string* error = nullptr);
bool decode_profile(std::string_view text, Profile& output,
                    std::string* error = nullptr);
bool export_profile(const Registry& registry, std::string_view name,
                    std::string& output, std::string* error = nullptr);
bool import_profile(std::string_view text, Registry& registry,
                    std::string* error = nullptr);

} // namespace lumen::attrdata

#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::xchgdata {

using Fields = std::map<std::string, std::string, std::less<>>;
using Profile = Fields;

enum class ItemKind {
    fixture,
    cue,
    preset,
    template_data,
    profile
};

struct Item {
    std::string id;
    ItemKind kind{ItemKind::fixture};
    std::string name;
    Fields fields;

    friend bool operator==(const Item&, const Item&) = default;
};

struct Package {
    std::string id{"local"};
    std::string profile{"local"};
    Fields metadata;
    std::vector<Item> items;

    friend bool operator==(const Package&, const Package&) = default;
};

// Text searches id, name, kind, field names, and field values by default.
// Field matches a field name exactly; value is a case-insensitive substring.
struct Filter {
    std::string text;
    std::optional<ItemKind> kind;
    std::string field;
    std::string value;
};

enum class SortKey {
    id,
    name,
    kind
};

std::string_view kind_name(ItemKind kind);
std::string encode_package(const Package& package);
Package decode_package(std::string_view encoded);
std::string encode_profile(const Profile& profile);
Profile decode_profile(std::string_view encoded);

class PackageRegistry {
public:
    void put(Package package);
    bool erase(std::string_view id);
    const Package* find(std::string_view id) const noexcept;
    std::vector<std::string> ids() const;
    std::size_t size() const noexcept;

private:
    std::map<std::string, Package, std::less<>> packages_;
};

class Model {
public:
    explicit Model(Package package = {});

    const Package& package() const noexcept;
    void set_package(Package package);
    void import_package(std::string_view encoded);
    std::string export_package() const;

    void upsert(Item item);
    bool erase(std::string_view id);
    const Item* find(std::string_view id) const noexcept;

    std::vector<Item> search(
        const Filter& filter = {},
        SortKey sort = SortKey::name,
        bool ascending = true) const;

    void save_preset(Item item);
    void save_template(Item item);
    std::vector<Item> presets(
        SortKey sort = SortKey::name,
        bool ascending = true) const;
    std::vector<Item> templates(
        SortKey sort = SortKey::name,
        bool ascending = true) const;

private:
    Package package_;
};

} // namespace lumen::xchgdata

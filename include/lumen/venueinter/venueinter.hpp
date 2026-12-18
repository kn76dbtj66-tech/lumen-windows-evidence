#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::venueinter {

enum class ObjectKind : std::uint8_t {
    fixture,
    group,
    prop,
    camera,
    other
};

enum class SelectionMode : std::uint8_t {
    replace,
    add,
    toggle,
    remove
};

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct VenueObject {
    std::string id;
    std::string label;
    ObjectKind kind = ObjectKind::other;
    Vec3 position{};
    std::vector<std::string> tags;
    bool visible = true;
    bool locked = false;
};

struct Filter {
    std::string text;
    std::optional<ObjectKind> kind;
    std::optional<bool> visible;
    std::optional<bool> locked;
    std::vector<std::string> tags_all;
};

struct InteractionProfile {
    std::string name;
    Filter filter;
    std::vector<std::string> selected_ids;
};

struct BatchResult {
    std::size_t changed = 0;
    std::size_t skipped = 0;
};

struct AccessibleAction {
    std::string id;
    std::string label;
    std::string shortcut;
    bool enabled = true;
};

struct AccessibleObject {
    std::string id;
    std::string name;
    std::string role;
    std::string description;
    std::vector<AccessibleAction> actions;
};

class InteractionRegistry {
public:
    bool upsert(VenueObject object);
    bool erase(std::string_view id);
    const VenueObject* find(std::string_view id) const;
    std::size_t size() const noexcept;

    bool select(std::string_view id, SelectionMode mode);
    void clear_selection() noexcept;
    std::vector<std::string> selected_ids() const;
    std::size_t select_matching(const Filter& filter, bool additive = false);

    bool set_filter(Filter filter);
    const Filter& active_filter() const noexcept;
    std::vector<std::string> search() const;
    std::vector<std::string> search(const Filter& filter) const;

    BatchResult batch_set_visible(
        const std::vector<std::string>& ids, bool visible);
    BatchResult batch_set_locked(
        const std::vector<std::string>& ids, bool locked);
    BatchResult batch_translate(
        const std::vector<std::string>& ids, Vec3 delta);

    BatchResult batch_selected_set_visible(bool visible);
    BatchResult batch_selected_set_locked(bool locked);
    BatchResult batch_selected_translate(Vec3 delta);

    std::optional<AccessibleObject> accessible_info(
        std::string_view id) const;
    bool perform_accessible_action(
        std::string_view id, std::string_view action_id);

    InteractionProfile profile(std::string name) const;
    bool apply_profile(const InteractionProfile& profile);

private:
    std::map<std::string, VenueObject, std::less<>> objects_;
    std::set<std::string, std::less<>> selected_;
    Filter active_filter_;
};

std::optional<std::string> encode_profile(
    const InteractionProfile& profile);
std::optional<InteractionProfile> decode_profile(std::string_view encoded);

} // namespace lumen::venueinter

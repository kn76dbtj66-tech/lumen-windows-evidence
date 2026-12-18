#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::diaginter {

enum class Kind : std::uint8_t { Diagnostic, Performance, Log };
enum class Severity : std::uint8_t { Trace, Info, Warning, Error, Critical };
enum class Device : std::uint8_t { Keyboard, Mouse, Touch };
enum class EventKind : std::uint8_t { Key, Activate, Select, LongPress };
enum class Key : std::uint8_t {
    Unknown,
    Up,
    Down,
    Home,
    End,
    Enter,
    Space,
    Escape,
    SelectAll,
    Delete,
    Acknowledge,
    Pin
};
enum class BatchAction : std::uint8_t {
    Acknowledge,
    Unacknowledge,
    Pin,
    Unpin,
    Remove
};
enum class Role : std::uint8_t { Diagnostic, Performance, Log };

struct Item {
    std::string id;
    Kind kind = Kind::Diagnostic;
    Severity severity = Severity::Info;
    std::int64_t time_ms = 0;
    std::string title;
    std::string detail;
    std::string source;
    bool acknowledged = false;
    bool pinned = false;
};

struct Filter {
    std::uint8_t kind_mask = 0x07;
    std::uint8_t severity_mask = 0x1f;
    bool include_acknowledged = true;
    bool pinned_only = false;
    std::string query;
};

struct Profile {
    Filter filter;
    std::uint16_t touch_target_dp = 44;
    bool announce_updates = true;
    bool high_contrast = false;
};

struct InputEvent {
    Device device = Device::Keyboard;
    EventKind type = EventKind::Key;
    Key key = Key::Unknown;
    std::string target_id;
    bool additive = false;
};

struct InputResult {
    bool handled = false;
    bool changed = false;
    std::string focused_id;
    std::string announcement;
};

struct AccessibilityNode {
    std::string id;
    Role role = Role::Diagnostic;
    std::string label;
    std::string description;
    bool selected = false;
    bool focused = false;
    bool expanded = false;
    std::vector<std::string> actions;
};

class Registry {
public:
    bool add(Item item);
    bool erase(std::string_view id);
    const Item* find(std::string_view id) const;
    std::size_t size() const;

    const Profile& profile() const;
    bool set_profile(const Profile& profile);
    const Filter& filter() const;
    bool set_filter(const Filter& filter);

    std::vector<std::string> visible_ids() const;
    bool select(std::string_view id, bool selected = true);
    bool toggle_selection(std::string_view id);
    void clear_selection();
    std::size_t select_visible();
    std::vector<std::string> selected_ids() const;
    std::size_t apply_to_selection(BatchAction action);

    bool expanded(std::string_view id) const;
    std::optional<AccessibilityNode> accessibility(
        std::string_view id) const;

    InputResult handle(const InputEvent& event);
    const std::string& focused_id() const;

private:
    Item* find_mut(std::string_view id);
    bool matches(const Item& item) const;
    bool is_visible(std::string_view id) const;
    bool focus_to(std::string_view id);
    bool toggle_expanded(std::string_view id);
    std::size_t apply_to_ids(const std::vector<std::string>& ids,
                             BatchAction action);

    std::vector<Item> items_;
    std::vector<std::string> selected_;
    std::vector<std::string> expanded_;
    std::string focus_id_;
    Profile profile_;
};

std::string encode_profile(const Profile& profile);
std::optional<Profile> decode_profile(std::string_view encoded);

} // namespace lumen::diaginter

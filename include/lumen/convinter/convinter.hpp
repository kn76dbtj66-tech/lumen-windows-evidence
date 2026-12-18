#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::convinter {

using Id = std::uint64_t;

inline constexpr std::string_view model_scope =
    "Deterministic interaction state only; no language model inference.";

enum class Role : std::uint8_t { system, user, assistant, tool };

struct Message {
    Id id{};
    Id conversation_id{};
    Role role{Role::user};
    std::string text;
    std::int64_t timestamp_ms{};
    bool pinned{};
    bool archived{};
};

struct Conversation {
    Id id{};
    std::string title;
    bool archived{};
    std::vector<Id> message_ids;
};

struct SearchFilter {
    std::string query;
    std::optional<Id> conversation_id;
    std::optional<Role> role;
    bool include_archived{};
};

struct InteractionProfile {
    std::string name{"default"};
    bool wrap_navigation{true};
    bool range_select_on_shift{true};
    bool toggle_select_on_control{true};
    bool touch_tap_toggles{};
    bool announce_focus{true};
};

enum class AccessibilityKind : std::uint8_t {
    message_added,
    message_deleted,
    selection_changed,
    focus_changed,
    state_changed,
    activation_requested
};

struct AccessibilityEvent {
    AccessibilityKind kind{};
    std::optional<Id> target;
    std::string message;
};

struct AccessibilityHooks {
    std::function<void(const AccessibilityEvent&)> announce;
};

struct AccessibleMessage {
    Id id{};
    std::string role;
    std::string label;
    bool selected{};
    bool focused{};
    bool pinned{};
    bool archived{};
    std::size_t position{};
    std::size_t set_size{};
};

enum class InputDevice : std::uint8_t { keyboard, mouse, touch };
enum class Key : std::uint8_t { none, up, down, home, end, space, enter, escape, a };
enum class PointerAction : std::uint8_t { none, press, release, move };

struct InputEvent {
    InputDevice device{InputDevice::keyboard};
    Key key{Key::none};
    PointerAction pointer{PointerAction::none};
    Id target{};
    bool shift{};
    bool control{};
};

struct InputResult {
    bool handled{};
    bool activated{};
    std::optional<Id> focused;
    std::vector<Id> selected;
};

class Store {
public:
    Id create_conversation(std::string title);
    bool rename_conversation(Id id, std::string title);
    bool archive_conversation(Id id, bool archived);
    bool erase_conversation(Id id);

    Id add_message(Id conversation_id, Role role, std::string text,
                   std::int64_t timestamp_ms = 0);
    bool erase_message(Id id);

    const Conversation* conversation(Id id) const;
    const Message* message(Id id) const;
    std::vector<Id> conversation_ids(bool include_archived = false) const;
    std::vector<Id> message_ids() const;
    std::vector<Id> search(const SearchFilter& filter = {}) const;

    void set_selection(const std::vector<Id>& ids);
    std::vector<Id> selected_ids() const;
    std::size_t batch_pin(bool pinned);
    std::size_t batch_archive(bool archived);
    std::size_t batch_delete();

    void set_view(const std::vector<Id>& ordered_message_ids);
    InputResult handle_input(const InputEvent& event);
    std::optional<Id> focused_id() const;
    std::vector<AccessibleMessage> accessible_messages() const;

    void set_accessibility_hooks(AccessibilityHooks hooks);
    void set_profile(InteractionProfile profile);
    const InteractionProfile& profile() const;

private:
    Id next_id_{1};
    std::map<Id, Conversation> conversations_;
    std::map<Id, Message> messages_;
    std::set<Id> selected_;
    std::vector<Id> visible_;
    bool has_view_{};
    std::optional<Id> focused_;
    std::optional<Id> anchor_;
    AccessibilityHooks hooks_;
    InteractionProfile profile_;

    void emit(AccessibilityEvent event);
    void set_focus(std::optional<Id> id);
    void toggle_selection(Id id);
    void select_range(Id target, bool additive);
    bool erase_one(Id id);
    std::optional<std::size_t> visible_index(Id id) const;
};

std::string role_name(Role role);
std::string encode_profile(const InteractionProfile& profile);
std::optional<InteractionProfile> decode_profile(std::string_view encoded);

} // namespace lumen::convinter

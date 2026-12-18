#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::wininter {

enum class QaState { todo, passed, failed, blocked };
std::string_view to_string(QaState state) noexcept;
std::optional<QaState> parse_state(std::string_view value) noexcept;

struct CheckItem {
    std::string id;
    std::string label;
    std::string section;
    QaState state{QaState::todo};
    bool selected{false};
};

struct Filter {
    std::string text;
    std::string section;
    std::optional<QaState> state;
};

enum class InputDevice { keyboard, mouse, touch, accessibility };
enum class Key { none, up, down, space, enter, a, escape };
enum class InputAction {
    none,
    activate,
    toggle_selection,
    clear_selection,
    set_state
};

struct InputEvent {
    InputDevice device{InputDevice::keyboard};
    Key key{Key::none};
    InputAction action{InputAction::none};
    std::string target_id{};
    std::optional<QaState> state{};
    bool shift{false};
    bool control{false};
};

struct AccessibilityNode {
    std::string role;
    std::string id;
    std::string label;
    std::string value;
    bool selected{false};
    bool focused{false};
    std::vector<std::string> actions;
};

struct ProfileEntry {
    std::string id;
    QaState state{QaState::todo};
};

struct Profile {
    std::string name;
    std::vector<ProfileEntry> entries;
};

class InteractionRegistry {
public:
    bool add(CheckItem item);
    const CheckItem* find(std::string_view id) const noexcept;
    const std::vector<CheckItem>& items() const noexcept;

    void set_filter(Filter filter);
    const Filter& filter() const noexcept;
    std::vector<std::string> search(const Filter& filter) const;
    std::vector<std::string> visible_ids() const;

    bool select(std::string_view id, bool selected = true);
    std::vector<std::string> selected_ids() const;
    std::size_t clear_selection();
    std::size_t select_visible(bool selected = true);
    std::size_t apply_selected(QaState state);
    bool set_state(std::string_view id, QaState state);

    // Ctrl+A selects visible items; arrows move focus; Shift+arrows extend
    // selection; Space toggles selection; Enter toggles TODO/PASS; Escape clears.
    // Pointer activate selects a row, and set_state supports status controls.
    bool handle(const InputEvent& event);
    std::vector<AccessibilityNode> accessibility_snapshot() const;

    Profile make_profile(std::string name) const;
    bool apply_profile(const Profile& profile);

private:
    CheckItem* find_mutable(std::string_view id) noexcept;
    bool focus_item(std::string_view id, bool extend_selection);
    bool move_focus(int delta, bool extend_selection);

    std::vector<CheckItem> items_;
    Filter filter_;
    std::string focus_id_;
    std::string anchor_id_;
};

// Empty output means the profile is invalid. Encoding sorts entries by ID.
std::string encode_profile(const Profile& profile);
std::optional<Profile> decode_profile(std::string_view encoded);

} // namespace lumen::wininter

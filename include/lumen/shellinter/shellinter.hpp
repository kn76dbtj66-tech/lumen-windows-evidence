#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::shellinter {

enum class InputDevice {
    Keyboard,
    Mouse,
    Touch,
    Pen
};

struct Binding {
    InputDevice device{InputDevice::Keyboard};
    std::string gesture;
    std::string action;
    bool enabled{true};
};

class InteractionRegistry {
public:
    bool bind(InputDevice device, std::string_view gesture,
              std::string_view action, bool enabled = true);
    bool remove(InputDevice device, std::string_view gesture);
    bool set_enabled(InputDevice device, std::string_view gesture, bool enabled);

    // Returns only enabled bindings.
    const Binding* resolve(InputDevice device, std::string_view gesture) const;
    const std::vector<Binding>& bindings() const noexcept;

private:
    std::vector<Binding> bindings_;
};

enum class BatchOperation {
    Select,
    Deselect,
    Toggle
};

class SelectionModel {
public:
    // IDs must be nonempty and unique. Existing selections are retained when possible.
    bool set_items(const std::vector<std::string>& item_ids);
    bool select(std::string_view item_id);
    bool deselect(std::string_view item_id);
    bool toggle(std::string_view item_id);

    // All IDs are validated before any change is made. Duplicate targets count once.
    bool apply_batch(BatchOperation operation,
                     const std::vector<std::string>& item_ids);

    void select_all();
    void clear() noexcept;
    void invert();

    const std::vector<std::string>& items() const noexcept;
    const std::vector<std::string>& selected() const noexcept;

private:
    std::vector<std::string> items_;
    std::vector<std::string> selected_;
};

struct SearchDocument {
    std::string id;
    std::string text;
    std::vector<std::string> tags;
};

class SearchFilterModel {
public:
    // Document IDs must be nonempty and unique. Tags are sorted and deduplicated.
    bool set_documents(const std::vector<SearchDocument>& documents);
    void set_query(std::string_view query);
    bool set_required_tags(const std::vector<std::string>& tags);
    bool set_excluded_tags(const std::vector<std::string>& tags);

    const std::string& query() const noexcept;
    const std::vector<std::string>& required_tags() const noexcept;
    const std::vector<std::string>& excluded_tags() const noexcept;
    std::vector<std::string> results() const;

private:
    std::vector<SearchDocument> documents_;
    std::string query_;
    std::vector<std::string> required_tags_;
    std::vector<std::string> excluded_tags_;
};

struct AccessibilityHook {
    std::string target_id;
    std::string role;
    std::string label;
    std::string description;
    std::string shortcut;
    bool focusable{true};
};

class AccessibilityModel {
public:
    bool set_hook(const AccessibilityHook& hook);
    bool remove_hook(std::string_view target_id);
    const AccessibilityHook* hook_for(std::string_view target_id) const;
    const std::vector<AccessibilityHook>& hooks() const noexcept;

    bool announce(std::string_view message);
    void clear_announcements() noexcept;
    const std::vector<std::string>& announcements() const noexcept;

private:
    std::vector<AccessibilityHook> hooks_;
    std::vector<std::string> announcements_;
};

struct InteractionProfile {
    InteractionRegistry registry;
    bool multi_select_enabled{true};
    bool search_enabled{true};
    bool accessibility_enabled{true};
    AccessibilityModel accessibility;
};

// Encodes a deterministic, versioned text profile. Decode rejects malformed
// input and duplicate bindings or accessibility targets.
std::string encode_profile(const InteractionProfile& profile);
std::optional<InteractionProfile> decode_profile(std::string_view encoded);

} // namespace lumen::shellinter

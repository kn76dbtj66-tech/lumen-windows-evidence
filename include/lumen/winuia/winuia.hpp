#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::winuia {

enum class ControlType : std::uint8_t {
    Window,
    Pane,
    Group,
    Button,
    CheckBox,
    RadioButton,
    Text,
    Edit,
    Slider,
    ProgressBar,
    List,
    ListItem,
    ComboBox,
    Tab,
    TabItem,
    Tree,
    TreeItem,
    Menu,
    MenuItem,
    Hyperlink,
    Document,
    Custom
};

enum class Pattern : std::uint8_t {
    Invoke,
    Value,
    RangeValue,
    Selection,
    SelectionItem,
    Toggle,
    ExpandCollapse,
    Text,
    Scroll,
    Window
};

std::string_view to_string(ControlType type) noexcept;
std::string_view to_string(Pattern pattern) noexcept;
std::optional<ControlType> parse_control_type(std::string_view text) noexcept;
std::optional<Pattern> parse_pattern(std::string_view text) noexcept;
bool supports_pattern(ControlType type, Pattern pattern) noexcept;

struct Node {
    std::uint32_t id = 0;
    std::uint32_t parent_id = 0;
    ControlType control_type = ControlType::Custom;
    std::int32_t tab_index = 0;
    bool enabled = true;
    bool focusable = false;
    bool focused = false;
    std::string name;
    std::string automation_id;
    std::string help_text;
    std::vector<Pattern> patterns;
};

class Tree {
public:
    bool add(Node node);
    const Node* find(std::uint32_t id) const noexcept;
    const std::vector<Node>& nodes() const noexcept;

    bool validate(std::string* error = nullptr) const;
    std::vector<std::uint32_t> focus_order() const;
    std::optional<std::uint32_t> focused_id() const noexcept;

    // Encoding is canonical: nodes are ordered by ID and patterns by enum value.
    std::optional<std::string> encode(std::string* error = nullptr) const;
    static std::optional<Tree> decode(
        std::string_view data,
        std::string* error = nullptr);

private:
    std::vector<Node> nodes_;
};

enum class AnnouncementPriority : std::uint8_t {
    Polite,
    Assertive
};

struct Announcement {
    std::uint32_t node_id = 0;
    std::string text;
    AnnouncementPriority priority = AnnouncementPriority::Polite;
};

class NarratorQueue {
public:
    // node_id 0 represents an announcement not associated with a tree node.
    bool enqueue(
        std::uint32_t node_id,
        std::string text,
        AnnouncementPriority priority = AnnouncementPriority::Polite);

    const Announcement* peek() const noexcept;
    std::optional<Announcement> pop_next();
    std::size_t size() const noexcept;
    bool empty() const noexcept;
    void clear() noexcept;

private:
    std::deque<Announcement> items_;
};

} // namespace lumen::winuia

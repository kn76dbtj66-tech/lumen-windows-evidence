#include "lumen/winuia/winuia.hpp"

#include <algorithm>
#include <charconv>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace lumen::winuia {
namespace {

constexpr std::string_view kHeader = "LUMEN-UIA-TREE\t1";

bool fail(std::string* error, std::string_view message) {
    if (error != nullptr) {
        error->assign(message);
    }
    return false;
}

bool valid_priority(AnnouncementPriority priority) noexcept {
    return priority == AnnouncementPriority::Polite ||
           priority == AnnouncementPriority::Assertive;
}

bool is_unreserved(unsigned char ch) noexcept {
    return (ch >= 'A' && ch <= 'Z') ||
           (ch >= 'a' && ch <= 'z') ||
           (ch >= '0' && ch <= '9') ||
           ch == '_' || ch == '-' || ch == '.';
}

char hex_digit(unsigned char value) noexcept {
    constexpr char digits[] = "0123456789ABCDEF";
    return digits[value & 0x0F];
}

int from_hex(char ch) noexcept {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    return -1;
}

std::string escape_field(std::string_view input) {
    std::string result;
    result.reserve(input.size());
    for (const unsigned char ch : input) {
        if (is_unreserved(ch)) {
            result.push_back(static_cast<char>(ch));
        } else {
            result.push_back('%');
            result.push_back(hex_digit(static_cast<unsigned char>(ch >> 4U)));
            result.push_back(hex_digit(ch));
        }
    }
    return result;
}

bool unescape_field(std::string_view input, std::string& output) {
    output.clear();
    output.reserve(input.size());
    for (std::size_t index = 0; index < input.size(); ++index) {
        const char ch = input[index];
        if (ch != '%') {
            output.push_back(ch);
            continue;
        }
        if (index + 2 >= input.size()) {
            return false;
        }
        const int high = from_hex(input[index + 1]);
        const int low = from_hex(input[index + 2]);
        if (high < 0 || low < 0) {
            return false;
        }
        output.push_back(static_cast<char>((high << 4) | low));
        index += 2;
    }
    return true;
}

std::vector<std::string_view> split_fields(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (true) {
        const std::size_t separator = line.find('\t', start);
        if (separator == std::string_view::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, separator - start));
        start = separator + 1;
    }
    return fields;
}

template <typename Integer>
bool parse_integer(std::string_view text, Integer& output) {
    if (text.empty()) {
        return false;
    }
    const char* const begin = text.data();
    const char* const end = begin + text.size();
    const auto result = std::from_chars(begin, end, output);
    return result.ec == std::errc{} && result.ptr == end;
}

bool parse_bool(std::string_view text, bool& output) {
    if (text == "0") {
        output = false;
        return true;
    }
    if (text == "1") {
        output = true;
        return true;
    }
    return false;
}

bool parse_patterns(std::string_view text, std::vector<Pattern>& output) {
    output.clear();
    if (text.empty()) {
        return true;
    }

    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t separator = text.find(',', start);
        const std::size_t end =
            separator == std::string_view::npos ? text.size() : separator;
        const auto parsed = parse_pattern(text.substr(start, end - start));
        if (!parsed.has_value()) {
            return false;
        }
        output.push_back(*parsed);
        if (separator == std::string_view::npos) {
            break;
        }
        start = separator + 1;
    }
    return true;
}

} // namespace

std::string_view to_string(ControlType type) noexcept {
    switch (type) {
    case ControlType::Window: return "Window";
    case ControlType::Pane: return "Pane";
    case ControlType::Group: return "Group";
    case ControlType::Button: return "Button";
    case ControlType::CheckBox: return "CheckBox";
    case ControlType::RadioButton: return "RadioButton";
    case ControlType::Text: return "Text";
    case ControlType::Edit: return "Edit";
    case ControlType::Slider: return "Slider";
    case ControlType::ProgressBar: return "ProgressBar";
    case ControlType::List: return "List";
    case ControlType::ListItem: return "ListItem";
    case ControlType::ComboBox: return "ComboBox";
    case ControlType::Tab: return "Tab";
    case ControlType::TabItem: return "TabItem";
    case ControlType::Tree: return "Tree";
    case ControlType::TreeItem: return "TreeItem";
    case ControlType::Menu: return "Menu";
    case ControlType::MenuItem: return "MenuItem";
    case ControlType::Hyperlink: return "Hyperlink";
    case ControlType::Document: return "Document";
    case ControlType::Custom: return "Custom";
    }
    return {};
}

std::string_view to_string(Pattern pattern) noexcept {
    switch (pattern) {
    case Pattern::Invoke: return "Invoke";
    case Pattern::Value: return "Value";
    case Pattern::RangeValue: return "RangeValue";
    case Pattern::Selection: return "Selection";
    case Pattern::SelectionItem: return "SelectionItem";
    case Pattern::Toggle: return "Toggle";
    case Pattern::ExpandCollapse: return "ExpandCollapse";
    case Pattern::Text: return "Text";
    case Pattern::Scroll: return "Scroll";
    case Pattern::Window: return "Window";
    }
    return {};
}

std::optional<ControlType> parse_control_type(std::string_view text) noexcept {
    constexpr ControlType types[] = {
        ControlType::Window, ControlType::Pane, ControlType::Group,
        ControlType::Button, ControlType::CheckBox, ControlType::RadioButton,
        ControlType::Text, ControlType::Edit, ControlType::Slider,
        ControlType::ProgressBar, ControlType::List, ControlType::ListItem,
        ControlType::ComboBox, ControlType::Tab, ControlType::TabItem,
        ControlType::Tree, ControlType::TreeItem, ControlType::Menu,
        ControlType::MenuItem, ControlType::Hyperlink, ControlType::Document,
        ControlType::Custom
    };
    for (const ControlType type : types) {
        if (to_string(type) == text) {
            return type;
        }
    }
    return std::nullopt;
}

std::optional<Pattern> parse_pattern(std::string_view text) noexcept {
    constexpr Pattern patterns[] = {
        Pattern::Invoke, Pattern::Value, Pattern::RangeValue,
        Pattern::Selection, Pattern::SelectionItem, Pattern::Toggle,
        Pattern::ExpandCollapse, Pattern::Text, Pattern::Scroll,
        Pattern::Window
    };
    for (const Pattern pattern : patterns) {
        if (to_string(pattern) == text) {
            return pattern;
        }
    }
    return std::nullopt;
}

bool supports_pattern(ControlType type, Pattern pattern) noexcept {
    switch (pattern) {
    case Pattern::Invoke:
        return type == ControlType::Button ||
               type == ControlType::MenuItem ||
               type == ControlType::Hyperlink;
    case Pattern::Value:
        return type == ControlType::Edit || type == ControlType::ComboBox;
    case Pattern::RangeValue:
        return type == ControlType::Slider ||
               type == ControlType::ProgressBar;
    case Pattern::Selection:
        return type == ControlType::List || type == ControlType::ComboBox ||
               type == ControlType::Tab || type == ControlType::Tree;
    case Pattern::SelectionItem:
        return type == ControlType::ListItem || type == ControlType::TabItem ||
               type == ControlType::TreeItem ||
               type == ControlType::RadioButton;
    case Pattern::Toggle:
        return type == ControlType::CheckBox ||
               type == ControlType::RadioButton;
    case Pattern::ExpandCollapse:
        return type == ControlType::ComboBox || type == ControlType::Menu ||
               type == ControlType::MenuItem || type == ControlType::TreeItem;
    case Pattern::Text:
        return type == ControlType::Text || type == ControlType::Edit ||
               type == ControlType::Document;
    case Pattern::Scroll:
        return type == ControlType::Window || type == ControlType::Pane ||
               type == ControlType::List || type == ControlType::Tree;
    case Pattern::Window:
        return type == ControlType::Window;
    }
    return false;
}

bool Tree::add(Node node) {
    if (node.id == 0 || find(node.id) != nullptr) {
        return false;
    }
    nodes_.push_back(std::move(node));
    return true;
}

const Node* Tree::find(std::uint32_t id) const noexcept {
    const auto it = std::find_if(
        nodes_.begin(), nodes_.end(),
        [id](const Node& node) { return node.id == id; });
    return it == nodes_.end() ? nullptr : &*it;
}

const std::vector<Node>& Tree::nodes() const noexcept {
    return nodes_;
}

bool Tree::validate(std::string* error) const {
    if (error != nullptr) {
        error->clear();
    }
    if (nodes_.empty()) {
        return true;
    }

    std::unordered_map<std::uint32_t, const Node*> by_id;
    by_id.reserve(nodes_.size());
    std::size_t root_count = 0;
    std::size_t focused_count = 0;

    for (const Node& node : nodes_) {
        if (node.id == 0) {
            return fail(error, "node ID must be nonzero");
        }
        if (!by_id.emplace(node.id, &node).second) {
            return fail(error, "node IDs must be unique");
        }
        if (to_string(node.control_type).empty()) {
            return fail(error, "unknown control type");
        }
        if (node.tab_index < 0) {
            return fail(error, "tab index must be nonnegative");
        }
        if (node.parent_id == 0) {
            ++root_count;
        }
        if (node.focused) {
            ++focused_count;
            if (!node.focusable || !node.enabled) {
                return fail(error, "focused node must be enabled and focusable");
            }
        }

        std::unordered_set<Pattern> seen_patterns;
        for (const Pattern pattern : node.patterns) {
            if (to_string(pattern).empty()) {
                return fail(error, "unknown control pattern");
            }
            if (!supports_pattern(node.control_type, pattern)) {
                return fail(error, "control pattern is incompatible with type");
            }
            if (!seen_patterns.insert(pattern).second) {
                return fail(error, "control patterns must be unique");
            }
        }
    }

    if (root_count != 1) {
        return fail(error, "tree must have exactly one root");
    }
    if (focused_count > 1) {
        return fail(error, "tree may have at most one focused node");
    }

    for (const Node& node : nodes_) {
        if (node.parent_id != 0 && by_id.find(node.parent_id) == by_id.end()) {
            return fail(error, "parent node does not exist");
        }
    }

    for (const Node& node : nodes_) {
        std::unordered_set<std::uint32_t> path;
        const Node* current = &node;
        while (current->parent_id != 0) {
            if (!path.insert(current->id).second) {
                return fail(error, "tree contains a cycle");
            }
            current = by_id.at(current->parent_id);
        }
    }

    return true;
}

std::vector<std::uint32_t> Tree::focus_order() const {
    std::vector<const Node*> focusable_nodes;
    for (const Node& node : nodes_) {
        if (node.focusable && node.enabled) {
            focusable_nodes.push_back(&node);
        }
    }
    std::sort(
        focusable_nodes.begin(), focusable_nodes.end(),
        [](const Node* left, const Node* right) {
            if (left->tab_index != right->tab_index) {
                return left->tab_index < right->tab_index;
            }
            return left->id < right->id;
        });

    std::vector<std::uint32_t> result;
    result.reserve(focusable_nodes.size());
    for (const Node* node : focusable_nodes) {
        result.push_back(node->id);
    }
    return result;
}

std::optional<std::uint32_t> Tree::focused_id() const noexcept {
    for (const Node& node : nodes_) {
        if (node.focused) {
            return node.id;
        }
    }
    return std::nullopt;
}

std::optional<std::string> Tree::encode(std::string* error) const {
    if (!validate(error)) {
        return std::nullopt;
    }

    std::vector<const Node*> ordered;
    ordered.reserve(nodes_.size());
    for (const Node& node : nodes_) {
        ordered.push_back(&node);
    }
    std::sort(
        ordered.begin(), ordered.end(),
        [](const Node* left, const Node* right) {
            return left->id < right->id;
        });

    std::string result(kHeader);
    result.push_back('\n');
    for (const Node* node : ordered) {
        result += std::to_string(node->id);
        result.push_back('\t');
        result += std::to_string(node->parent_id);
        result.push_back('\t');
        result.append(to_string(node->control_type));
        result.push_back('\t');
        result += std::to_string(node->tab_index);
        result.push_back('\t');
        result += node->enabled ? "1" : "0";
        result.push_back('\t');
        result += node->focusable ? "1" : "0";
        result.push_back('\t');
        result += node->focused ? "1" : "0";
        result.push_back('\t');
        result += escape_field(node->name);
        result.push_back('\t');
        result += escape_field(node->automation_id);
        result.push_back('\t');
        result += escape_field(node->help_text);
        result.push_back('\t');

        std::vector<Pattern> patterns = node->patterns;
        std::sort(
            patterns.begin(), patterns.end(),
            [](Pattern left, Pattern right) {
                return static_cast<unsigned int>(left) <
                       static_cast<unsigned int>(right);
            });
        for (std::size_t index = 0; index < patterns.size(); ++index) {
            if (index != 0) {
                result.push_back(',');
            }
            result.append(to_string(patterns[index]));
        }
        result.push_back('\n');
    }
    return result;
}

std::optional<Tree> Tree::decode(std::string_view data, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    const std::size_t header_end = data.find('\n');
    const std::string_view header =
        header_end == std::string_view::npos ? data : data.substr(0, header_end);
    if (header != kHeader) {
        fail(error, "invalid tree header or version");
        return std::nullopt;
    }

    Tree tree;
    if (header_end == std::string_view::npos) {
        return tree;
    }

    std::size_t cursor = header_end + 1;
    while (cursor < data.size()) {
        const std::size_t line_end = data.find('\n', cursor);
        const std::size_t end =
            line_end == std::string_view::npos ? data.size() : line_end;
        const auto fields = split_fields(data.substr(cursor, end - cursor));
        if (fields.size() != 11) {
            fail(error, "tree row must contain 11 fields");
            return std::nullopt;
        }

        Node node;
        if (!parse_integer(fields[0], node.id) ||
            !parse_integer(fields[1], node.parent_id) ||
            !parse_integer(fields[3], node.tab_index)) {
            fail(error, "invalid numeric field");
            return std::nullopt;
        }
        const auto control_type = parse_control_type(fields[2]);
        if (!control_type.has_value()) {
            fail(error, "unknown control type");
            return std::nullopt;
        }
        node.control_type = *control_type;
        if (!parse_bool(fields[4], node.enabled) ||
            !parse_bool(fields[5], node.focusable) ||
            !parse_bool(fields[6], node.focused)) {
            fail(error, "boolean fields must be 0 or 1");
            return std::nullopt;
        }
        if (!unescape_field(fields[7], node.name) ||
            !unescape_field(fields[8], node.automation_id) ||
            !unescape_field(fields[9], node.help_text)) {
            fail(error, "invalid percent escape in text field");
            return std::nullopt;
        }
        if (!parse_patterns(fields[10], node.patterns)) {
            fail(error, "unknown or malformed control pattern");
            return std::nullopt;
        }
        if (!tree.add(std::move(node))) {
            fail(error, "node ID must be nonzero and unique");
            return std::nullopt;
        }

        if (line_end == std::string_view::npos) {
            cursor = data.size();
        } else {
            cursor = line_end + 1;
        }
    }

    if (!tree.validate(error)) {
        return std::nullopt;
    }
    return tree;
}

bool NarratorQueue::enqueue(
    std::uint32_t node_id,
    std::string text,
    AnnouncementPriority priority) {
    if (text.empty() || !valid_priority(priority)) {
        return false;
    }
    items_.push_back(Announcement{node_id, std::move(text), priority});
    return true;
}

const Announcement* NarratorQueue::peek() const noexcept {
    return items_.empty() ? nullptr : &items_.front();
}

std::optional<Announcement> NarratorQueue::pop_next() {
    if (items_.empty()) {
        return std::nullopt;
    }
    Announcement next = std::move(items_.front());
    items_.pop_front();
    return next;
}

std::size_t NarratorQueue::size() const noexcept {
    return items_.size();
}

bool NarratorQueue::empty() const noexcept {
    return items_.empty();
}

void NarratorQueue::clear() noexcept {
    items_.clear();
}

} // namespace lumen::winuia

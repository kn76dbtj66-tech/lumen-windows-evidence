#include "lumen/xchginter/xchginter.hpp"

#include <iterator>
#include <algorithm>
#include <cctype>
#include <utility>

namespace lumen::xchginter {
namespace {

bool valid_format(Format format) noexcept {
    switch (format) {
    case Format::Gdtf:
    case Format::Mvr:
    case Format::Ofl:
    case Format::Dxf:
        return true;
    }
    return false;
}

bool valid_operation(Operation operation) noexcept {
    return operation == Operation::Import || operation == Operation::Export;
}

unsigned int format_order(Format format) noexcept {
    return static_cast<unsigned int>(format);
}

void set_error(std::string* output, const char* message) {
    if (output != nullptr) {
        *output = message;
    }
}

char ascii_lower(char value) noexcept {
    if (value >= 'A' && value <= 'Z') {
        return static_cast<char>(value - 'A' + 'a');
    }
    return value;
}

std::string lowercase(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (char character : value) {
        result.push_back(ascii_lower(character));
    }
    return result;
}

bool contains_ascii_case_insensitive(std::string_view value,
                                     std::string_view query) {
    return lowercase(value).find(lowercase(query)) != std::string::npos;
}

bool is_unreserved(unsigned char value) noexcept {
    return (value >= 'a' && value <= 'z') ||
           (value >= 'A' && value <= 'Z') ||
           (value >= '0' && value <= '9') ||
           value == '-' || value == '_' || value == '.' || value == '~';
}

std::string encode_component(std::string_view value) {
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (char character : value) {
        const auto byte = static_cast<unsigned char>(character);
        if (is_unreserved(byte)) {
            result.push_back(character);
        } else {
            result.push_back('%');
            result.push_back(hex[(byte >> 4U) & 0x0FU]);
            result.push_back(hex[byte & 0x0FU]);
        }
    }
    return result;
}

int hex_value(char value) noexcept {
    if (value >= '0' && value <= '9') {
        return value - '0';
    }
    if (value >= 'A' && value <= 'F') {
        return value - 'A' + 10;
    }
    if (value >= 'a' && value <= 'f') {
        return value - 'a' + 10;
    }
    return -1;
}

std::optional<std::string> decode_component(std::string_view value) {
    std::string result;
    for (std::size_t index = 0; index < value.size(); ++index) {
        if (value[index] != '%') {
            const auto byte = static_cast<unsigned char>(value[index]);
            if (!is_unreserved(byte)) {
                return std::nullopt;
            }
            result.push_back(value[index]);
            continue;
        }
        if (index + 2U >= value.size()) {
            return std::nullopt;
        }
        const int high = hex_value(value[index + 1U]);
        const int low = hex_value(value[index + 2U]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        result.push_back(static_cast<char>((high << 4) | low));
        index += 2U;
    }
    return result;
}

bool take_line(std::string_view& remaining, std::string_view& line) {
    const std::size_t newline = remaining.find('\n');
    if (newline == std::string_view::npos) {
        return false;
    }
    line = remaining.substr(0, newline);
    remaining.remove_prefix(newline + 1U);
    return true;
}

bool has_extension_characters(std::string_view extension) noexcept {
    if (extension.size() < 2U || extension.front() != '.') {
        return false;
    }
    for (std::size_t index = 1; index < extension.size(); ++index) {
        const char value = extension[index];
        const bool alphanumeric =
            (value >= 'a' && value <= 'z') ||
            (value >= '0' && value <= '9');
        if (!alphanumeric) {
            return false;
        }
    }
    return true;
}

} // namespace

std::string_view format_name(Format format) noexcept {
    switch (format) {
    case Format::Gdtf: return "gdtf";
    case Format::Mvr: return "mvr";
    case Format::Ofl: return "ofl";
    case Format::Dxf: return "dxf";
    }
    return "unknown";
}

std::optional<Format> format_from_name(std::string_view name) noexcept {
    if (name == "gdtf") return Format::Gdtf;
    if (name == "mvr") return Format::Mvr;
    if (name == "ofl") return Format::Ofl;
    if (name == "dxf") return Format::Dxf;
    return std::nullopt;
}

std::string_view operation_name(Operation operation) noexcept {
    switch (operation) {
    case Operation::Import: return "import";
    case Operation::Export: return "export";
    }
    return "unknown";
}

Registry::Registry(bool with_builtins) {
    if (with_builtins) {
        entries_ = {
            {Format::Gdtf, "GDTF", ".gdtf", "application/zip", true, true},
            {Format::Mvr, "MVR", ".mvr", "application/zip", true, true},
            {Format::Ofl, "OFL", ".ofl", "application/json", true, true},
            {Format::Dxf, "DXF", ".dxf", "image/vnd.dxf", true, true}
        };
    }
}

bool Registry::add(FormatMetadata metadata, std::string* error) {
    if (!valid_format(metadata.format) || metadata.label.empty() ||
        metadata.mime_type.empty() ||
        !has_extension_characters(metadata.extension) ||
        lowercase(metadata.extension) != metadata.extension) {
        set_error(error, "invalid format metadata");
        return false;
    }
    for (const FormatMetadata& entry : entries_) {
        if (entry.format == metadata.format ||
            lowercase(entry.extension) == lowercase(metadata.extension)) {
            set_error(error, "duplicate format or extension");
            return false;
        }
    }
    entries_.push_back(std::move(metadata));
    std::sort(entries_.begin(), entries_.end(),
              [](const FormatMetadata& left, const FormatMetadata& right) {
                  return format_order(left.format) < format_order(right.format);
              });
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

const FormatMetadata* Registry::find(Format format) const noexcept {
    const auto found = std::find_if(
        entries_.begin(), entries_.end(),
        [format](const FormatMetadata& entry) { return entry.format == format; });
    return found == entries_.end() ? nullptr : &*found;
}

const std::vector<FormatMetadata>& Registry::all() const noexcept {
    return entries_;
}

EncodeResult encode_profile(const Profile& profile) {
    if (!valid_operation(profile.operation)) {
        return {false, {}, "invalid operation"};
    }
    std::vector<Format> formats = profile.formats;
    if (std::any_of(formats.begin(), formats.end(),
                    [](Format format) { return !valid_format(format); })) {
        return {false, {}, "invalid format"};
    }
    std::sort(formats.begin(), formats.end(),
              [](Format left, Format right) {
                  return format_order(left) < format_order(right);
              });
    formats.erase(std::unique(formats.begin(), formats.end()), formats.end());

    std::string encoded = "xchginter-profile/1\n";
    encoded += "operation=";
    encoded += operation_name(profile.operation);
    encoded += "\nformats=";
    for (std::size_t index = 0; index < formats.size(); ++index) {
        if (index != 0U) {
            encoded.push_back(',');
        }
        encoded += format_name(formats[index]);
    }
    encoded += "\nquery=";
    encoded += encode_component(profile.query);
    encoded += "\nshow_unsupported=";
    encoded += profile.show_unsupported ? "1\n" : "0\n";
    return {true, std::move(encoded), {}};
}

DecodeResult decode_profile(std::string_view encoded) {
    const auto failure = [](const char* message) {
        return DecodeResult{false, {}, message};
    };

    std::string_view remaining = encoded;
    std::string_view line;
    if (!take_line(remaining, line) || line != "xchginter-profile/1") {
        return failure("invalid profile header");
    }
    if (!take_line(remaining, line) || line.substr(0, 10) != "operation=") {
        return failure("invalid operation field");
    }

    Profile profile;
    const std::string_view operation = line.substr(10);
    if (operation == "import") {
        profile.operation = Operation::Import;
    } else if (operation == "export") {
        profile.operation = Operation::Export;
    } else {
        return failure("unknown operation");
    }

    if (!take_line(remaining, line) || line.substr(0, 8) != "formats=") {
        return failure("invalid formats field");
    }
    const std::string_view format_list = line.substr(8);
    unsigned int previous_order = 0U;
    bool has_previous = false;
    std::size_t start = 0U;
    while (start < format_list.size()) {
        const std::size_t comma = format_list.find(',', start);
        const std::size_t end =
            comma == std::string_view::npos ? format_list.size() : comma;
        const auto format = format_from_name(format_list.substr(start, end - start));
        if (!format.has_value()) {
            return failure("unknown format");
        }
        const unsigned int order = format_order(*format);
        if (has_previous && order <= previous_order) {
            return failure("formats must be unique and ordered");
        }
        profile.formats.push_back(*format);
        previous_order = order;
        has_previous = true;
        if (comma == std::string_view::npos) {
            break;
        }
        start = comma + 1U;
        if (start == format_list.size()) {
            return failure("empty format entry");
        }
    }

    if (!take_line(remaining, line) || line.substr(0, 6) != "query=") {
        return failure("invalid query field");
    }
    const auto query = decode_component(line.substr(6));
    if (!query.has_value()) {
        return failure("invalid query encoding");
    }
    profile.query = *query;

    if (!take_line(remaining, line) ||
        (line != "show_unsupported=0" && line != "show_unsupported=1") ||
        !remaining.empty()) {
        return failure("invalid visibility field or trailing data");
    }
    profile.show_unsupported = line == "show_unsupported=1";
    return {true, std::move(profile), {}};
}

InteractionModel::InteractionModel(Registry registry)
    : registry_(std::move(registry)) {}

bool InteractionModel::add_item(std::string id, std::string name, Format format,
                                std::string* error) {
    if (id.empty() || name.empty() || !valid_format(format) ||
        registry_.find(format) == nullptr) {
        set_error(error, "item requires an id, name, and registered format");
        return false;
    }
    if (std::any_of(items_.begin(), items_.end(),
                    [&id](const Item& item) { return item.id == id; })) {
        set_error(error, "duplicate item id");
        return false;
    }
    items_.push_back({std::move(id), std::move(name), format, false});
    reconcile_focus();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void InteractionModel::set_query(std::string query) {
    query_ = std::move(query);
    reconcile_focus();
}

bool InteractionModel::set_format_filter(const std::vector<Format>& formats,
                                         std::string* error) {
    if (std::any_of(formats.begin(), formats.end(),
                    [](Format format) { return !valid_format(format); })) {
        set_error(error, "invalid format filter");
        return false;
    }
    format_filter_ = formats;
    std::sort(format_filter_.begin(), format_filter_.end(),
              [](Format left, Format right) {
                  return format_order(left) < format_order(right);
              });
    format_filter_.erase(
        std::unique(format_filter_.begin(), format_filter_.end()),
        format_filter_.end());
    reconcile_focus();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool InteractionModel::set_operation(Operation operation) noexcept {
    if (!valid_operation(operation)) {
        return false;
    }
    operation_ = operation;
    reconcile_focus();
    return true;
}

void InteractionModel::set_show_unsupported(bool show) {
    show_unsupported_ = show;
    reconcile_focus();
}

Profile InteractionModel::current_profile() const {
    return {operation_, format_filter_, query_, show_unsupported_};
}

bool InteractionModel::apply_profile(const Profile& profile,
                                     std::string* error) {
    if (!valid_operation(profile.operation) ||
        std::any_of(profile.formats.begin(), profile.formats.end(),
                    [](Format format) { return !valid_format(format); })) {
        set_error(error, "invalid profile");
        return false;
    }
    operation_ = profile.operation;
    format_filter_ = profile.formats;
    std::sort(format_filter_.begin(), format_filter_.end(),
              [](Format left, Format right) {
                  return format_order(left) < format_order(right);
              });
    format_filter_.erase(
        std::unique(format_filter_.begin(), format_filter_.end()),
        format_filter_.end());
    query_ = profile.query;
    show_unsupported_ = profile.show_unsupported;
    reconcile_focus();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

std::vector<Item> InteractionModel::visible_items() const {
    std::vector<Item> result;
    for (const Item& item : items_) {
        if (is_visible(item)) {
            result.push_back(item);
        }
    }
    return result;
}

std::vector<std::string> InteractionModel::selected_ids() const {
    std::vector<std::string> result;
    for (const Item& item : items_) {
        if (item.selected) {
            result.push_back(item.id);
        }
    }
    return result;
}

BatchResult InteractionModel::select(const std::string& id, bool selected) {
    const auto found = std::find_if(
        items_.begin(), items_.end(),
        [&id](const Item& item) { return item.id == id; });
    if (found == items_.end()) {
        return {false, 0U, "unknown item id"};
    }
    const bool changed = found->selected != selected;
    found->selected = selected;
    return {true, changed ? 1U : 0U, {}};
}

BatchResult InteractionModel::select_many(const std::vector<std::string>& ids,
                                          bool selected) {
    for (const std::string& id : ids) {
        const bool exists = std::any_of(
            items_.begin(), items_.end(),
            [&id](const Item& item) { return item.id == id; });
        if (!exists) {
            return {false, 0U, "unknown item id"};
        }
    }
    std::size_t affected = 0U;
    for (const std::string& id : ids) {
        const auto found = std::find_if(
            items_.begin(), items_.end(),
            [&id](const Item& item) { return item.id == id; });
        if (found != items_.end() && found->selected != selected) {
            found->selected = selected;
            ++affected;
        }
    }
    return {true, affected, {}};
}

BatchResult InteractionModel::select_visible(bool selected) {
    std::size_t affected = 0U;
    for (Item& item : items_) {
        if (is_visible(item) && item.selected != selected) {
            item.selected = selected;
            ++affected;
        }
    }
    return {true, affected, {}};
}

std::size_t InteractionModel::clear_selection() {
    std::size_t affected = 0U;
    for (Item& item : items_) {
        if (item.selected) {
            item.selected = false;
            ++affected;
        }
    }
    return affected;
}

BatchPlan InteractionModel::plan_selected(Operation operation) const {
    BatchPlan plan;
    plan.operation = operation;
    for (const Item& item : items_) {
        if (!item.selected) {
            continue;
        }
        const FormatMetadata* metadata = registry_.find(item.format);
        const bool supported =
            metadata != nullptr &&
            (operation == Operation::Import ? metadata->import_enabled
                                            : metadata->export_enabled);
        (supported ? plan.ready_ids : plan.unsupported_ids).push_back(item.id);
    }
    return plan;
}

InputResult InteractionModel::handle(const InputEvent& event) {
    if (event.device == InputDevice::Keyboard) {
        switch (event.key) {
        case Key::A:
            if (event.control) {
                const BatchResult result = select_visible(true);
                return {true, std::to_string(result.affected) +
                                  " visible item(s) selected."};
            }
            return {};
        case Key::Escape: {
            const std::size_t count = clear_selection();
            return {true, std::to_string(count) + " item(s) deselected."};
        }
        case Key::Up:
            return {focus_step(-1), "Focus moved."};
        case Key::Down:
            return {focus_step(1), "Focus moved."};
        case Key::Space:
        case Key::Enter:
            return toggle_item(focused_id_)
                       ? InputResult{true, "Focused item selection changed."}
                       : InputResult{};
        case Key::None:
            return {};
        }
        return {};
    }

    if (event.device == InputDevice::Mouse) {
        if (event.gesture == Gesture::Tap) {
            return {focus_item(event.target_id), "Item focused."};
        }
        if (event.gesture == Gesture::DoubleTap ||
            event.gesture == Gesture::LongPress) {
            return toggle_item(event.target_id)
                       ? InputResult{true, "Item selection changed."}
                       : InputResult{};
        }
        return {};
    }

    if (event.device == InputDevice::Touch) {
        if (event.gesture == Gesture::Tap ||
            event.gesture == Gesture::DoubleTap ||
            event.gesture == Gesture::LongPress) {
            return toggle_item(event.target_id)
                       ? InputResult{true, "Item selection changed."}
                       : InputResult{};
        }
        if (event.gesture == Gesture::SwipeLeft) {
            return {focus_step(-1), "Focus moved."};
        }
        if (event.gesture == Gesture::SwipeRight) {
            return {focus_step(1), "Focus moved."};
        }
    }
    return {};
}

std::vector<AccessibilityNode> InteractionModel::accessibility_nodes() const {
    std::vector<AccessibilityNode> result;
    for (const Item& item : items_) {
        if (!is_visible(item)) {
            continue;
        }
        const FormatMetadata* metadata = registry_.find(item.format);
        const std::string format_label =
            metadata == nullptr ? std::string(format_name(item.format))
                                : metadata->label;
        const std::string extension =
            metadata == nullptr ? std::string{} : metadata->extension;
        result.push_back({
            item.id,
            item.name,
            "option",
            format_label + " " + extension,
            item.selected,
            item.id == focused_id_,
            {AccessibilityAction::Focus, AccessibilityAction::Select,
             AccessibilityAction::Deselect, AccessibilityAction::Toggle,
             AccessibilityAction::Activate, AccessibilityAction::Announce}
        });
    }
    return result;
}

InputResult InteractionModel::perform_accessibility_action(
    const std::string& id, AccessibilityAction action) {
    const auto found = std::find_if(
        items_.begin(), items_.end(),
        [&id](const Item& item) { return item.id == id; });
    if (found == items_.end() || !is_visible(*found)) {
        return {};
    }
    switch (action) {
    case AccessibilityAction::Focus:
        return {focus_item(id), "Item focused."};
    case AccessibilityAction::Select:
        select(id, true);
        return {true, "Item selected."};
    case AccessibilityAction::Deselect:
        select(id, false);
        return {true, "Item deselected."};
    case AccessibilityAction::Toggle:
    case AccessibilityAction::Activate:
        return toggle_item(id) ? InputResult{true, "Item selection changed."}
                               : InputResult{};
    case AccessibilityAction::Announce:
        return {true, found->name +
                           (found->selected ? " selected." : " not selected.")};
    }
    return {};
}

std::string InteractionModel::accessibility_summary() const {
    std::size_t selected = 0U;
    std::size_t visible = 0U;
    for (const Item& item : items_) {
        if (is_visible(item)) {
            ++visible;
            if (item.selected) {
                ++selected;
            }
        }
    }
    return std::to_string(visible) + " visible item(s), " +
           std::to_string(selected) + " selected.";
}

const std::string& InteractionModel::focused_id() const noexcept {
    return focused_id_;
}

const Registry& InteractionModel::registry() const noexcept {
    return registry_;
}

bool InteractionModel::is_visible(const Item& item) const {
    if (!format_filter_.empty() &&
        std::find(format_filter_.begin(), format_filter_.end(), item.format) ==
            format_filter_.end()) {
        return false;
    }
    const FormatMetadata* metadata = registry_.find(item.format);
    if (!show_unsupported_ && metadata != nullptr) {
        const bool supported =
            operation_ == Operation::Import ? metadata->import_enabled
                                            : metadata->export_enabled;
        if (!supported) {
            return false;
        }
    }
    if (query_.empty()) {
        return true;
    }
    if (contains_ascii_case_insensitive(item.id, query_) ||
        contains_ascii_case_insensitive(item.name, query_)) {
        return true;
    }
    return metadata != nullptr &&
           (contains_ascii_case_insensitive(metadata->label, query_) ||
            contains_ascii_case_insensitive(metadata->extension, query_) ||
            contains_ascii_case_insensitive(metadata->mime_type, query_));
}

bool InteractionModel::focus_item(const std::string& id) {
    const auto found = std::find_if(
        items_.begin(), items_.end(),
        [&id](const Item& item) { return item.id == id; });
    if (found == items_.end() || !is_visible(*found)) {
        return false;
    }
    focused_id_ = id;
    return true;
}

bool InteractionModel::focus_step(int delta) {
    const std::vector<Item> visible = visible_items();
    if (visible.empty()) {
        focused_id_.clear();
        return false;
    }
    const auto found = std::find_if(
        visible.begin(), visible.end(),
        [this](const Item& item) { return item.id == focused_id_; });
    std::size_t index = 0U;
    if (found == visible.end()) {
        index = delta < 0 ? visible.size() - 1U : 0U;
    } else {
        const std::size_t current =
            static_cast<std::size_t>(std::distance(visible.begin(), found));
        if (delta < 0) {
            index = current == 0U ? 0U : current - 1U;
        } else {
            index = current + 1U >= visible.size() ? current : current + 1U;
        }
    }
    focused_id_ = visible[index].id;
    return true;
}

bool InteractionModel::toggle_item(const std::string& id) {
    const auto found = std::find_if(
        items_.begin(), items_.end(),
        [&id](const Item& item) { return item.id == id; });
    if (found == items_.end() || !is_visible(*found)) {
        return false;
    }
    found->selected = !found->selected;
    focused_id_ = id;
    return true;
}

void InteractionModel::reconcile_focus() {
    if (!focused_id_.empty()) {
        const auto focused = std::find_if(
            items_.begin(), items_.end(),
            [this](const Item& item) {
                return item.id == focused_id_ && is_visible(item);
            });
        if (focused != items_.end()) {
            return;
        }
    }
    const std::vector<Item> visible = visible_items();
    focused_id_ = visible.empty() ? std::string{} : visible.front().id;
}

} // namespace lumen::xchginter

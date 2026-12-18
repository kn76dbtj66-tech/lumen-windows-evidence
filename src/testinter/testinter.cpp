#include "lumen/testinter/testinter.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <limits>
#include <string>
#include <system_error>

namespace lumen::testinter {
namespace {

constexpr std::size_t kMaxProfileBytes = 1'048'576;
constexpr std::size_t kMaxProfileItems = 4096;

bool valid_kind(ResultKind kind) {
    return kind == ResultKind::Test || kind == ResultKind::Benchmark ||
           kind == ResultKind::Security || kind == ResultKind::Interaction;
}

bool valid_status(Status status) {
    return status == Status::Pass || status == Status::Fail ||
           status == Status::Skip || status == Status::Error;
}

std::string folded(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const unsigned char character : value) {
        result.push_back(static_cast<char>(std::tolower(character)));
    }
    return result;
}

bool includes_text(std::string_view value, std::string_view query) {
    return folded(value).find(folded(query)) != std::string::npos;
}

std::optional<std::size_t> index_of(
    std::span<const std::string> values, std::string_view target) {
    for (std::size_t index = 0; index < values.size(); ++index) {
        if (values[index] == target) {
            return index;
        }
    }
    return std::nullopt;
}

int kind_code(ResultKind kind) {
    switch (kind) {
        case ResultKind::Test: return 0;
        case ResultKind::Benchmark: return 1;
        case ResultKind::Security: return 2;
        case ResultKind::Interaction: return 3;
    }
    return -2;
}

int status_code(Status status) {
    switch (status) {
        case Status::Pass: return 0;
        case Status::Fail: return 1;
        case Status::Skip: return 2;
        case Status::Error: return 3;
    }
    return -2;
}

bool append_string(std::string& output, std::string_view value) {
    output += std::to_string(value.size());
    output.push_back('\n');
    output.append(value);
    output.push_back('\n');
    return output.size() <= kMaxProfileBytes;
}

void append_integer(std::string& output, std::int64_t value) {
    output += std::to_string(value);
    output.push_back('\n');
}

bool read_line(std::string_view input, std::size_t& position,
               std::string_view& line) {
    const auto end = input.find('\n', position);
    if (end == std::string_view::npos) {
        return false;
    }
    line = input.substr(position, end - position);
    position = end + 1;
    return true;
}

template <typename Integer>
bool parse_integer(std::string_view text, Integer& value) {
    if (text.empty()) {
        return false;
    }
    const auto parsed = std::from_chars(
        text.data(), text.data() + text.size(), value);
    return parsed.ec == std::errc{} &&
           parsed.ptr == text.data() + text.size();
}

bool read_string(std::string_view input, std::size_t& position,
                 std::string& value) {
    std::string_view length_text;
    std::uint64_t length = 0;
    if (!read_line(input, position, length_text) ||
        !parse_integer(length_text, length) ||
        length > input.size() - position ||
        position + static_cast<std::size_t>(length) >= input.size()) {
        return false;
    }
    const auto count = static_cast<std::size_t>(length);
    if (input[position + count] != '\n') {
        return false;
    }
    value.assign(input.substr(position, count));
    position += count + 1;
    return true;
}

}  // namespace

bool ResultRegistry::upsert(Result result) {
    if (result.id.empty() || result.name.empty() ||
        !valid_kind(result.kind) || !valid_status(result.status) ||
        (result.duration_ms &&
         (!std::isfinite(*result.duration_ms) || *result.duration_ms < 0.0))) {
        return false;
    }
    if (std::any_of(result.tags.begin(), result.tags.end(),
                    [](const std::string& tag) { return tag.empty(); })) {
        return false;
    }
    std::sort(result.tags.begin(), result.tags.end());
    result.tags.erase(
        std::unique(result.tags.begin(), result.tags.end()), result.tags.end());
    results_.insert_or_assign(result.id, std::move(result));
    return true;
}

bool ResultRegistry::erase(std::string_view id) {
    return results_.erase(std::string(id)) != 0;
}

const Result* ResultRegistry::find(std::string_view id) const {
    const auto found = results_.find(id);
    return found == results_.end() ? nullptr : &found->second;
}

std::vector<Result> ResultRegistry::all() const {
    std::vector<Result> results;
    results.reserve(results_.size());
    for (const auto& [id, result] : results_) {
        static_cast<void>(id);
        results.push_back(result);
    }
    return results;
}

std::vector<Result> ResultRegistry::search(const Filter& filter) const {
    std::vector<Result> matches;
    for (const auto& [id, result] : results_) {
        const bool text_match =
            filter.query.empty() || includes_text(id, filter.query) ||
            includes_text(result.name, filter.query) ||
            includes_text(result.suite, filter.query) ||
            std::any_of(result.tags.begin(), result.tags.end(),
                        [&filter](const std::string& tag) {
                            return includes_text(tag, filter.query);
                        });
        if (text_match && (!filter.kind || result.kind == *filter.kind) &&
            (!filter.status || result.status == *filter.status)) {
            matches.push_back(result);
        }
    }
    return matches;
}

std::size_t ResultRegistry::size() const {
    return results_.size();
}

std::size_t ResultRegistry::batch_set_status(
    std::span<const std::string> ids, Status status) {
    if (!valid_status(status)) {
        return 0;
    }
    std::set<std::string, std::less<>> visited;
    std::size_t changed = 0;
    for (const auto& id : ids) {
        if (!visited.insert(id).second) {
            continue;
        }
        const auto found = results_.find(id);
        if (found != results_.end()) {
            found->second.status = status;
            ++changed;
        }
    }
    (void)changed;
    return visited.size();
}

std::size_t ResultRegistry::batch_add_tag(
    std::span<const std::string> ids, std::string tag) {
    if (tag.empty()) {
        return 0;
    }
    std::set<std::string, std::less<>> visited;
    std::size_t changed = 0;
    for (const auto& id : ids) {
        if (!visited.insert(id).second) {
            continue;
        }
        const auto found = results_.find(id);
        if (found == results_.end()) {
            continue;
        }
        auto& tags = found->second.tags;
        const auto position = std::lower_bound(tags.begin(), tags.end(), tag);
        if (position == tags.end() || *position != tag) {
            tags.insert(position, tag);
            ++changed;
        }
    }
    return changed;
}

void SelectionModel::select_only(std::string_view id) {
    selected_.clear();
    anchor_.assign(id);
    if (!id.empty()) {
        selected_.insert(anchor_);
    } else {
        anchor_.clear();
    }
}

void SelectionModel::toggle(std::string_view id) {
    if (id.empty()) {
        return;
    }
    const auto found = selected_.find(id);
    if (found == selected_.end()) {
        selected_.insert(std::string(id));
        if (anchor_.empty()) {
            anchor_.assign(id);
        }
    } else {
        selected_.erase(found);
        if (anchor_ == id) {
            anchor_.clear();
        }
    }
}

void SelectionModel::select_range(
    std::string_view anchor, std::string_view target,
    std::span<const std::string> visible_ids) {
    const auto first = index_of(visible_ids, anchor);
    const auto last = index_of(visible_ids, target);
    if (!last) {
        return;
    }
    if (!first) {
        select_only(target);
        return;
    }
    selected_.clear();
    const auto low = std::min(*first, *last);
    const auto high = std::max(*first, *last);
    for (std::size_t index = low; index <= high; ++index) {
        selected_.insert(visible_ids[index]);
    }
    anchor_.assign(anchor);
}

void SelectionModel::clear() {
    selected_.clear();
    anchor_.clear();
}

bool SelectionModel::contains(std::string_view id) const {
    return selected_.contains(id);
}

bool SelectionModel::empty() const {
    return selected_.empty();
}

std::string_view SelectionModel::anchor() const {
    return anchor_;
}

std::vector<std::string> SelectionModel::selected() const {
    return {selected_.begin(), selected_.end()};
}

void AccessibilityHooks::focus(std::string target) {
    events_.push_back({A11yAction::Focus, std::move(target), {}});
}

void AccessibilityHooks::announce(std::string message) {
    events_.push_back({A11yAction::Announce, {}, std::move(message)});
}

void AccessibilityHooks::state_changed(
    std::string target, std::string message) {
    events_.push_back(
        {A11yAction::StateChanged, std::move(target), std::move(message)});
}

const std::vector<A11yEvent>& AccessibilityHooks::events() const {
    return events_;
}

void AccessibilityHooks::clear() {
    events_.clear();
}

InputOutcome InputModel::handle(
    const InputEvent& event, std::span<const std::string> visible_ids,
    SelectionModel& selection, AccessibilityHooks* accessibility) {
    auto finish = [this](InputCommand command, std::string target = {}) {
        return InputOutcome{command, focused_id_, std::move(target)};
    };
    auto set_focus = [this, accessibility](std::string_view target) {
        if (focused_id_ == target) {
            return false;
        }
        focused_id_.assign(target);
        if (accessibility != nullptr) {
            accessibility->focus(focused_id_);
        }
        return true;
    };
    auto selection_changed = [this, accessibility]() {
        if (accessibility != nullptr) {
            accessibility->state_changed(focused_id_, "selection changed");
        }
    };
    auto activate = [this, accessibility](std::string target) {
        if (accessibility != nullptr) {
            accessibility->announce("activated " + target);
        }
        return InputOutcome{InputCommand::Activate, focused_id_,
                            std::move(target)};
    };

    if (event.device == InputDevice::Keyboard) {
        switch (event.key) {
            case Key::Search:
                search_active_ = true;
                if (accessibility != nullptr) {
                    accessibility->announce("search started");
                }
                return finish(InputCommand::SearchStarted);
            case Key::Escape:
                if (!selection.empty()) {
                    selection.clear();
                    selection_changed();
                    return finish(InputCommand::SelectionChanged);
                }
                if (search_active_) {
                    search_active_ = false;
                    if (accessibility != nullptr) {
                        accessibility->announce("search cleared");
                    }
                    return finish(InputCommand::SearchCleared);
                }
                return finish(InputCommand::None);
            case Key::Tab:
            case Key::ArrowUp:
            case Key::ArrowDown: {
                if (visible_ids.empty()) {
                    return finish(InputCommand::None);
                }
                const bool backwards =
                    (event.key == Key::Tab && event.shift) ||
                    event.key == Key::ArrowUp;
                const auto current = index_of(visible_ids, focused_id_);
                std::size_t next = 0;
                if (current) {
                    next = backwards
                        ? (*current + visible_ids.size() - 1) % visible_ids.size()
                        : (*current + 1) % visible_ids.size();
                } else if (backwards) {
                    next = visible_ids.size() - 1;
                }
                const bool changed = set_focus(visible_ids[next]);
                return finish(changed ? InputCommand::FocusChanged
                                      : InputCommand::None,
                              focused_id_);
            }
            case Key::Enter:
                if (!focused_id_.empty()) {
                    return activate(focused_id_);
                }
                return finish(InputCommand::None);
            case Key::Space:
                if (focused_id_.empty()) {
                    return finish(InputCommand::None);
                }
                if (event.shift && !selection.anchor().empty()) {
                    selection.select_range(
                        selection.anchor(), focused_id_, visible_ids);
                } else {
                    selection.toggle(focused_id_);
                }
                selection_changed();
                return finish(InputCommand::SelectionChanged, focused_id_);
            case Key::None:
                return finish(InputCommand::None);
        }
    } else if (event.device == InputDevice::Mouse) {
        if (!index_of(visible_ids, event.target)) {
            return finish(InputCommand::None);
        }
        set_focus(event.target);
        if (event.pointer == PointerAction::DoubleClick) {
            return activate(event.target);
        }
        if (event.pointer == PointerAction::ContextMenu) {
            return finish(InputCommand::ContextMenu, event.target);
        }
        if (event.pointer != PointerAction::Click) {
            return finish(InputCommand::None);
        }
        if (event.shift) {
            const auto anchor = selection.anchor().empty()
                ? std::string_view(event.target)
                : selection.anchor();
            selection.select_range(anchor, event.target, visible_ids);
        } else if (event.control) {
            selection.toggle(event.target);
        } else {
            selection.select_only(event.target);
        }
        selection_changed();
        return finish(InputCommand::SelectionChanged, event.target);
    } else if (event.device == InputDevice::Touch) {
        if (!index_of(visible_ids, event.target)) {
            return finish(InputCommand::None);
        }
        set_focus(event.target);
        if (event.touch == TouchAction::DoubleTap) {
            return activate(event.target);
        }
        if (event.touch == TouchAction::Tap) {
            selection.select_only(event.target);
        } else if (event.touch == TouchAction::LongPress) {
            selection.toggle(event.target);
        } else {
            return finish(InputCommand::None);
        }
        selection_changed();
        return finish(InputCommand::SelectionChanged, event.target);
    }
    return finish(InputCommand::None);
}

std::string_view InputModel::focused_id() const {
    return focused_id_;
}

bool InputModel::search_active() const {
    return search_active_;
}

std::string encode_profile(const Profile& profile) {
    const int kind = profile.kind ? kind_code(*profile.kind) : -1;
    const int status = profile.status ? status_code(*profile.status) : -1;
    if (kind == -2 || status == -2) {
        return {};
    }

    auto selected = profile.selected_ids;
    selected.erase(
        std::remove(selected.begin(), selected.end(), std::string{}),
        selected.end());
    std::sort(selected.begin(), selected.end());
    selected.erase(std::unique(selected.begin(), selected.end()),
                   selected.end());
    if (selected.size() > kMaxProfileItems) {
        return {};
    }

    std::string output{"LTP1\n"};
    if (!append_string(output, profile.query)) {
        return {};
    }
    append_integer(output, kind);
    append_integer(output, status);
    if (!append_string(output, profile.focused_id)) {
        return {};
    }
    append_integer(output, static_cast<std::int64_t>(selected.size()));
    for (const auto& id : selected) {
        if (!append_string(output, id)) {
            return {};
        }
    }
    return output.size() <= kMaxProfileBytes ? output : std::string{};
}

std::optional<Profile> decode_profile(std::string_view encoded) {
    if (encoded.size() > kMaxProfileBytes ||
        !encoded.starts_with("LTP1\n")) {
        return std::nullopt;
    }
    std::size_t position = 5;
    Profile profile;
    if (!read_string(encoded, position, profile.query)) {
        return std::nullopt;
    }

    std::string_view line;
    int kind = -1;
    int status = -1;
    if (!read_line(encoded, position, line) ||
        !parse_integer(line, kind) || kind < -1 || kind > 3 ||
        !read_line(encoded, position, line) ||
        !parse_integer(line, status) || status < -1 || status > 3) {
        return std::nullopt;
    }
    if (kind >= 0) {
        profile.kind = static_cast<ResultKind>(kind);
    }
    if (status >= 0) {
        profile.status = static_cast<Status>(status);
    }

    std::int64_t count = 0;
    if (!read_string(encoded, position, profile.focused_id) ||
        !read_line(encoded, position, line) ||
        !parse_integer(line, count) || count < 0 ||
        static_cast<std::uint64_t>(count) > kMaxProfileItems) {
        return std::nullopt;
    }
    profile.selected_ids.reserve(static_cast<std::size_t>(count));
    for (std::int64_t index = 0; index < count; ++index) {
        std::string id;
        if (!read_string(encoded, position, id) || id.empty() ||
            (!profile.selected_ids.empty() &&
             profile.selected_ids.back() >= id)) {
            return std::nullopt;
        }
        profile.selected_ids.push_back(std::move(id));
    }
    if (position != encoded.size()) {
        return std::nullopt;
    }
    return profile;
}

}  // namespace lumen::testinter

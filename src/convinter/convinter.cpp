#include "lumen/convinter/convinter.hpp"

#include <iterator>
#include <algorithm>
#include <charconv>
#include <cctype>
#include <system_error>
#include <utility>

namespace lumen::convinter {
namespace {

std::string lowercase(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (char ch : value) {
        result.push_back(
            static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return result;
}

} // namespace

std::string role_name(Role role) {
    switch (role) {
    case Role::system: return "system";
    case Role::user: return "user";
    case Role::assistant: return "assistant";
    case Role::tool: return "tool";
    }
    return "unknown";
}

Id Store::create_conversation(std::string title) {
    const Id id = next_id_++;
    conversations_.emplace(id, Conversation{id, std::move(title), false, {}});
    return id;
}

bool Store::rename_conversation(Id id, std::string title) {
    const auto found = conversations_.find(id);
    if (found == conversations_.end()) {
        return false;
    }
    found->second.title = std::move(title);
    return true;
}

bool Store::archive_conversation(Id id, bool archived) {
    const auto found = conversations_.find(id);
    if (found == conversations_.end()) {
        return false;
    }
    if (found->second.archived != archived) {
        found->second.archived = archived;
        emit({AccessibilityKind::state_changed, id, "Conversation state changed"});
    }
    return true;
}

bool Store::erase_conversation(Id id) {
    const auto found = conversations_.find(id);
    if (found == conversations_.end()) {
        return false;
    }

    const std::set<Id> removed(found->second.message_ids.begin(),
                               found->second.message_ids.end());
    std::set<Id> remaining;
    for (Id selected_id : selected_) {
        if (!removed.contains(selected_id)) {
            remaining.insert(selected_id);
        }
    }
    set_selection(std::vector<Id>(remaining.begin(), remaining.end()));

    const std::vector<Id> ids = found->second.message_ids;
    for (Id message_id : ids) {
        erase_one(message_id);
    }
    conversations_.erase(id);
    return true;
}

Id Store::add_message(Id conversation_id, Role role, std::string text,
                      std::int64_t timestamp_ms) {
    const auto found = conversations_.find(conversation_id);
    if (found == conversations_.end()) {
        return 0;
    }

    const Id id = next_id_++;
    messages_.emplace(id, Message{id, conversation_id, role, std::move(text),
                                  timestamp_ms, false, false});
    found->second.message_ids.push_back(id);
    emit({AccessibilityKind::message_added, id, "Message added"});
    return id;
}

bool Store::erase_message(Id id) {
    return erase_one(id);
}

const Conversation* Store::conversation(Id id) const {
    const auto found = conversations_.find(id);
    return found == conversations_.end() ? nullptr : &found->second;
}

const Message* Store::message(Id id) const {
    const auto found = messages_.find(id);
    return found == messages_.end() ? nullptr : &found->second;
}

std::vector<Id> Store::conversation_ids(bool include_archived) const {
    std::vector<Id> result;
    for (const auto& [id, item] : conversations_) {
        if (include_archived || !item.archived) {
            result.push_back(id);
        }
    }
    return result;
}

std::vector<Id> Store::message_ids() const {
    std::vector<Id> result;
    result.reserve(messages_.size());
    for (const auto& [id, item] : messages_) {
        static_cast<void>(item);
        result.push_back(id);
    }
    return result;
}

std::vector<Id> Store::search(const SearchFilter& filter) const {
    const std::string needle = lowercase(filter.query);
    std::vector<Id> result;
    for (const auto& [id, item] : messages_) {
        const auto parent = conversations_.find(item.conversation_id);
        if (parent == conversations_.end()) {
            continue;
        }
        if (!filter.include_archived &&
            (item.archived || parent->second.archived)) {
            continue;
        }
        if (filter.conversation_id &&
            item.conversation_id != *filter.conversation_id) {
            continue;
        }
        if (filter.role && item.role != *filter.role) {
            continue;
        }
        if (!needle.empty() && lowercase(item.text).find(needle) ==
                                   std::string::npos) {
            continue;
        }
        result.push_back(id);
    }
    return result;
}

void Store::set_selection(const std::vector<Id>& ids) {
    std::set<Id> next;
    for (Id id : ids) {
        if (messages_.contains(id)) {
            next.insert(id);
        }
    }
    if (next == selected_) {
        return;
    }
    selected_ = std::move(next);
    emit({AccessibilityKind::selection_changed, std::nullopt,
          "Selection changed"});
}

std::vector<Id> Store::selected_ids() const {
    return {selected_.begin(), selected_.end()};
}

std::size_t Store::batch_pin(bool pinned) {
    std::size_t changed = 0;
    for (Id id : selected_) {
        Message& item = messages_.at(id);
        if (item.pinned != pinned) {
            item.pinned = pinned;
            ++changed;
            emit({AccessibilityKind::state_changed, id, "Message pin state changed"});
        }
    }
    return changed;
}

std::size_t Store::batch_archive(bool archived) {
    std::size_t changed = 0;
    for (Id id : selected_) {
        Message& item = messages_.at(id);
        if (item.archived != archived) {
            item.archived = archived;
            ++changed;
            emit({AccessibilityKind::state_changed, id, "Message state changed"});
        }
    }
    return changed;
}

std::size_t Store::batch_delete() {
    const std::vector<Id> ids = selected_ids();
    set_selection({});
    std::size_t deleted = 0;
    for (Id id : ids) {
        if (erase_one(id)) {
            ++deleted;
        }
    }
    return deleted;
}

void Store::set_view(const std::vector<Id>& ordered_message_ids) {
    has_view_ = true;
    visible_.clear();
    std::set<Id> seen;
    for (Id id : ordered_message_ids) {
        if (messages_.contains(id) && seen.insert(id).second) {
            visible_.push_back(id);
        }
    }
    if (focused_ && !visible_index(*focused_)) {
        set_focus(std::nullopt);
    }
}

InputResult Store::handle_input(const InputEvent& event) {
    bool handled = false;
    bool activated = false;

    if (event.device == InputDevice::keyboard) {
        if (event.control && event.key == Key::a) {
            set_selection(visible_);
            if (!visible_.empty()) {
                anchor_ = visible_.front();
            }
            handled = true;
        } else if (event.key == Key::escape) {
            set_selection({});
            handled = true;
        } else if (event.key == Key::space && focused_) {
            toggle_selection(*focused_);
            handled = true;
        } else if (event.key == Key::enter && focused_) {
            emit({AccessibilityKind::activation_requested, focused_,
                  "Message activation requested"});
            activated = true;
            handled = true;
        } else if (event.key == Key::up || event.key == Key::down ||
                   event.key == Key::home || event.key == Key::end) {
            if (!visible_.empty()) {
                const auto current = focused_
                                         ? visible_index(*focused_)
                                         : std::optional<std::size_t>{};
                std::size_t index = 0;
                if (event.key == Key::home) {
                    index = 0;
                } else if (event.key == Key::end) {
                    index = visible_.size() - 1;
                } else if (!current) {
                    index = event.key == Key::up ? visible_.size() - 1 : 0;
                } else if (event.key == Key::up) {
                    if (*current > 0) {
                        index = *current - 1;
                    } else {
                        index = profile_.wrap_navigation ? visible_.size() - 1 : 0;
                    }
                } else if (*current + 1 < visible_.size()) {
                    index = *current + 1;
                } else {
                    index = profile_.wrap_navigation ? 0 : visible_.size() - 1;
                }

                const Id target = visible_[index];
                if (event.shift && profile_.range_select_on_shift) {
                    select_range(target, event.control);
                } else {
                    set_focus(target);
                    anchor_ = target;
                }
                handled = true;
            }
        }
    } else if (event.pointer == PointerAction::press &&
               visible_index(event.target)) {
        set_focus(event.target);
        if (event.device == InputDevice::touch) {
            if (profile_.touch_tap_toggles) {
                toggle_selection(event.target);
            } else {
                anchor_ = event.target;
                set_selection({event.target});
            }
            handled = true;
        } else if (event.shift && profile_.range_select_on_shift) {
            select_range(event.target, event.control);
            handled = true;
        } else if (event.control && profile_.toggle_select_on_control) {
            toggle_selection(event.target);
            handled = true;
        } else {
            anchor_ = event.target;
            set_selection({event.target});
            handled = true;
        }
    }

    return {handled, activated, focused_, selected_ids()};
}

std::optional<Id> Store::focused_id() const {
    return focused_;
}

std::vector<AccessibleMessage> Store::accessible_messages() const {
    std::vector<Id> ids;
    if (has_view_) {
        ids = visible_;
    } else {
        ids = message_ids();
    }

    std::vector<AccessibleMessage> result;
    result.reserve(ids.size());
    for (std::size_t index = 0; index < ids.size(); ++index) {
        const Message* item = message(ids[index]);
        if (item == nullptr) {
            continue;
        }
        result.push_back({item->id,
                          role_name(item->role),
                          role_name(item->role) + ": " + item->text,
                          selected_.contains(item->id),
                          focused_ == item->id,
                          item->pinned,
                          item->archived,
                          index + 1,
                          ids.size()});
    }
    return result;
}

void Store::set_accessibility_hooks(AccessibilityHooks hooks) {
    hooks_ = std::move(hooks);
}

void Store::set_profile(InteractionProfile profile) {
    profile_ = std::move(profile);
}

const InteractionProfile& Store::profile() const {
    return profile_;
}

void Store::emit(AccessibilityEvent event) {
    if (hooks_.announce) {
        hooks_.announce(event);
    }
}

void Store::set_focus(std::optional<Id> id) {
    if (id && !messages_.contains(*id)) {
        id.reset();
    }
    if (focused_ == id) {
        return;
    }
    focused_ = id;
    const std::string message_text =
        profile_.announce_focus && id ? "Focused message" : std::string{};
    emit({AccessibilityKind::focus_changed, id, message_text});
}

void Store::toggle_selection(Id id) {
    if (!messages_.contains(id)) {
        return;
    }
    std::set<Id> next = selected_;
    if (next.contains(id)) {
        next.erase(id);
    } else {
        next.insert(id);
    }
    anchor_ = id;
    set_selection(std::vector<Id>(next.begin(), next.end()));
}

void Store::select_range(Id target, bool additive) {
    const auto target_index = visible_index(target);
    if (!target_index) {
        return;
    }

    const auto anchor_index = anchor_ ? visible_index(*anchor_) : std::nullopt;
    if (!anchor_index) {
        anchor_ = target;
        set_focus(target);
        set_selection({target});
        return;
    }

    const std::size_t first = std::min(*anchor_index, *target_index);
    const std::size_t last = std::max(*anchor_index, *target_index);
    std::set<Id> next = additive ? selected_ : std::set<Id>{};
    for (std::size_t index = first; index <= last; ++index) {
        next.insert(visible_[index]);
    }
    set_focus(target);
    set_selection(std::vector<Id>(next.begin(), next.end()));
}

bool Store::erase_one(Id id) {
    const auto found = messages_.find(id);
    if (found == messages_.end()) {
        return false;
    }

    const Id conversation_id = found->second.conversation_id;
    const bool was_selected = selected_.erase(id) != 0;
    if (focused_ == id) {
        set_focus(std::nullopt);
    }
    if (anchor_ == id) {
        anchor_.reset();
    }
    visible_.erase(std::remove(visible_.begin(), visible_.end(), id),
                   visible_.end());

    const auto parent = conversations_.find(conversation_id);
    if (parent != conversations_.end()) {
        auto& ids = parent->second.message_ids;
        ids.erase(std::remove(ids.begin(), ids.end(), id), ids.end());
    }
    messages_.erase(found);

    emit({AccessibilityKind::message_deleted, id, "Message deleted"});
    if (was_selected) {
        emit({AccessibilityKind::selection_changed, std::nullopt,
              "Selection changed"});
    }
    return true;
}

std::optional<std::size_t> Store::visible_index(Id id) const {
    const auto found = std::find(visible_.begin(), visible_.end(), id);
    if (found == visible_.end()) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(std::distance(visible_.begin(), found));
}

std::string encode_profile(const InteractionProfile& profile) {
    std::string flags;
    flags.reserve(5);
    flags.push_back(profile.wrap_navigation ? '1' : '0');
    flags.push_back(profile.range_select_on_shift ? '1' : '0');
    flags.push_back(profile.toggle_select_on_control ? '1' : '0');
    flags.push_back(profile.touch_tap_toggles ? '1' : '0');
    flags.push_back(profile.announce_focus ? '1' : '0');

    return "LCP1\n" + std::to_string(profile.name.size()) + "\n" +
           profile.name + "\n" + flags + "\n";
}

std::optional<InteractionProfile> decode_profile(std::string_view encoded) {
    constexpr std::string_view prefix = "LCP1\n";
    if (!encoded.starts_with(prefix)) {
        return std::nullopt;
    }

    const std::size_t length_start = prefix.size();
    const std::size_t length_end = encoded.find('\n', length_start);
    if (length_end == std::string_view::npos) {
        return std::nullopt;
    }

    const std::string_view length_text =
        encoded.substr(length_start, length_end - length_start);
    std::size_t name_length = 0;
    const auto parsed = std::from_chars(length_text.data(),
                                        length_text.data() + length_text.size(),
                                        name_length);
    if (length_text.empty() || parsed.ec != std::errc{} ||
        parsed.ptr != length_text.data() + length_text.size()) {
        return std::nullopt;
    }

    std::size_t offset = length_end + 1;
    if (name_length > encoded.size() - offset) {
        return std::nullopt;
    }
    const std::string name(encoded.substr(offset, name_length));
    offset += name_length;
    if (offset >= encoded.size() || encoded[offset] != '\n') {
        return std::nullopt;
    }

    const std::size_t flags_start = offset + 1;
    if (encoded.size() != flags_start + 6 || encoded.back() != '\n') {
        return std::nullopt;
    }

    const std::string_view flags = encoded.substr(flags_start, 5);
    for (char flag : flags) {
        if (flag != '0' && flag != '1') {
            return std::nullopt;
        }
    }

    InteractionProfile profile;
    profile.name = name;
    profile.wrap_navigation = flags[0] == '1';
    profile.range_select_on_shift = flags[1] == '1';
    profile.toggle_select_on_control = flags[2] == '1';
    profile.touch_tap_toggles = flags[3] == '1';
    profile.announce_focus = flags[4] == '1';
    return profile;
}

} // namespace lumen::convinter

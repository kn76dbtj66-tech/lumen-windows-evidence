#include "lumen/a11yinter/a11yinter.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <string>
#include <system_error>

namespace lumen::a11yinter {
namespace {

std::string lowerAscii(std::string_view value)
{
    std::string result;
    result.reserve(value.size());
    for (unsigned char ch : value) {
        result.push_back(ch >= 'A' && ch <= 'Z'
                             ? static_cast<char>(ch - 'A' + 'a')
                             : static_cast<char>(ch));
    }
    return result;
}

bool contains(std::string_view value, std::string_view query)
{
    return lowerAscii(value).find(query) != std::string::npos;
}

bool matches(const Interaction& item, const SearchFilter& filter)
{
    if (filter.enabled && item.enabled != *filter.enabled)
        return false;

    if (!filter.locale.empty() && !item.locale.empty() &&
        lowerAscii(item.locale) != lowerAscii(filter.locale))
        return false;

    if (filter.query.empty())
        return true;

    const std::string query = lowerAscii(filter.query);
    return contains(item.id, query) || contains(item.label, query) ||
           contains(item.help, query) || contains(item.onboarding, query) ||
           contains(item.role, query) ||
           contains(item.accessibleName, query) ||
           contains(item.accessibleHint, query);
}

bool safeByte(unsigned char ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
           (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' ||
           ch == '.';
}

std::string escape(std::string_view value)
{
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (unsigned char ch : value) {
        if (safeByte(ch)) {
            result.push_back(static_cast<char>(ch));
        } else {
            result.push_back('%');
            result.push_back(hex[ch >> 4]);
            result.push_back(hex[ch & 0x0F]);
        }
    }
    return result;
}

int hexValue(char ch)
{
    if (ch >= '0' && ch <= '9')
        return ch - '0';
    if (ch >= 'A' && ch <= 'F')
        return ch - 'A' + 10;
    if (ch >= 'a' && ch <= 'f')
        return ch - 'a' + 10;
    return -1;
}

std::optional<std::string> unescape(std::string_view value)
{
    std::string result;
    for (std::size_t i = 0; i < value.size(); ++i) {
        const unsigned char ch = static_cast<unsigned char>(value[i]);
        if (ch == '%') {
            if (i + 2 >= value.size())
                return std::nullopt;
            const int high = hexValue(value[i + 1]);
            const int low = hexValue(value[i + 2]);
            if (high < 0 || low < 0)
                return std::nullopt;
            const char decoded = static_cast<char>((high << 4) | low);
            if (decoded == '\0')
                return std::nullopt;
            result.push_back(decoded);
            i += 2;
        } else if (safeByte(ch)) {
            result.push_back(static_cast<char>(ch));
        } else {
            return std::nullopt;
        }
    }
    return result;
}

bool parseBool(std::string_view value, bool& output)
{
    if (value == "0") {
        output = false;
        return true;
    }
    if (value == "1") {
        output = true;
        return true;
    }
    return false;
}

} // namespace

std::string encodeProfile(const Profile& profile)
{
    if (profile.locale.empty() || profile.touchTargetScale < 50 ||
        profile.touchTargetScale > 300)
        return {};

    std::vector<std::string> completed = profile.completedOnboarding;
    if (std::any_of(completed.begin(), completed.end(),
                    [](const std::string& id) { return id.empty(); }))
        return {};
    std::sort(completed.begin(), completed.end());
    completed.erase(std::unique(completed.begin(), completed.end()),
                    completed.end());

    std::string result =
        "LUMEN-A11Y-1\nlocale=" + escape(profile.locale) +
        "\nscreen_reader=" + (profile.screenReader ? "1" : "0") +
        "\nhigh_contrast=" + (profile.highContrast ? "1" : "0") +
        "\nreduced_motion=" + (profile.reducedMotion ? "1" : "0") +
        "\ntouch_scale=" + std::to_string(profile.touchTargetScale) + "\n";
    for (const auto& id : completed)
        result += "completed=" + escape(id) + "\n";
    return result;
}

std::optional<Profile> decodeProfile(std::string_view encoded)
{
    const auto headerEnd = encoded.find('\n');
    if (headerEnd == std::string_view::npos ||
        encoded.substr(0, headerEnd) != "LUMEN-A11Y-1")
        return std::nullopt;

    Profile profile;
    bool haveLocale = false;
    bool haveScreenReader = false;
    bool haveHighContrast = false;
    bool haveReducedMotion = false;
    bool haveTouchScale = false;
    std::size_t pos = headerEnd + 1;

    while (pos < encoded.size()) {
        const auto end = encoded.find('\n', pos);
        const auto line = encoded.substr(
            pos, end == std::string_view::npos ? encoded.size() - pos
                                                : end - pos);
        if (line.empty())
            return std::nullopt;

        const auto equal = line.find('=');
        if (equal == std::string_view::npos)
            return std::nullopt;
        const auto key = line.substr(0, equal);
        const auto value = line.substr(equal + 1);

        if (key == "locale") {
            if (haveLocale)
                return std::nullopt;
            const auto decoded = unescape(value);
            if (!decoded || decoded->empty())
                return std::nullopt;
            profile.locale = *decoded;
            haveLocale = true;
        } else if (key == "screen_reader") {
            if (haveScreenReader ||
                !parseBool(value, profile.screenReader))
                return std::nullopt;
            haveScreenReader = true;
        } else if (key == "high_contrast") {
            if (haveHighContrast ||
                !parseBool(value, profile.highContrast))
                return std::nullopt;
            haveHighContrast = true;
        } else if (key == "reduced_motion") {
            if (haveReducedMotion ||
                !parseBool(value, profile.reducedMotion))
                return std::nullopt;
            haveReducedMotion = true;
        } else if (key == "touch_scale") {
            if (haveTouchScale)
                return std::nullopt;
            int scale = 0;
            const auto parsed =
                std::from_chars(value.data(), value.data() + value.size(),
                                scale);
            if (parsed.ec != std::errc{} ||
                parsed.ptr != value.data() + value.size() ||
                scale < 50 || scale > 300)
                return std::nullopt;
            profile.touchTargetScale = scale;
            haveTouchScale = true;
        } else if (key == "completed") {
            const auto decoded = unescape(value);
            if (!decoded || decoded->empty())
                return std::nullopt;
            profile.completedOnboarding.push_back(*decoded);
        } else {
            return std::nullopt;
        }

        if (end == std::string_view::npos)
            break;
        pos = end + 1;
    }

    if (!haveLocale || !haveScreenReader || !haveHighContrast ||
        !haveReducedMotion || !haveTouchScale)
        return std::nullopt;

    std::sort(profile.completedOnboarding.begin(),
              profile.completedOnboarding.end());
    profile.completedOnboarding.erase(
        std::unique(profile.completedOnboarding.begin(),
                    profile.completedOnboarding.end()),
        profile.completedOnboarding.end());
    return profile;
}

bool Registry::add(const Interaction& interaction)
{
    if (interaction.id.empty() || interaction.label.empty() ||
        interaction.role.empty())
        return false;
    return items_.emplace(interaction.id, interaction).second;
}

bool Registry::remove(std::string_view id)
{
    const auto it = items_.find(id);
    if (it == items_.end())
        return false;
    if (focused_ == it->first)
        focused_.clear();
    selected_.erase(it->first);
    items_.erase(it);
    return true;
}

const Interaction* Registry::get(std::string_view id) const
{
    const auto it = items_.find(id);
    return it == items_.end() ? nullptr : &it->second;
}

std::vector<Interaction> Registry::search(const SearchFilter& filter) const
{
    std::vector<Interaction> result;
    for (const auto& [id, item] : items_) {
        (void)id;
        if (matches(item, filter))
            result.push_back(item);
    }
    return result;
}

bool Registry::select(std::string_view id, bool selected)
{
    const auto it = items_.find(id);
    if (it == items_.end() || (selected && !it->second.enabled))
        return false;

    const bool changed = selected ? selected_.insert(it->first).second
                                  : selected_.erase(it->first) != 0;
    if (changed) {
        const auto& item = it->second;
        emit(AccessibilityEvent::Kind::SelectionChanged, item,
             selected ? "selected" : "cleared");
    }
    return true;
}

bool Registry::toggleSelection(std::string_view id)
{
    const auto it = items_.find(id);
    if (it == items_.end() ||
        (!selected_.contains(it->first) && !it->second.enabled))
        return false;
    return select(it->first, !selected_.contains(it->first));
}

void Registry::clearSelection()
{
    const auto previous = selected_;
    selected_.clear();
    for (const auto& id : previous) {
        const auto it = items_.find(id);
        if (it != items_.end())
            emit(AccessibilityEvent::Kind::SelectionChanged, it->second,
                 "cleared");
    }
}

void Registry::selectAll(const SearchFilter& filter)
{
    clearSelection();
    for (const auto& [id, item] : items_) {
        if (item.enabled && matches(item, filter)) {
            selected_.insert(id);
            emit(AccessibilityEvent::Kind::SelectionChanged, item,
                 "selected");
        }
    }
}

std::vector<std::string> Registry::selected() const
{
    return {selected_.begin(), selected_.end()};
}

std::size_t Registry::batchSetEnabled(bool enabled)
{
    std::size_t changed = 0;
    for (const auto& id : selected_) {
        const auto it = items_.find(id);
        if (it != items_.end() && it->second.enabled != enabled) {
            it->second.enabled = enabled;
            ++changed;
        }
    }
    return changed;
}

std::size_t Registry::batchCompleteOnboarding(Profile& profile) const
{
    std::size_t changed = 0;
    for (const auto& id : selected_) {
        const auto it = items_.find(id);
        if (it == items_.end() || it->second.onboarding.empty())
            continue;
        const auto found = std::find(profile.completedOnboarding.begin(),
                                     profile.completedOnboarding.end(), id);
        if (found == profile.completedOnboarding.end()) {
            profile.completedOnboarding.push_back(id);
            ++changed;
        }
    }
    std::sort(profile.completedOnboarding.begin(),
              profile.completedOnboarding.end());
    return changed;
}

std::size_t Registry::batchResetOnboarding(Profile& profile) const
{
    std::size_t changed = 0;
    for (const auto& id : selected_) {
        const auto it = items_.find(id);
        if (it == items_.end() || it->second.onboarding.empty())
            continue;
        const auto oldSize = profile.completedOnboarding.size();
        std::erase(profile.completedOnboarding, id);
        if (profile.completedOnboarding.size() != oldSize)
            ++changed;
    }
    return changed;
}

bool Registry::setFocus(std::string_view id)
{
    const auto it = items_.find(id);
    if (it == items_.end() || !it->second.enabled)
        return false;
    if (focused_ != it->first) {
        focused_ = it->first;
        const auto& item = it->second;
        emit(AccessibilityEvent::Kind::Focus, item,
             item.accessibleName.empty() ? item.label : item.accessibleName);
    }
    return true;
}

bool Registry::focus(std::string_view id)
{
    return setFocus(id);
}

const std::string& Registry::focused() const noexcept
{
    return focused_;
}

bool Registry::moveFocus(bool forward)
{
    std::vector<const Interaction*> enabled;
    for (const auto& [id, item] : items_) {
        (void)id;
        if (item.enabled)
            enabled.push_back(&item);
    }
    if (enabled.empty()) {
        focused_.clear();
        return false;
    }

    const auto current = std::find_if(
        enabled.begin(), enabled.end(),
        [this](const Interaction* item) { return item->id == focused_; });
    std::size_t index = 0;
    if (current == enabled.end()) {
        index = forward ? 0 : enabled.size() - 1;
    } else {
        const auto currentIndex =
            static_cast<std::size_t>(current - enabled.begin());
        index = forward ? (currentIndex + 1) % enabled.size()
                        : (currentIndex + enabled.size() - 1) % enabled.size();
    }
    return setFocus(enabled[index]->id);
}

bool Registry::activate(std::string_view id)
{
    const auto it = items_.find(id);
    if (it == items_.end() || !it->second.enabled)
        return false;
    if (!setFocus(id))
        return false;
    const auto& item = it->second;
    emit(AccessibilityEvent::Kind::Activate, item,
         item.accessibleHint.empty() ? item.help : item.accessibleHint);
    return true;
}

void Registry::emit(AccessibilityEvent::Kind kind, const Interaction& item,
                    std::string text)
{
    if (hook_)
        hook_(AccessibilityEvent{kind, item.id, std::move(text)});
}

InputResult Registry::dispatch(const InputEvent& event)
{
    InputResult result;
    switch (event.kind) {
    case InputKind::KeyTab:
        result.handled = moveFocus(true);
        break;
    case InputKind::KeyShiftTab:
        result.handled = moveFocus(false);
        break;
    case InputKind::KeyEscape:
        result.selectionChanged = !selected_.empty();
        clearSelection();
        result.handled = true;
        break;
    case InputKind::KeySelectAll: {
        const auto before = selected();
        selectAll();
        result.selectionChanged = before != selected();
        result.handled = true;
        break;
    }
    case InputKind::KeyEnter:
    case InputKind::KeySpace:
    case InputKind::MouseActivate:
    case InputKind::TouchTap: {
        const std::string target =
            event.targetId.empty() ? focused_ : event.targetId;
        result.handled = activate(target);
        if (result.handled)
            result.activatedId = target;
        break;
    }
    case InputKind::MouseSelect:
    case InputKind::TouchLongPress: {
        const auto* item = get(event.targetId);
        if (item && item->enabled && setFocus(event.targetId)) {
            const bool wasSelected = selected_.contains(event.targetId);
            result.handled = toggleSelection(event.targetId);
            result.selectionChanged =
                result.handled && wasSelected !=
                                      selected_.contains(event.targetId);
        }
        break;
    }
    }
    result.focusedId = focused_;
    return result;
}

void Registry::setAccessibilityHook(AccessibilityHook hook)
{
    hook_ = std::move(hook);
}

} // namespace lumen::a11yinter

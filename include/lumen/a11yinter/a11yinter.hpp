#pragma once

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::a11yinter {

struct Interaction {
    std::string id;
    std::string label;
    std::string help;
    std::string onboarding;
    std::string role;
    std::string accessibleName;
    std::string accessibleHint;
    std::string locale;
    bool enabled{true};
};

struct SearchFilter {
    std::string query;
    std::string locale;
    std::optional<bool> enabled;
};

struct Profile {
    std::string locale{"en"};
    bool screenReader{false};
    bool highContrast{false};
    bool reducedMotion{false};
    int touchTargetScale{100};
    std::vector<std::string> completedOnboarding;
};

std::string encodeProfile(const Profile& profile);
std::optional<Profile> decodeProfile(std::string_view encoded);

enum class InputKind {
    KeyTab,
    KeyShiftTab,
    KeyEnter,
    KeySpace,
    KeyEscape,
    KeySelectAll,
    MouseActivate,
    MouseSelect,
    TouchTap,
    TouchLongPress
};

struct InputEvent {
    InputKind kind;
    std::string targetId;
};

struct InputResult {
    bool handled{false};
    std::string focusedId;
    std::string activatedId;
    bool selectionChanged{false};
};

struct AccessibilityEvent {
    enum class Kind { Focus, Activate, SelectionChanged };

    Kind kind;
    std::string id;
    std::string text;
};

using AccessibilityHook = std::function<void(const AccessibilityEvent&)>;

class Registry {
public:
    bool add(const Interaction& interaction);
    bool remove(std::string_view id);
    const Interaction* get(std::string_view id) const;

    std::vector<Interaction> search(const SearchFilter& filter = {}) const;

    bool select(std::string_view id, bool selected = true);
    bool toggleSelection(std::string_view id);
    void clearSelection();
    void selectAll(const SearchFilter& filter = {});
    std::vector<std::string> selected() const;

    std::size_t batchSetEnabled(bool enabled);
    std::size_t batchCompleteOnboarding(Profile& profile) const;
    std::size_t batchResetOnboarding(Profile& profile) const;

    bool focus(std::string_view id);
    const std::string& focused() const noexcept;
    InputResult dispatch(const InputEvent& event);

    void setAccessibilityHook(AccessibilityHook hook);

private:
    bool setFocus(std::string_view id);
    bool moveFocus(bool forward);
    bool activate(std::string_view id);
    void emit(AccessibilityEvent::Kind kind, const Interaction& item,
              std::string text);

    std::map<std::string, Interaction, std::less<>> items_;
    std::set<std::string, std::less<>> selected_;
    std::string focused_;
    AccessibilityHook hook_;
};

} // namespace lumen::a11yinter

#pragma once

#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::testinter {

enum class ResultKind { Test, Benchmark, Security, Interaction };
enum class Status { Pass, Fail, Skip, Error };

struct Result {
    std::string id{};
    std::string name{};
    std::string suite{};
    ResultKind kind{ResultKind::Test};
    Status status{Status::Pass};
    std::optional<double> duration_ms{};
    std::vector<std::string> tags{};
};

struct Filter {
    std::string query{};
    std::optional<ResultKind> kind{};
    std::optional<Status> status{};
};

class ResultRegistry {
public:
    bool upsert(Result result);
    bool erase(std::string_view id);
    const Result* find(std::string_view id) const;
    std::vector<Result> all() const;
    std::vector<Result> search(const Filter& filter) const;
    std::size_t size() const;

    // Returns the number of distinct registered IDs visited.
    std::size_t batch_set_status(
        std::span<const std::string> ids, Status status);
    // Returns the number of results whose tag list changed.
    std::size_t batch_add_tag(
        std::span<const std::string> ids, std::string tag);

private:
    std::map<std::string, Result, std::less<>> results_;
};

class SelectionModel {
public:
    void select_only(std::string_view id);
    void toggle(std::string_view id);
    void select_range(
        std::string_view anchor,
        std::string_view target,
        std::span<const std::string> visible_ids);
    void clear();

    bool contains(std::string_view id) const;
    bool empty() const;
    std::string_view anchor() const;
    std::vector<std::string> selected() const;

private:
    std::set<std::string, std::less<>> selected_;
    std::string anchor_{};
};

enum class A11yAction { Focus, Announce, StateChanged };

struct A11yEvent {
    A11yAction action{A11yAction::Announce};
    std::string target{};
    std::string message{};
};

class AccessibilityHooks {
public:
    void focus(std::string target);
    void announce(std::string message);
    void state_changed(std::string target, std::string message);
    const std::vector<A11yEvent>& events() const;
    void clear();

private:
    std::vector<A11yEvent> events_{};
};

enum class InputDevice { Keyboard, Mouse, Touch };
enum class Key {
    None,
    Tab,
    ArrowUp,
    ArrowDown,
    Enter,
    Space,
    Escape,
    Search
};
enum class PointerAction { None, Click, DoubleClick, ContextMenu };
enum class TouchAction { None, Tap, DoubleTap, LongPress };
enum class InputCommand {
    None,
    FocusChanged,
    Activate,
    SelectionChanged,
    SearchStarted,
    SearchCleared,
    ContextMenu
};

struct InputEvent {
    InputDevice device{InputDevice::Keyboard};
    Key key{Key::None};
    PointerAction pointer{PointerAction::None};
    TouchAction touch{TouchAction::None};
    std::string target{};
    bool shift{false};
    bool control{false};
};

struct InputOutcome {
    InputCommand command{InputCommand::None};
    std::string focused_id{};
    std::string target_id{};
};

class InputModel {
public:
    InputOutcome handle(
        const InputEvent& event,
        std::span<const std::string> visible_ids,
        SelectionModel& selection,
        AccessibilityHooks* accessibility = nullptr);

    std::string_view focused_id() const;
    bool search_active() const;

private:
    std::string focused_id_{};
    bool search_active_{false};
};

struct Profile {
    std::string query{};
    std::optional<ResultKind> kind{};
    std::optional<Status> status{};
    std::string focused_id{};
    std::vector<std::string> selected_ids{};
};

// Uses a deterministic, length-prefixed format. Empty means the profile
// exceeded the format limits or contained an invalid enum value.
std::string encode_profile(const Profile& profile);
std::optional<Profile> decode_profile(std::string_view encoded);

}  // namespace lumen::testinter

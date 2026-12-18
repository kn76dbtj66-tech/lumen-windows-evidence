#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::dirinter {

enum class IntentKind : std::uint8_t {
    SetIntensity,
    SetRate,
    TightenIntensityLimit,
    TightenRateLimit
};

enum class Status : std::uint8_t {
    Ok,
    Invalid,
    Duplicate,
    NotFound,
    Unsafe,
    LowConfidence,
    NoSelection,
    NothingToUndo,
    NothingToRedo,
    Unsupported
};

enum class InputModality : std::uint8_t {
    Keyboard,
    Mouse,
    Touch,
    Accessibility
};

enum class Action : std::uint8_t {
    Select,
    ToggleSelection,
    ApplySelected,
    Undo,
    Redo,
    Search,
    ClearSelection,
    DeviceDefault
};

enum class Key : std::uint8_t {
    None,
    Space,
    Enter,
    Escape,
    CtrlEnter,
    CtrlZ,
    CtrlShiftZ
};

enum class PointerGesture : std::uint8_t {
    None,
    Tap,
    LongPress,
    DoubleTap
};

const char* to_string(IntentKind kind) noexcept;
const char* to_string(Status status) noexcept;
std::optional<IntentKind> parse_intent_kind(std::string_view text) noexcept;

struct Intent {
    std::string id;
    std::string target;
    IntentKind kind{IntentKind::SetIntensity};
    double value{0.0};
    double confidence{0.0};
    bool validated{false};
    std::string explanation;
};

struct SafetyEnvelope {
    double max_intensity{1.0};
    double max_rate{1.0};
};

struct ModelState {
    double intensity{0.0};
    double rate{0.0};
    SafetyEnvelope safety{};
};

struct SearchFilter {
    std::string query;
    std::optional<IntentKind> kind;
    std::optional<double> min_confidence;
    bool selected_only{false};
};

struct InputEvent {
    InputModality modality{InputModality::Accessibility};
    Action action{Action::DeviceDefault};
    std::string id;
    std::string text;
    Key key{Key::None};
    PointerGesture gesture{PointerGesture::None};
};

struct AccessibleIntent {
    std::string id;
    std::string label;
    std::string description;
    double confidence{0.0};
    bool selected{false};
    bool enabled{false};
};

struct AccessibilitySnapshot {
    std::vector<AccessibleIntent> intents;
    std::vector<Action> actions;
    std::string announcement;
};

struct ApplyResult {
    Status status{Status::Ok};
    ModelState before{};
    ModelState after{};
    std::vector<std::string> applied;
    std::string explanation;
};

struct Profile {
    double confidence_threshold{0.0};
    std::vector<Intent> intents;
};

class Registry {
public:
    Status add(Intent intent);
    Status remove(std::string_view id);

    Status select(std::string_view id, bool selected = true);
    Status toggle_selection(std::string_view id);
    void clear_selection() noexcept;
    bool is_selected(std::string_view id) const noexcept;
    std::vector<std::string> selected_ids() const;

    std::vector<Intent> search(SearchFilter filter = {}) const;
    std::vector<Intent> visible() const;
    AccessibilitySnapshot accessibility_snapshot() const;

    Status set_confidence_threshold(double threshold) noexcept;
    double confidence_threshold() const noexcept;
    const ModelState& state() const noexcept;

    ApplyResult preview_selected() const;
    ApplyResult apply_selected();
    Status tighten_safety(const SafetyEnvelope& requested) noexcept;
    Status undo();
    Status redo();
    Status dispatch(const InputEvent& event);

    Profile profile() const;
    Status load_profile(const Profile& profile);
    static std::string encode(const Profile& profile);
    static std::optional<Profile> decode(std::string_view encoded);

private:
    struct Transaction {
        ModelState before;
        ModelState after;
        std::vector<std::string> ids;
    };

    const Intent* find(std::string_view id) const noexcept;
    ApplyResult evaluate(const std::vector<std::string>& ids) const;
    ModelState restore_safely(const ModelState& desired) const noexcept;

    std::vector<Intent> intents_;
    std::vector<std::string> selected_;
    std::vector<Transaction> undo_;
    std::vector<Transaction> redo_;
    ModelState state_{};
    double confidence_threshold_{0.0};
    std::string query_;
};

} // namespace lumen::dirinter

#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::fxinter {

struct Effect {
    std::string id;
    std::string name;
    std::string category;
    std::vector<std::string> tags;
    bool enabled{false};
    double intensity{1.0};
};

struct SearchFilter {
    std::string text;
    std::string category;
    std::string tag;
    std::optional<bool> enabled;
    bool include_tags_in_text{true};
};

struct EffectPatch {
    std::optional<bool> enabled;
    std::optional<double> intensity;
};

struct BatchResult {
    std::vector<std::string> changed;
    std::vector<std::string> missing;
    std::string error;

    [[nodiscard]] bool ok() const noexcept { return error.empty(); }
};

struct EffectState {
    std::string id;
    bool enabled{false};
    double intensity{1.0};
};

struct Profile {
    std::string name;
    std::vector<EffectState> effects;
};

enum class AccessibleAction {
    Toggle,
    Enable,
    Disable,
    SetIntensity
};

enum class ActionResult {
    Applied,
    NoChange,
    NotFound,
    InvalidValue,
    InvalidAction
};

struct AccessibilityNode {
    std::string id;
    std::string label;
    std::string role;
    bool checked{false};
    double value{1.0};
    double minimum{0.0};
    double maximum{1.0};
    std::string value_text;
    std::vector<AccessibleAction> actions;
};

class EffectRegistry {
public:
    // Rejects empty IDs/names, invalid intensities, and duplicate IDs.
    [[nodiscard]] bool add(Effect effect);
    [[nodiscard]] bool remove(std::string_view id);

    [[nodiscard]] const Effect* find(std::string_view id) const;
    [[nodiscard]] std::vector<Effect> snapshot() const;
    [[nodiscard]] std::vector<Effect> search(const SearchFilter& filter = {}) const;
    [[nodiscard]] std::size_t size() const noexcept;

    // Duplicate input IDs are collapsed. Known effects are updated even when
    // other requested IDs are missing; invalid patches update nothing.
    [[nodiscard]] BatchResult apply_batch(
        const std::vector<std::string_view>& ids,
        const EffectPatch& patch);
    [[nodiscard]] BatchResult set_enabled(
        const std::vector<std::string_view>& ids,
        bool enabled);
    [[nodiscard]] BatchResult set_intensity(
        const std::vector<std::string_view>& ids,
        double intensity);
    [[nodiscard]] BatchResult apply_profile(const Profile& profile);

    [[nodiscard]] Profile capture_profile(std::string name) const;

    [[nodiscard]] std::vector<AccessibilityNode> accessibility_nodes() const;
    [[nodiscard]] ActionResult perform_accessible_action(
        std::string_view id,
        AccessibleAction action,
        double value = 0.0);

private:
    std::map<std::string, Effect> effects_;
};

// Invalid profiles return nullopt. Encoded profiles use the versioned,
// percent-escaped LFXP format and sort entries by effect ID.
[[nodiscard]] std::optional<std::string> encode_profile(const Profile& profile);
[[nodiscard]] std::optional<Profile> decode_profile(std::string_view encoded);

} // namespace lumen::fxinter
